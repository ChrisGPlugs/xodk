// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Frame Pacing: holding a steady 60 or 30 frames a second, and finding what keeps a frame from it (sdk/PERFORMANCE.md,
// sections 1 and 3). The scene has two loads the pad changes: full-screen blended layers of a nebula, which cost the GPU
// fill, and a swarm of objects whose quads the CPU moves and writes each frame, which costs the CPU. On screen:
// - the CPU's time for a frame (building and submitting it), and the GPU's, timed with two fences around the frame's
//   draws (xodk::graphics::gpu::InsertFence): a thread raised above the drawing thread looks at them every millisecond
//   (gpu::HasPassed) and notes when each passed, so the GPU's time is good to about a millisecond;
// - the time the swap waits for the vertical blank (spare time, not cost), the processor's waits for the GPU (the sync
//   below and the push buffer's room: gpu::GetPushBufferStatistics), and the vertical blanks missed;
// - a graph of the last frames: each frame's time as a bar (red when it missed its vertical blank), the CPU's and the
//   GPU's times as lines, and lines at one and two frames of the target.
// The swap interval holds the rate: 1 shows a frame at every vertical blank, 2 at every second one (a steady 30 rather
// than a frame rate that jumps between 60 and 30). XODK's OpenGL triple-buffers, so the CPU can build a frame while the
// GPU draws the one before and a third waits for the screen.
//
// The sync modes show how a title keeps the CPU from waiting on the GPU it has just fed:
// - three buffers in turn: the swarm's vertices go into one of three buffer objects, the one the frame three frames back
//   used; an NV_fence set after each swap says when the GPU is done with that frame (glFinishFenceNV before the buffer is
//   written), so the write never waits;
// - one buffer: the same buffer object every frame; mapping it waits until the GPU has drawn the last frame from it;
// - glFinish each frame: the CPU waits for the GPU to finish the frame it has just submitted, so the two take turns
//   instead of working side by side.
// The HUD's text goes into two textures in turn for the same reason: the one written was last drawn long ago.
//
// D-pad up and down change the GPU's load, left and right the CPU's; A changes the sync mode, Y switches between 60
// and 30 frames a second (50 and 25 on a 50 Hz mode), BACK (or Escape) ends the title. A line a second goes to the debug
// output.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include <xodk.hpp>

namespace {

namespace gpu = xodk::graphics::gpu;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float>;

// The font, built into the XBE (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};

// The milliseconds between two of SDL's times.
double MillisecondsBetween(Uint64 earlierNanoseconds, Uint64 laterNanoseconds)
{
    return static_cast<double>(laterNanoseconds - earlierNanoseconds) / SDL_NS_PER_MS;
}

// The time in microseconds, the fence watcher's unit: it wraps after 71 minutes, so only differences of it are used.
uint32_t NowInMicroseconds()
{
    return static_cast<uint32_t>(SDL_GetTicksNS() / SDL_NS_PER_US);
}

// --- Timing the GPU with fences

// The fences in flight the watcher can follow: two a frame, so 32 frames.
constexpr uint32_t TIMED_FENCES = 64;

// A fence the frame inserted and the time the watcher saw it pass.
struct TimedFence {
    uint32_t fence = 0;
    std::atomic<uint32_t> passedMicroseconds{0};
};

// The ring of timed fences. The drawing thread alone publishes (fencesPublished counts them), the watcher alone marks
// them seen in order (fencesSeen), so a slot is written again only after both are done with it.
std::array<TimedFence, TIMED_FENCES> timedFences;
std::atomic<uint32_t> fencesPublished{0};
std::atomic<uint32_t> fencesSeen{0};
std::atomic<bool> watcherRunning{true};

// The watcher: above the drawing thread's priority, it wakes every millisecond (the kernel's clock), notes the time of
// each fence that has passed since and sleeps again. Reading the fence is a memory read: it costs the CPU almost nothing.
void WatchFences()
{
    static_cast<void>(xodk::runtime::threads::SetCurrentThreadPriority(xodk::runtime::threads::Priority::ABOVE_NORMAL));
    uint32_t seen = fencesSeen.load(std::memory_order_relaxed);
    while (watcherRunning.load(std::memory_order_relaxed)) {
        uint32_t published = fencesPublished.load(std::memory_order_acquire);
        while (seen != published) {
            TimedFence &timed = timedFences[seen % TIMED_FENCES];
            if (!gpu::HasPassed(timed.fence))
                break;
            timed.passedMicroseconds.store(NowInMicroseconds(), std::memory_order_relaxed);
            seen++;
            fencesSeen.store(seen, std::memory_order_release);
        }
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
}

// Inserts a fence after the draws so far and hands it to the watcher; returns its place in the ring, or -1 when the ring
// is full (the GPU is more than 32 frames behind) and the fence is not timed.
int64_t InsertTimedFence()
{
    uint32_t index = fencesPublished.load(std::memory_order_relaxed);
    if (index - fencesSeen.load(std::memory_order_acquire) >= TIMED_FENCES)
        return -1;
    TimedFence &timed = timedFences[index % TIMED_FENCES];
    timed.fence = gpu::InsertFence();
    fencesPublished.store(index + 1, std::memory_order_release);
    return index;
}

// Whether the watcher has seen the fence at index pass.
bool WasSeen(uint32_t index)
{
    return static_cast<int32_t>(fencesSeen.load(std::memory_order_acquire) - (index + 1)) >= 0;
}

uint32_t PassedMicroseconds(uint32_t index)
{
    return timedFences[index % TIMED_FENCES].passedMicroseconds.load(std::memory_order_relaxed);
}

// --- The nebula: the GPU's load

constexpr int MAXIMUM_LAYERS = 40;
constexpr int LAYER_STEP = 2;
constexpr int NEBULA_SIZE = 128;

// A cloudy grey texture that tiles: a sum of waves whose periods divide its size.
GLuint MakeNebulaTexture()
{
    std::vector<GLubyte> texels(NEBULA_SIZE * NEBULA_SIZE);
    for (int y = 0; y < NEBULA_SIZE; y++) {
        for (int x = 0; x < NEBULA_SIZE; x++) {
            float u = FULL_TURN * static_cast<float>(x) / NEBULA_SIZE;
            float v = FULL_TURN * static_cast<float>(y) / NEBULA_SIZE;
            float cloud = std::sin(2.0f * u + std::sin(3.0f * v)) + std::sin(3.0f * v + 2.0f * std::cos(u)) + 0.5f * std::sin(5.0f * (u + v));
            float brightness = std::clamp(0.5f + 0.2f * cloud, 0.0f, 1.0f);
            texels[static_cast<size_t>(y * NEBULA_SIZE + x)] = static_cast<GLubyte>(255.0f * brightness * brightness);
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, NEBULA_SIZE, NEBULA_SIZE, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, texels.data());
    return texture;
}

// A vertex of the layers' quad: position and texture coordinates.
struct LayerVertex {
    GLfloat x, y;
    GLfloat s, t;
};

// One square, centred on the origin and large enough to cover the screen however it turns; it stays in a buffer object.
GLuint MakeLayerQuad()
{
    constexpr float HALF = 420.0f;
    constexpr LayerVertex CORNERS[4] = {{-HALF, -HALF, 0.0f, 0.0f}, {-HALF, HALF, 0.0f, 2.0f}, {HALF, HALF, 2.0f, 2.0f}, {HALF, -HALF, 2.0f, 0.0f}};
    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(CORNERS), CORNERS, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return buffer;
}

// layers full-screen layers, each turning at its own speed and tinted its own colour, adding their light; the total
// brightness stays about the same whatever their number.
void DrawNebula(GLuint texture, GLuint quad, int layers, float time)
{
    if (layers == 0)
        return;
    float strength = std::min(0.3f, 2.4f / static_cast<float>(layers));
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glBindBuffer(GL_ARRAY_BUFFER, quad);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, sizeof(LayerVertex), reinterpret_cast<const void *>(offsetof(LayerVertex, x)));
    glTexCoordPointer(2, GL_FLOAT, sizeof(LayerVertex), reinterpret_cast<const void *>(offsetof(LayerVertex, s)));
    for (int layer = 0; layer < layers; layer++) {
        auto place = static_cast<float>(layer);
        glColor4f(0.45f + 0.4f * std::sin(place * 0.9f), 0.3f + 0.25f * std::sin(place * 1.7f + 1.0f), 0.7f + 0.3f * std::sin(place * 0.6f + 2.0f),
                  strength);
        glPushMatrix();
        glTranslatef(WIDTH / 2.0f, HEIGHT / 2.0f, 0.0f);
        glRotatef(time * (4.0f + 3.0f * place) * (layer % 2 == 0 ? 1.0f : -1.0f) + 37.0f * place, 0.0f, 0.0f, 1.0f);
        glScalef(1.0f + 0.02f * place, 1.0f + 0.02f * place, 1.0f);
        glDrawArrays(GL_QUADS, 0, 4);
        glPopMatrix();
    }
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

// --- The swarm: the CPU's load

constexpr int MAXIMUM_OBJECTS = 8000;
constexpr int OBJECT_STEP = 500;
constexpr int SWARM_BUFFERS = 3;
constexpr int DOT_SIZE = 32;

// An object of the swarm: its orbit, how fast it goes round, where it starts, its size and colour.
struct SwarmObject {
    float orbitRadius;
    float turnsPerSecond;
    float phase;
    float size;
    GLubyte red, green, blue;
};

// A vertex of the swarm's quads: position, texture coordinates and colour (four bytes, which the NV2A reads as they are).
struct SwarmVertex {
    GLfloat x, y;
    GLfloat s, t;
    GLubyte colour[4];
};

constexpr GLsizeiptr SWARM_BUFFER_BYTES = static_cast<GLsizeiptr>(MAXIMUM_OBJECTS) * 4 * sizeof(SwarmVertex);

// Every object the swarm can have, made once; the first objectCount of them move each frame.
std::vector<SwarmObject> MakeSwarm()
{
    std::minstd_rand randomness(2026);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::vector<SwarmObject> swarm(MAXIMUM_OBJECTS);
    for (SwarmObject &object : swarm) {
        float hue = unit(randomness);
        object.orbitRadius = 30.0f + 210.0f * std::sqrt(unit(randomness));
        object.turnsPerSecond = (0.03f + 0.12f * unit(randomness)) * 60.0f / (object.orbitRadius + 30.0f);
        object.phase = FULL_TURN * unit(randomness);
        object.size = 2.5f + 3.5f * unit(randomness);
        object.red = static_cast<GLubyte>(160.0f + 95.0f * std::sin(FULL_TURN * hue));
        object.green = static_cast<GLubyte>(130.0f + 90.0f * std::sin(FULL_TURN * hue + 2.1f));
        object.blue = static_cast<GLubyte>(170.0f + 85.0f * std::sin(FULL_TURN * hue + 4.2f));
    }
    return swarm;
}

// A soft round dot: white, its alpha falling from the centre to the edge.
GLuint MakeDotTexture()
{
    std::vector<GLubyte> texels(DOT_SIZE * DOT_SIZE * 2);
    for (int y = 0; y < DOT_SIZE; y++) {
        for (int x = 0; x < DOT_SIZE; x++) {
            float dx = (static_cast<float>(x) + 0.5f) / (DOT_SIZE / 2) - 1.0f;
            float dy = (static_cast<float>(y) + 0.5f) / (DOT_SIZE / 2) - 1.0f;
            float edge = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
            GLubyte *texel = &texels[static_cast<size_t>((y * DOT_SIZE + x) * 2)];
            texel[0] = 255;
            texel[1] = static_cast<GLubyte>(255.0f * edge * edge);
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, DOT_SIZE, DOT_SIZE, 0, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, texels.data());
    return texture;
}

// The buffer objects the swarm's vertices go into, each large enough for every object.
std::array<GLuint, SWARM_BUFFERS> MakeSwarmBuffers()
{
    std::array<GLuint, SWARM_BUFFERS> buffers{};
    glGenBuffers(SWARM_BUFFERS, buffers.data());
    for (GLuint buffer : buffers) {
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, SWARM_BUFFER_BYTES, nullptr, GL_STREAM_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return buffers;
}

// Moves the first objectCount objects to where they are at time and writes their quads, in order, into vertices (GPU
// memory: written front to back, never read). Each object goes round its orbit, which breathes in and out, spins and
// pulses: six sines and cosines of CPU work an object.
void MoveSwarm(const std::vector<SwarmObject> &swarm, int objectCount, float time, SwarmVertex *vertices)
{
    constexpr float CORNER_S[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    constexpr float CORNER_T[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    constexpr float CORNER_X[4] = {-1.0f, -1.0f, 1.0f, 1.0f};
    constexpr float CORNER_Y[4] = {-1.0f, 1.0f, 1.0f, -1.0f};
    for (int index = 0; index < objectCount; index++) {
        const SwarmObject &object = swarm[static_cast<size_t>(index)];
        float angle = object.phase + FULL_TURN * object.turnsPerSecond * time;
        float radius = object.orbitRadius * (1.0f + 0.08f * std::sin(1.3f * time + 3.0f * object.phase));
        float centreX = WIDTH / 2.0f + radius * std::cos(angle);
        float centreY = HEIGHT / 2.0f + 0.7f * radius * std::sin(angle);
        float spin = 3.0f * time + object.phase;
        float along = object.size * std::cos(spin);
        float across = object.size * std::sin(spin);
        float pulse = 0.65f + 0.35f * std::sin(4.0f * time + 7.0f * object.phase);
        GLubyte alpha = static_cast<GLubyte>(255.0f * pulse);
        for (int corner = 0; corner < 4; corner++) {
            SwarmVertex &vertex = vertices[index * 4 + corner];
            vertex.x = centreX + CORNER_X[corner] * along - CORNER_Y[corner] * across;
            vertex.y = centreY + CORNER_X[corner] * across + CORNER_Y[corner] * along;
            vertex.s = CORNER_S[corner];
            vertex.t = CORNER_T[corner];
            vertex.colour[0] = object.red;
            vertex.colour[1] = object.green;
            vertex.colour[2] = object.blue;
            vertex.colour[3] = alpha;
        }
    }
}

// One draw of the swarm from buffer: dots adding their light.
void DrawSwarm(GLuint buffer, GLuint dot, int objectCount)
{
    if (objectCount == 0)
        return;
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, dot);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, sizeof(SwarmVertex), reinterpret_cast<const void *>(offsetof(SwarmVertex, x)));
    glTexCoordPointer(2, GL_FLOAT, sizeof(SwarmVertex), reinterpret_cast<const void *>(offsetof(SwarmVertex, s)));
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(SwarmVertex), reinterpret_cast<const void *>(offsetof(SwarmVertex, colour)));
    glDrawArrays(GL_QUADS, 0, objectCount * 4);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

// --- What each frame took

constexpr int HISTORY = 124;

// A frame's times in milliseconds: from its start to the next frame's, the CPU's part, the GPU's (negative until the
// watcher has seen both of its fences), the swap's wait and the CPU's waits for the GPU.
struct FrameTimes {
    float frame = 0.0f;
    float cpu = 0.0f;
    float gpu = -1.0f;
    float swapWait = 0.0f;
    float gpuWaits = 0.0f;
    bool missed = false;
};

// The last HISTORY frames, by frame number.
std::array<FrameTimes, HISTORY> history;

// A frame whose GPU time is still on its way: its number and the ring index of its first fence (the second follows it).
struct PendingGpuTime {
    uint64_t frame;
    uint32_t startFence;
};

// Gives each pending frame whose fences have both passed its GPU time: from the GPU reaching the frame's first draw to
// finishing its last. Adds each time to *sum and counts it in *count.
void CollectGpuTimes(std::deque<PendingGpuTime> &pending, uint64_t currentFrame, double *sum, int *count)
{
    while (!pending.empty() && WasSeen(pending.front().startFence + 1)) {
        const PendingGpuTime &oldest = pending.front();
        uint32_t microseconds = PassedMicroseconds(oldest.startFence + 1) - PassedMicroseconds(oldest.startFence);
        float milliseconds = static_cast<float>(microseconds) / 1000.0f;
        if (currentFrame - oldest.frame < HISTORY)
            history[oldest.frame % HISTORY].gpu = milliseconds;
        *sum += milliseconds;
        (*count)++;
        pending.pop_front();
    }
}

// --- The graph

constexpr float GRAPH_LEFT = 10.0f;
constexpr float GRAPH_BOTTOM = 470.0f;
constexpr float GRAPH_HEIGHT = 140.0f;
constexpr float BAR_WIDTH = 5.0f;
// The graph's height in frames of the target: two and a half, so a frame missing twice still shows.
constexpr float GRAPH_TARGETS = 2.5f;

// A vertex of the graph: position and colour.
struct GraphVertex {
    GLfloat x, y;
    GLubyte colour[4];
};

struct Colour {
    GLubyte red, green, blue, alpha;
};

// The bars are see-through, so the lines over them show.
constexpr Colour BACKDROP = {0, 0, 0, 170};
constexpr Colour ON_TIME = {70, 190, 90, 130};
constexpr Colour MISSED = {240, 60, 50, 220};
constexpr Colour CPU_LINE = {110, 185, 255, 255};
constexpr Colour GPU_LINE = {255, 170, 40, 255};
constexpr Colour TARGET_LINE = {255, 255, 255, 120};

// The graph's vertices, made again each frame: the backdrop and bars, and the lines.
std::vector<GraphVertex> graphQuads;
std::vector<GraphVertex> graphLines;

// Where milliseconds sit on a graph fullScale milliseconds high.
float GraphY(float milliseconds, float fullScale)
{
    return GRAPH_BOTTOM - GRAPH_HEIGHT * std::min(milliseconds, fullScale) / fullScale;
}

void AddVertex(std::vector<GraphVertex> &vertices, float x, float y, Colour colour)
{
    vertices.push_back(GraphVertex{x, y, {colour.red, colour.green, colour.blue, colour.alpha}});
}

void AddRectangle(std::vector<GraphVertex> &quads, float left, float top, float right, float bottom, Colour colour)
{
    AddVertex(quads, left, top, colour);
    AddVertex(quads, left, bottom, colour);
    AddVertex(quads, right, bottom, colour);
    AddVertex(quads, right, top, colour);
}

void DrawGraphVertices(const std::vector<GraphVertex> &vertices, GLenum mode)
{
    if (vertices.empty())
        return;
    glVertexPointer(2, GL_FLOAT, sizeof(GraphVertex), &vertices[0].x);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(GraphVertex), vertices[0].colour);
    glDrawArrays(mode, 0, static_cast<GLsizei>(vertices.size()));
}

// The frames before currentFrame, oldest on the left: a bar a frame, the CPU's and GPU's lines over them, and lines at
// one and two frames of the target. Two draws from client arrays, whatever the number of frames.
void DrawGraph(uint64_t currentFrame, float targetMilliseconds)
{
    float fullScale = GRAPH_TARGETS * targetMilliseconds;
    float right = GRAPH_LEFT + HISTORY * BAR_WIDTH;
    graphQuads.clear();
    graphLines.clear();
    AddRectangle(graphQuads, GRAPH_LEFT - 2.0f, GRAPH_BOTTOM - GRAPH_HEIGHT - 2.0f, right + 2.0f, GRAPH_BOTTOM + 2.0f, BACKDROP);
    for (float target : {targetMilliseconds, 2.0f * targetMilliseconds}) {
        AddVertex(graphLines, GRAPH_LEFT, GraphY(target, fullScale), TARGET_LINE);
        AddVertex(graphLines, right, GraphY(target, fullScale), TARGET_LINE);
    }
    uint64_t first = currentFrame > HISTORY ? currentFrame - HISTORY : 1;
    for (uint64_t frame = first; frame < currentFrame; frame++) {
        const FrameTimes &times = history[frame % HISTORY];
        float left = GRAPH_LEFT + static_cast<float>(HISTORY - (currentFrame - frame)) * BAR_WIDTH;
        AddRectangle(graphQuads, left, GraphY(times.frame, fullScale), left + BAR_WIDTH - 1.0f, GRAPH_BOTTOM, times.missed ? MISSED : ON_TIME);
        if (frame == first)
            continue;
        const FrameTimes &before = history[(frame - 1) % HISTORY];
        float middle = left + BAR_WIDTH / 2.0f;
        AddVertex(graphLines, middle - BAR_WIDTH, GraphY(before.cpu, fullScale), CPU_LINE);
        AddVertex(graphLines, middle, GraphY(times.cpu, fullScale), CPU_LINE);
        if (before.gpu >= 0.0f && times.gpu >= 0.0f) {
            AddVertex(graphLines, middle - BAR_WIDTH, GraphY(before.gpu, fullScale), GPU_LINE);
            AddVertex(graphLines, middle, GraphY(times.gpu, fullScale), GPU_LINE);
        }
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    DrawGraphVertices(graphQuads, GL_QUADS);
    glLineWidth(2.0f);
    DrawGraphVertices(graphLines, GL_LINES);
    glLineWidth(1.0f);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(GL_BLEND);
}

// --- The text

constexpr int HUD_WIDTH = 640;
constexpr int HUD_HEIGHT = 160;
constexpr int HUD_TEXTURES = 2;

// The HUD's textures, written in turn (the one written was last drawn long ago, so the write does not wait for the GPU),
// and the one shown.
struct Hud {
    std::array<GLuint, HUD_TEXTURES> textures{};
    int shown = 0;
};

// Grey with alpha (two bytes a texel, half of RGBA): the text is white on a dark backdrop.
Hud MakeHud()
{
    Hud hud;
    glGenTextures(HUD_TEXTURES, hud.textures.data());
    for (GLuint texture : hud.textures) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, HUD_WIDTH, HUD_HEIGHT, 0, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, nullptr);
    }
    return hud;
}

// Draws the lines with SDL_ttf and puts them into the HUD texture not shown, which is shown from now on.
void WriteHud(Hud &hud, TTF_Font *font, const std::vector<std::string> &lines)
{
    SDL_Surface *surface = SDL_CreateSurface(HUD_WIDTH, HUD_HEIGHT, SDL_PIXELFORMAT_RGBA32);
    if (surface == nullptr)
        return;
    SDL_FillSurfaceRect(surface, nullptr, SDL_MapSurfaceRGBA(surface, 0, 0, 0, 170));
    int y = 6;
    for (const std::string &line : lines) {
        SDL_Surface *text = line.empty() ? nullptr : TTF_RenderText_Blended(font, line.c_str(), 0, SDL_Color{255, 255, 255, 255});
        if (text != nullptr) {
            SDL_Rect where{12, y, text->w, text->h};
            SDL_BlitSurface(text, nullptr, surface, &where);
            SDL_DestroySurface(text);
        }
        y += TTF_GetFontLineSkip(font);
    }
    // Red as the grey, alpha as it is.
    std::vector<GLubyte> texels(static_cast<size_t>(HUD_WIDTH * HUD_HEIGHT * 2));
    for (int row = 0; row < HUD_HEIGHT; row++) {
        const auto *pixel = static_cast<const GLubyte *>(surface->pixels) + static_cast<ptrdiff_t>(row) * surface->pitch;
        GLubyte *texel = &texels[static_cast<size_t>(row * HUD_WIDTH * 2)];
        for (int column = 0; column < HUD_WIDTH; column++) {
            texel[column * 2] = pixel[column * 4];
            texel[column * 2 + 1] = pixel[column * 4 + 3];
        }
    }
    SDL_DestroySurface(surface);
    hud.shown = (hud.shown + 1) % HUD_TEXTURES;
    glBindTexture(GL_TEXTURE_2D, hud.textures[static_cast<size_t>(hud.shown)]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HUD_WIDTH, HUD_HEIGHT, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, texels.data());
}

void DrawHud(const Hud &hud)
{
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, hud.textures[static_cast<size_t>(hud.shown)]);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(0.0f, 0.0f);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(0.0f, HUD_HEIGHT);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(HUD_WIDTH, HUD_HEIGHT);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(HUD_WIDTH, 0.0f);
    glEnd();
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

// --- Pacing

// How the frame keeps the CPU from writing what the GPU still reads.
enum class SyncMode : uint8_t {
    THREE_BUFFERS_FENCED,
    ONE_BUFFER,
    FINISH_EACH_FRAME,
};

constexpr int SYNC_MODES = 3;

// The push buffer's wait cycles at the last look.
uint64_t lastPushBufferWaitCycles = 0;

const char *DescribeSyncMode(SyncMode mode)
{
    switch (mode) {
    case SyncMode::THREE_BUFFERS_FENCED:
        return "three buffers in turn, fenced (no stall)";
    case SyncMode::ONE_BUFFER:
        return "one buffer, rewritten each frame (waits for the GPU)";
    case SyncMode::FINISH_EACH_FRAME:
        return "glFinish each frame (CPU and GPU take turns)";
    }
    return "unknown";
}

// The settings the pad changes.
struct Settings {
    int layers = 8;
    int objects = 1500;
    SyncMode mode = SyncMode::THREE_BUFFERS_FENCED;
    int swapInterval = 1;
};

// Applies a pad button to the settings; returns whether one changed.
bool ApplyButton(Settings &settings, Uint8 button)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        settings.layers = std::min(MAXIMUM_LAYERS, settings.layers + LAYER_STEP);
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        settings.layers = std::max(0, settings.layers - LAYER_STEP);
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        settings.objects = std::min(MAXIMUM_OBJECTS, settings.objects + OBJECT_STEP);
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        settings.objects = std::max(0, settings.objects - OBJECT_STEP);
        return true;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        settings.mode = static_cast<SyncMode>((static_cast<int>(settings.mode) + 1) % SYNC_MODES);
        return true;
    case SDL_GAMEPAD_BUTTON_NORTH:
        settings.swapInterval = settings.swapInterval == 1 ? 2 : 1;
        SDL_GL_SetSwapInterval(settings.swapInterval);
        return true;
    default:
        return false;
    }
}

// The milliseconds the CPU waited for push buffer room since the last call (gpu::PushBufferStatistics counts processor
// cycles, at 733 MHz).
double PushBufferWaitMilliseconds()
{
    constexpr double CYCLES_PER_MILLISECOND = 733333.0;
    uint64_t cycles = gpu::GetPushBufferStatistics().waitCycles;
    double milliseconds = static_cast<double>(cycles - lastPushBufferWaitCycles) / CYCLES_PER_MILLISECOND;
    lastPushBufferWaitCycles = cycles;
    return milliseconds;
}

// The sums of the frames' times since the HUD last changed, then their averages (the frame's time and the frame rate
// from the frames counted and the time they took).
struct Averages {
    double frame = 0.0;
    double cpu = 0.0;
    double gpu = 0.0;
    double swapWait = 0.0;
    double gpuWaits = 0.0;
    double pushBufferWait = 0.0;
    double framesPerSecond = 0.0;
    int gpuFrames = 0;
    int frames = 0;
};

// The averages of sums gathered over seconds.
Averages Average(const Averages &sums, double seconds)
{
    Averages averages = sums;
    if (sums.frames == 0)
        return averages;
    double count = sums.frames;
    averages.frame = 1000.0 * seconds / count;
    averages.cpu /= count;
    averages.swapWait /= count;
    averages.gpuWaits /= count;
    averages.pushBufferWait /= count;
    averages.gpu = sums.gpuFrames > 0 ? sums.gpu / sums.gpuFrames : 0.0;
    averages.framesPerSecond = count / seconds;
    return averages;
}

// What keeps the frame rate below the target: the target holds while a frame fits its vertical blanks; otherwise the
// larger of the CPU's and the GPU's times bounds it, unless the CPU spends its time waiting for the GPU.
std::string DescribeBound(const Averages &averages, double targetMilliseconds)
{
    char text[96];
    if (averages.frame <= targetMilliseconds * 1.05) {
        double busiest = std::max(averages.cpu + averages.gpuWaits, averages.gpu);
        SDL_snprintf(text, sizeof(text), "nothing: the target holds, %.1f ms to spare", std::max(0.0, targetMilliseconds - busiest));
        return text;
    }
    if (averages.gpuWaits > 0.25 * averages.frame)
        return "the CPU waiting for the GPU it has just fed";
    return averages.gpu > averages.cpu ? "the GPU (fewer layers, or 16-bit colour)" : "the CPU (fewer objects)";
}

std::vector<std::string> HudLines(const Averages &averages, const Settings &settings, int refreshHz, uint64_t missed)
{
    double target = 1000.0 * settings.swapInterval / refreshHz;
    char line[160];
    std::vector<std::string> lines;
    SDL_snprintf(line, sizeof(line), "Target %d fps (swap interval %d): %.1f fps, %llu vertical blanks missed", refreshHz / settings.swapInterval,
                 settings.swapInterval, averages.framesPerSecond, static_cast<unsigned long long>(missed));
    lines.push_back(line);
    SDL_snprintf(line, sizeof(line), "Frame %.1f ms   CPU %.1f ms   GPU %.1f ms   swap waits %.1f ms", averages.frame, averages.cpu, averages.gpu,
                 averages.swapWait);
    lines.push_back(line);
    SDL_snprintf(line, sizeof(line), "CPU waits for the GPU: %.1f ms in the sync, %.1f ms for push buffer room", averages.gpuWaits,
                 averages.pushBufferWait);
    lines.push_back(line);
    lines.push_back("Bound by " + DescribeBound(averages, target));
    SDL_snprintf(line, sizeof(line), "GPU load %d layers (up, down)   CPU load %d objects (left, right)", settings.layers, settings.objects);
    lines.push_back(line);
    lines.push_back(std::string("Sync (A): ") + DescribeSyncMode(settings.mode));
    lines.push_back("Y: 60 or 30 fps   Graph: frame (red: missed), CPU blue, GPU orange");
    return lines;
}

void LogAverages(const Averages &averages, const Settings &settings, uint64_t missed)
{
    std::printf("gl_frame_pacing: %.1f fps, frame %.1f ms, CPU %.1f ms, GPU %.1f ms (%d timed), swap waits %.1f ms, sync waits %.1f ms, "
                "push buffer waits %.1f ms, %llu missed, %d layers, %d objects, %s, GL error 0x%04X\n",
                averages.framesPerSecond, averages.frame, averages.cpu, averages.gpu, averages.gpuFrames, averages.swapWait, averages.gpuWaits,
                averages.pushBufferWait, static_cast<unsigned long long>(missed), settings.layers, settings.objects, DescribeSyncMode(settings.mode),
                glGetError());
}

bool IsQuit(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_QUIT)
        return true;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
        return true;
    return event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) || !TTF_Init()) {
        std::printf("gl_frame_pacing: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    // A 2D scene: no depth buffer (its memory saved), XODK's default triple buffering.
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Frame Pacing", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    TTF_Font *font = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 17.0f);
    if (context == nullptr || font == nullptr) {
        std::printf("gl_frame_pacing: %s\n", SDL_GetError());
        return 1;
    }
    const SDL_DisplayMode *displayMode = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
    int refreshHz = displayMode != nullptr && displayMode->refresh_rate >= 1.0f ? static_cast<int>(std::lround(displayMode->refresh_rate)) : 60;

    // Everything the frames use is made before the first: a texture's or buffer's first use costs its upload.
    Settings settings;
    SDL_GL_SetSwapInterval(settings.swapInterval);
    GLuint nebula = MakeNebulaTexture();
    GLuint layerQuad = MakeLayerQuad();
    GLuint dot = MakeDotTexture();
    std::vector<SwarmObject> swarm = MakeSwarm();
    std::array<GLuint, SWARM_BUFFERS> swarmBuffers = MakeSwarmBuffers();
    // The fence set after each frame's swap, one for each swarm buffer, and whether it has been set yet.
    std::array<GLuint, SWARM_BUFFERS> frameFences{};
    std::array<bool, SWARM_BUFFERS> frameFenceSet{};
    glGenFencesNV(SWARM_BUFFERS, frameFences.data());
    Hud hud = MakeHud();
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.01f, 0.01f, 0.03f, 1.0f);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, HEIGHT, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    static_cast<void>(PushBufferWaitMilliseconds());
    std::thread watcher(WatchFences);

    std::deque<PendingGpuTime> pendingGpuTimes;
    Averages sums;
    uint64_t missed = 0;
    uint64_t frame = 1;
    Uint64 start = SDL_GetTicksNS();
    Uint64 previousFrameStart = start;
    Uint64 averagesStart = start;
    Uint64 lastLog = start;
    uint32_t lastVerticalBlank = gpu::GetVerticalBlankCount();
    bool running = true;
    while (running) {
        // A frame's time runs from its start to the next frame's, so the previous frame's ends here.
        Uint64 frameStart = SDL_GetTicksNS();
        history[(frame - 1) % HISTORY].frame = static_cast<float>(MillisecondsBetween(previousFrameStart, frameStart));
        previousFrameStart = frameStart;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ApplyButton(settings, event.gbutton.button)) {
                missed = 0;
                averagesStart = frameStart;
                sums = Averages{};
            }
            if (IsQuit(event))
                running = false;
        }
        CollectGpuTimes(pendingGpuTimes, frame, &sums.gpu, &sums.gpuFrames);
        float time = static_cast<float>(MillisecondsBetween(start, frameStart) / 1000.0);

        // The swarm's vertices, into the buffer the sync mode picks: three in turn, each written once the fence set
        // after the frame that last drew from it has passed (it has, since the swaps keep the CPU at most two frames
        // ahead), or always the same one, which glMapBuffer hands out only once the GPU has drawn the last frame.
        Uint64 waitStart = SDL_GetTicksNS();
        size_t bufferIndex = settings.mode == SyncMode::THREE_BUFFERS_FENCED ? frame % SWARM_BUFFERS : 0;
        if (settings.mode == SyncMode::THREE_BUFFERS_FENCED && frameFenceSet[bufferIndex])
            glFinishFenceNV(frameFences[bufferIndex]);
        glBindBuffer(GL_ARRAY_BUFFER, swarmBuffers[bufferIndex]);
        auto *vertices = static_cast<SwarmVertex *>(glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY));
        double mapWait = MillisecondsBetween(waitStart, SDL_GetTicksNS());
        if (vertices != nullptr) {
            MoveSwarm(swarm, settings.objects, time, vertices);
            glUnmapBuffer(GL_ARRAY_BUFFER);
        }
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        // The frame's draws, between two timed fences.
        int64_t startFence = InsertTimedFence();
        glClear(GL_COLOR_BUFFER_BIT);
        DrawNebula(nebula, layerQuad, settings.layers, time);
        DrawSwarm(swarmBuffers[bufferIndex], dot, settings.objects);
        DrawGraph(frame, static_cast<float>(1000.0 * settings.swapInterval / refreshHz));
        DrawHud(hud);
        int64_t endFence = startFence >= 0 ? InsertTimedFence() : -1;
        if (endFence >= 0)
            pendingGpuTimes.push_back(PendingGpuTime{frame, static_cast<uint32_t>(startFence)});
        Uint64 submitted = SDL_GetTicksNS();
        double finishWait = 0.0;
        if (settings.mode == SyncMode::FINISH_EACH_FRAME) {
            glFinish();
            finishWait = MillisecondsBetween(submitted, SDL_GetTicksNS());
        }

        Uint64 swapStart = SDL_GetTicksNS();
        SDL_GL_SwapWindow(window);
        Uint64 swapEnd = SDL_GetTicksNS();
        // Set after the swap, the fence passes once the GPU has drawn this frame and queued it for the screen.
        glSetFenceNV(frameFences[frame % SWARM_BUFFERS], GL_ALL_COMPLETED_NV);
        frameFenceSet[frame % SWARM_BUFFERS] = true;
        uint32_t verticalBlank = gpu::GetVerticalBlankCount();
        auto blanksSinceLastSwap = static_cast<int>(verticalBlank - lastVerticalBlank);
        lastVerticalBlank = verticalBlank;

        FrameTimes &times = history[frame % HISTORY];
        times.cpu = static_cast<float>(MillisecondsBetween(frameStart, submitted) - mapWait);
        times.gpu = -1.0f;
        times.swapWait = static_cast<float>(MillisecondsBetween(swapStart, swapEnd));
        times.gpuWaits = static_cast<float>(mapWait + finishWait);
        times.missed = frame > 1 && blanksSinceLastSwap > settings.swapInterval;
        if (times.missed)
            missed += static_cast<uint64_t>(blanksSinceLastSwap - settings.swapInterval);

        // The sums since the HUD last changed, and twice a second the HUD.
        sums.cpu += times.cpu;
        sums.swapWait += times.swapWait;
        sums.gpuWaits += times.gpuWaits;
        sums.pushBufferWait += PushBufferWaitMilliseconds();
        sums.frames++;
        double secondsSummed = MillisecondsBetween(averagesStart, swapEnd) / 1000.0;
        if (secondsSummed >= 0.5) {
            Averages averages = Average(sums, secondsSummed);
            WriteHud(hud, font, HudLines(averages, settings, refreshHz, missed));
            if (MillisecondsBetween(lastLog, swapEnd) >= 1000.0) {
                LogAverages(averages, settings, missed);
                lastLog = swapEnd;
            }
            sums = Averages{};
            averagesStart = swapEnd;
        }
        frame++;
    }

    watcherRunning.store(false, std::memory_order_relaxed);
    watcher.join();
    glDeleteFencesNV(SWARM_BUFFERS, frameFences.data());
    glDeleteBuffers(SWARM_BUFFERS, swarmBuffers.data());
    glDeleteBuffers(1, &layerQuad);
    glDeleteTextures(HUD_TEXTURES, hud.textures.data());
    glDeleteTextures(1, &dot);
    glDeleteTextures(1, &nebula);
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
