// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Fill Rate Lab: the NV2A's speed features from sdk/PERFORMANCE.md, switched live over one fill-heavy scene and
// timed on screen. Sixteen large, bumpy, opaque panels drift in front of each other, each covering most of the screen
// and textured from two mipmapped textures, about ten layers of overdraw, with a backdrop behind them all: the kind of
// work where the GPU's pixel pipeline and the memory bus, not the processor, decide the frame.
//
// Settings, chosen with the D-pad:
// - draw order: front to back, so the GPU rejects hidden pixels before texturing them (Z-cull), or back to front;
// - Z-cull: on, or off through xodk::graphics::gl::SetDepthCullingEnabled (for measuring: titles leave it on);
// - depth buffer: 24-bit (Z24S8, culled) or 16-bit (Z16, which the GPU does not cull);
// - colour: 32-bit (A8R8G8B8) or 16-bit (R5G6B5), half the bytes for every pixel written;
// - multisampling: off, 2x or 4x;
// - colour tiles: the window's colour buffers in the GPU's tiles (xodk::graphics::gpu::SetColorTilesEnabled) or not;
// - vertex data: floats (36 bytes a vertex) or shorts and bytes the GPU reads as they are (16 bytes).
// The depth buffer, colour, multisampling and colour tiles make the window and the OpenGL context again; draw order,
// Z-cull and vertex data change at once.
//
// The scene's GPU time is measured each frame from an idle GPU to glFinish after the scene's last draw (the widgets and
// the swap left out), averaged over half a second, and logged to the debug output once a second. The last few settings
// tried stay listed with their times. xemu draws on the PC's GPU and ignores tiles and Z-cull: the differences show only
// on a console.
//
// D-pad up and down choose a setting, left, right or A change it, BACK ends the title. The figures, the settings' list
// with their switches and choices, and the buttons' hints are XODK UI's widgets drawn over the OpenGL frame
// (ui::OpenOverlay), after the scene's time is taken.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace {

namespace gpu = xodk::graphics::gpu;
namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

constexpr float DEGREES_PER_RADIAN = 180.0f / std::numbers::pi_v<float>;

// --- The settings

enum class Row : uint8_t {
    DRAW_ORDER,
    DEPTH_CULLING,
    DEPTH_BUFFER,
    COLOUR,
    MULTISAMPLING,
    COLOUR_TILES,
    VERTEX_DATA,
    COUNT,
};

struct Settings {
    bool frontToBack = true;
    bool depthCulling = true;
    bool depth24 = true;
    bool colour32 = true;
    int samples = 1;  // 1, 2 or 4
    bool colourTiles = true;
    bool packedVertices = false;
};

const char *RowName(Row row)
{
    switch (row) {
    case Row::DRAW_ORDER:
        return "Draw order";
    case Row::DEPTH_CULLING:
        return "Z-cull";
    case Row::DEPTH_BUFFER:
        return "Depth buffer";
    case Row::COLOUR:
        return "Colour";
    case Row::MULTISAMPLING:
        return "Multisampling";
    case Row::COLOUR_TILES:
        return "Colour tiles";
    case Row::VERTEX_DATA:
        return "Vertex data";
    default:
        return "";
    }
}

// Whether a row is an on and off setting (a switch), and whether it is on.
bool IsSwitch(Row row)
{
    return row == Row::DEPTH_CULLING || row == Row::COLOUR_TILES;
}

bool IsOn(Row row, const Settings &settings)
{
    return row == Row::DEPTH_CULLING ? settings.depthCulling : settings.colourTiles;
}

// What an on and off setting that is on cannot do with the others as they are, or nothing.
std::string DescribeNote(Row row, const Settings &settings)
{
    if (row == Row::DEPTH_CULLING && settings.depthCulling && !settings.depth24)
        return "16-bit depth is never culled";
    if (row == Row::COLOUR_TILES && settings.colourTiles && settings.samples > 1)
        return "multisampled colour is never tiled";
    return "";
}

std::string DescribeValue(Row row, const Settings &settings)
{
    if (IsSwitch(row)) {
        std::string note = DescribeNote(row, settings);
        if (!IsOn(row, settings))
            return "off";
        return note.empty() ? "on" : "on (" + note + ")";
    }
    switch (row) {
    case Row::DRAW_ORDER:
        return settings.frontToBack ? "front to back, backdrop last" : "back to front, backdrop first";
    case Row::DEPTH_BUFFER:
        return settings.depth24 ? "24-bit" : "16-bit";
    case Row::COLOUR:
        return settings.colour32 ? "32-bit" : "16-bit";
    case Row::MULTISAMPLING:
        return settings.samples == 1 ? "off" : std::to_string(settings.samples) + "x";
    case Row::VERTEX_DATA:
        return settings.packedVertices ? "shorts and bytes, 16 bytes" : "floats, 36 bytes";
    default:
        return "";
    }
}

// The settings in a few words, for the list of results and the debug output.
std::string DescribeSettings(const Settings &settings)
{
    std::string text = settings.frontToBack ? "front to back" : "back to front";
    text += settings.depthCulling ? ", cull" : ", no cull";
    text += settings.depth24 ? ", Z24" : ", Z16";
    text += settings.colour32 ? ", 32-bit" : ", 16-bit";
    text += settings.samples == 1 ? ", 1x" : ", " + std::to_string(settings.samples) + "x";
    text += settings.colourTiles ? ", tiles" : ", no tiles";
    text += settings.packedVertices ? ", packed" : ", floats";
    return text;
}

// Steps a row's value forward or back; true when the change needs a new window and context.
bool ChangeValue(Row row, Settings &settings, int step)
{
    switch (row) {
    case Row::DRAW_ORDER:
        settings.frontToBack = !settings.frontToBack;
        return false;
    case Row::DEPTH_CULLING:
        settings.depthCulling = !settings.depthCulling;
        return false;
    case Row::DEPTH_BUFFER:
        settings.depth24 = !settings.depth24;
        return true;
    case Row::COLOUR:
        settings.colour32 = !settings.colour32;
        return true;
    case Row::MULTISAMPLING: {
        constexpr std::array<int, 3> CHOICES = {1, 2, 4};
        int index = static_cast<int>(std::find(CHOICES.begin(), CHOICES.end(), settings.samples) - CHOICES.begin());
        settings.samples = CHOICES[static_cast<size_t>((index + step + 3) % 3)];
        return true;
    }
    case Row::COLOUR_TILES:
        settings.colourTiles = !settings.colourTiles;
        return true;
    case Row::VERTEX_DATA:
        settings.packedVertices = !settings.packedVertices;
        return false;
    default:
        return false;
    }
}

// --- The panels' geometry

constexpr int PANELS = 16;
constexpr int GRID_COLUMNS = 40;
constexpr int GRID_ROWS = 24;
constexpr int VERTICES_PER_PANEL = (GRID_COLUMNS + 1) * (GRID_ROWS + 1);
constexpr int INDICES_PER_PANEL = GRID_COLUMNS * GRID_ROWS * 6;
// A panel spans this much either side of its centre, in its own units, before its scale.
constexpr float PANEL_HALF_WIDTH = 1.6f;
constexpr float PANEL_HALF_HEIGHT = 0.9f;
// Positions and texture coordinates are whole numbers in both vertex formats, so shorts hold them as they are; the
// modelview and texture matrices scale them back by these.
constexpr float POSITION_UNITS = 4096.0f;
constexpr float TEXTURE_UNITS = 1024.0f;
constexpr float TEXTURE_REPEATS = 3.0f;

struct FloatVertex {
    float position[3];
    float textureCoordinates[2];
    float colour[4];
};
static_assert(sizeof(FloatVertex) == 36);

// What the NV2A reads in place besides floats: shorts that are not normalised, and colour as four bytes.
struct PackedVertex {
    int16_t position[4];  // the fourth only pads the vertex to whole words
    int16_t textureCoordinates[2];
    uint8_t colour[4];
};
static_assert(sizeof(PackedVertex) == 16);

// Each panel's tint (red, green, blue), in turn.
constexpr std::array<std::array<float, 3>, 6> TINTS = {{
    {1.0f, 0.55f, 0.35f},
    {0.35f, 0.75f, 1.0f},
    {0.6f, 1.0f, 0.45f},
    {1.0f, 0.85f, 0.4f},
    {0.85f, 0.45f, 1.0f},
    {0.4f, 1.0f, 0.9f},
}};

// The height of a panel's bumps at (x, y), and its slopes along x and y.
struct Bump {
    float height;
    float slopeX;
    float slopeY;
};

Bump BumpAt(int panel, float x, float y)
{
    constexpr float AMPLITUDE = 0.08f;
    float frequencyX = 4.0f + 0.5f * static_cast<float>(panel % 3);
    float frequencyY = 5.0f + 0.7f * static_cast<float>(panel % 4);
    float phase = 1.3f * static_cast<float>(panel);
    float along = std::sin(x * frequencyX + phase);
    float across = std::cos(y * frequencyY - phase);
    return Bump{AMPLITUDE * along * across, AMPLITUDE * frequencyX * std::cos(x * frequencyX + phase) * across,
                -AMPLITUDE * frequencyY * along * std::sin(y * frequencyY - phase)};
}

// Every panel's vertices in both formats, the same numbers in each: a grid with bumps, its colour the panel's tint shaded
// by a light from the upper left.
void BuildPanels(std::vector<FloatVertex> &floats, std::vector<PackedVertex> &packed)
{
    const float lightLength = std::sqrt(0.4f * 0.4f + 0.6f * 0.6f + 0.7f * 0.7f);
    const float light[3] = {-0.4f / lightLength, 0.6f / lightLength, 0.7f / lightLength};
    for (int panel = 0; panel < PANELS; panel++) {
        const std::array<float, 3> &tint = TINTS[static_cast<size_t>(panel) % TINTS.size()];
        for (int row = 0; row <= GRID_ROWS; row++) {
            for (int column = 0; column <= GRID_COLUMNS; column++) {
                float u = static_cast<float>(column) / GRID_COLUMNS;
                float v = static_cast<float>(row) / GRID_ROWS;
                float x = (2.0f * u - 1.0f) * PANEL_HALF_WIDTH;
                float y = (2.0f * v - 1.0f) * PANEL_HALF_HEIGHT;
                Bump bump = BumpAt(panel, x, y);
                float normalLength = std::sqrt(bump.slopeX * bump.slopeX + bump.slopeY * bump.slopeY + 1.0f);
                float facing = (-bump.slopeX * light[0] - bump.slopeY * light[1] + light[2]) / normalLength;
                float shade = 0.4f + 0.6f * std::max(0.0f, facing);

                PackedVertex vertex{};
                vertex.position[0] = static_cast<int16_t>(std::lround(x * POSITION_UNITS));
                vertex.position[1] = static_cast<int16_t>(std::lround(y * POSITION_UNITS));
                vertex.position[2] = static_cast<int16_t>(std::lround(bump.height * POSITION_UNITS));
                vertex.textureCoordinates[0] = static_cast<int16_t>(std::lround(u * TEXTURE_REPEATS * TEXTURE_UNITS));
                vertex.textureCoordinates[1] = static_cast<int16_t>(std::lround(v * TEXTURE_REPEATS * TEXTURE_UNITS * 0.6f));
                for (int channel = 0; channel < 3; channel++)
                    vertex.colour[channel] = static_cast<uint8_t>(std::lround(255.0f * std::min(1.0f, tint[static_cast<size_t>(channel)] * shade)));
                vertex.colour[3] = 255;
                packed.push_back(vertex);

                FloatVertex same{};
                for (int component = 0; component < 3; component++)
                    same.position[component] = vertex.position[component];
                for (int component = 0; component < 2; component++)
                    same.textureCoordinates[component] = vertex.textureCoordinates[component];
                for (int channel = 0; channel < 4; channel++)
                    same.colour[channel] = static_cast<float>(vertex.colour[channel]) / 255.0f;
                floats.push_back(same);
            }
        }
    }
}

// The triangles of one panel's grid, shared by every panel.
std::vector<GLushort> BuildIndices()
{
    std::vector<GLushort> indices;
    indices.reserve(INDICES_PER_PANEL);
    for (int row = 0; row < GRID_ROWS; row++) {
        for (int column = 0; column < GRID_COLUMNS; column++) {
            auto corner = static_cast<GLushort>(row * (GRID_COLUMNS + 1) + column);
            auto above = static_cast<GLushort>(corner + GRID_COLUMNS + 1);
            for (GLushort index : {corner, static_cast<GLushort>(corner + 1), static_cast<GLushort>(above + 1), corner,
                                   static_cast<GLushort>(above + 1), above})
                indices.push_back(index);
        }
    }
    return indices;
}

// --- The textures

constexpr int TEXTURE_SIDE = 256;

GLuint MakeTexture(const std::vector<GLubyte> &pixels)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, TEXTURE_SIDE, TEXTURE_SIDE, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    return texture;
}

// Rounded tiles with dark grout and a little grain: the panels' surface.
GLuint MakeTileTexture()
{
    constexpr int TILE = 32;
    std::vector<GLubyte> pixels(TEXTURE_SIDE * TEXTURE_SIDE * 4);
    for (int y = 0; y < TEXTURE_SIDE; y++) {
        for (int x = 0; x < TEXTURE_SIDE; x++) {
            int offsetX = (y / TILE) % 2 == 0 ? x : x + TILE / 2;
            float insideX = static_cast<float>(offsetX % TILE) / TILE - 0.5f;
            float insideY = static_cast<float>(y % TILE) / TILE - 0.5f;
            float edge = std::max(std::abs(insideX), std::abs(insideY));
            float tile = std::clamp((0.47f - edge) * 30.0f, 0.0f, 1.0f);
            float grain = 0.9f + 0.1f * std::sin(static_cast<float>(x * 7 + y * 13)) * std::cos(static_cast<float>(x * 3 - y * 5));
            float level = (0.25f + 0.75f * tile * (1.0f - 0.6f * edge)) * grain;
            GLubyte *pixel = &pixels[static_cast<size_t>((y * TEXTURE_SIDE + x) * 4)];
            pixel[0] = static_cast<GLubyte>(255.0f * level);
            pixel[1] = static_cast<GLubyte>(255.0f * level);
            pixel[2] = static_cast<GLubyte>(255.0f * level);
            pixel[3] = 255;
        }
    }
    return MakeTexture(pixels);
}

// Soft bright streaks over a dim ground: light running over the panels as unit 1 scrolls it.
GLuint MakeGlowTexture()
{
    constexpr float TURN = 2.0f * std::numbers::pi_v<float> / TEXTURE_SIDE;
    std::vector<GLubyte> pixels(TEXTURE_SIDE * TEXTURE_SIDE * 4);
    for (int y = 0; y < TEXTURE_SIDE; y++) {
        for (int x = 0; x < TEXTURE_SIDE; x++) {
            float wave = std::sin(TURN * static_cast<float>(2 * x + y)) + 0.5f * std::sin(TURN * static_cast<float>(5 * y - 3 * x));
            float level = 0.55f + 0.45f * std::clamp(wave * 0.7f, -1.0f, 1.0f);
            GLubyte *pixel = &pixels[static_cast<size_t>((y * TEXTURE_SIDE + x) * 4)];
            pixel[0] = static_cast<GLubyte>(255.0f * level);
            pixel[1] = static_cast<GLubyte>(255.0f * std::min(1.0f, level * 1.05f));
            pixel[2] = static_cast<GLubyte>(255.0f * std::min(1.0f, level * 1.15f));
            pixel[3] = 255;
        }
    }
    return MakeTexture(pixels);
}

// --- The window, its context and what lives in it

struct Graphics {
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
    int width = 0;
    int height = 0;
    GLuint tileTexture = 0;
    GLuint glowTexture = 0;
    GLuint floatBuffer = 0;
    GLuint packedBuffer = 0;
    GLuint indexBuffer = 0;
};

// Closes the widgets first: they hold the GPU, which must stop with the context so the next one starts it with its own
// framebuffers.
void Close(Graphics &graphics)
{
    ui::Close();
    if (graphics.context != nullptr) {
        const GLuint textures[] = {graphics.tileTexture, graphics.glowTexture};
        const GLuint buffers[] = {graphics.floatBuffer, graphics.packedBuffer, graphics.indexBuffer};
        glDeleteTextures(2, textures);
        glDeleteBuffers(3, buffers);
        SDL_GL_DestroyContext(graphics.context);
    }
    if (graphics.window != nullptr)
        SDL_DestroyWindow(graphics.window);
    graphics = Graphics{};
}

// The textures, the vertex and index buffers and the GL state every frame starts from.
void CreateResources(Graphics &graphics)
{
    graphics.tileTexture = MakeTileTexture();
    graphics.glowTexture = MakeGlowTexture();

    std::vector<FloatVertex> floats;
    std::vector<PackedVertex> packed;
    BuildPanels(floats, packed);
    std::vector<GLushort> indices = BuildIndices();
    GLuint buffers[3] = {};
    glGenBuffers(3, buffers);
    graphics.floatBuffer = buffers[0];
    graphics.packedBuffer = buffers[1];
    graphics.indexBuffer = buffers[2];
    glBindBuffer(GL_ARRAY_BUFFER, graphics.floatBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(floats.size() * sizeof(FloatVertex)), floats.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, graphics.packedBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(packed.size() * sizeof(PackedVertex)), packed.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, graphics.indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(GLushort)), indices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    for (GLenum unit : {GL_TEXTURE0, GL_TEXTURE1}) {
        glActiveTexture(unit);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    }
    glActiveTexture(GL_TEXTURE0);
}

// Makes the window at mode and its context with settings' framebuffers, and opens the widgets over it; false with
// SDL_GetError set on failure.
bool Open(Graphics &graphics, const SDL_DisplayMode &mode, const Settings &settings)
{
    Close(graphics);
    // Colour tiles apply to the framebuffers the GPU makes from here on, so before the context.
    gpu::SetColorTilesEnabled(settings.colourTiles);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, settings.colour32 ? 8 : 5);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, settings.colour32 ? 8 : 6);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, settings.colour32 ? 8 : 5);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, settings.colour32 ? 8 : 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, settings.depth24 ? 24 : 16);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, settings.samples > 1 ? 1 : 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, settings.samples > 1 ? settings.samples : 0);
    graphics.window = SDL_CreateWindow("GL Fill Rate Lab", mode.w, mode.h, SDL_WINDOW_OPENGL);
    if (graphics.window == nullptr || !SDL_SetWindowFullscreenMode(graphics.window, &mode))
        return false;
    graphics.context = SDL_GL_CreateContext(graphics.window);
    if (graphics.context == nullptr)
        return false;
    SDL_GL_SetSwapInterval(1);
    SDL_GetWindowSizeInPixels(graphics.window, &graphics.width, &graphics.height);
    CreateResources(graphics);
    // A new context starts with the culling on.
    if (!xodk::graphics::gl::SetDepthCullingEnabled(settings.depthCulling)) {
        SDL_SetError("no current OpenGL context");
        return false;
    }
    // The widgets over the OpenGL frame: the window keeps the screen, its swap shows them.
    if (!ui::OpenOverlay())
        std::printf("gl_fill_rate_lab: the widgets did not open\n");
    return true;
}

// 1280 x 720 when the AV pack and the dashboard allow it, else 640 x 480, else the first mode SDL lists.
bool ChooseMode(SDL_DisplayMode &chosen)
{
    int count = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &count);
    if (modes == nullptr || count == 0) {
        SDL_free(modes);
        return false;
    }
    chosen = *modes[0];
    int best = 0;
    for (int index = 0; index < count; index++) {
        const SDL_DisplayMode &mode = *modes[index];
        int rank = SDL_BYTESPERPIXEL(mode.format) != 4 ? 0 : mode.w == 1280 && mode.h == 720 ? 2 : mode.w == 640 && mode.h == 480 ? 1 : 0;
        if (rank > best) {
            best = rank;
            chosen = mode;
        }
    }
    SDL_free(modes);
    return true;
}

// --- The scene

constexpr float NEAREST_PANEL = 3.0f;
constexpr float PANEL_SPACING = 0.55f;
constexpr float PANEL_SIZE_PER_DISTANCE = 0.4f;

// Where a panel is at time seconds: its centre, its turns about the view's vertical and depth axes, and its scale.
struct Placement {
    float x;
    float y;
    float distance;
    float tiltDegrees;
    float rollDegrees;
    float scale;
};

Placement PlaceAt(int panel, float time)
{
    auto index = static_cast<float>(panel);
    float distance = NEAREST_PANEL + PANEL_SPACING * index + 0.15f * std::sin(time * 0.5f + index);
    Placement placement{};
    placement.distance = distance;
    placement.x = 0.45f * distance * std::sin(time * 0.23f + index * 1.9f);
    placement.y = 0.28f * distance * std::cos(time * 0.19f + index * 2.7f);
    placement.tiltDegrees = 15.0f * std::sin(time * 0.21f + index * 0.8f);
    placement.rollDegrees = DEGREES_PER_RADIAN * 0.2f * std::sin(time * 0.3f + index);
    placement.scale = PANEL_SIZE_PER_DISTANCE * distance;
    return placement;
}

// The camera looks down -z from the origin, 60 degrees high.
void SetUpProjection(const Graphics &graphics)
{
    glViewport(0, 0, graphics.width, graphics.height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(graphics.width) / graphics.height;
    constexpr double HALF_HEIGHT_AT_NEAR = 0.577;
    glFrustum(-HALF_HEIGHT_AT_NEAR * aspect, HALF_HEIGHT_AT_NEAR * aspect, -HALF_HEIGHT_AT_NEAR, HALF_HEIGHT_AT_NEAR, 1.0, 40.0);
}

// Unit 0 maps the tiles once per TEXTURE_UNITS, unit 1 the glow larger and drifting; both read the same coordinates.
void SetUpTextures(const Graphics &graphics, float time)
{
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, graphics.glowTexture);
    glEnable(GL_TEXTURE_2D);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glTranslatef(0.05f * time, 0.02f * time, 0.0f);
    glScalef(0.37f / TEXTURE_UNITS, 0.37f / TEXTURE_UNITS, 1.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, graphics.tileTexture);
    glEnable(GL_TEXTURE_2D);
    glLoadIdentity();
    glScalef(1.0f / TEXTURE_UNITS, 1.0f / TEXTURE_UNITS, 1.0f);
    glMatrixMode(GL_MODELVIEW);
}

// Turns both units off and gives unit 0 back its plain texture matrix, for the backdrop.
void DisableTextures()
{
    glActiveTexture(GL_TEXTURE1);
    glDisable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_TEXTURE_2D);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
}

// Points the arrays at one panel's vertices in the buffer of the chosen format.
void PointArraysAt(const Graphics &graphics, int panel, bool packed)
{
    size_t stride = packed ? sizeof(PackedVertex) : sizeof(FloatVertex);
    size_t start = static_cast<size_t>(panel) * VERTICES_PER_PANEL * stride;
    auto at = [start](size_t offset) {
        return reinterpret_cast<const void *>(start + offset);
    };
    glBindBuffer(GL_ARRAY_BUFFER, packed ? graphics.packedBuffer : graphics.floatBuffer);
    if (packed) {
        glVertexPointer(3, GL_SHORT, sizeof(PackedVertex), at(offsetof(PackedVertex, position)));
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(PackedVertex), at(offsetof(PackedVertex, colour)));
    } else {
        glVertexPointer(3, GL_FLOAT, sizeof(FloatVertex), at(offsetof(FloatVertex, position)));
        glColorPointer(4, GL_FLOAT, sizeof(FloatVertex), at(offsetof(FloatVertex, colour)));
    }
    for (GLenum unit : {GL_TEXTURE0, GL_TEXTURE1}) {
        glClientActiveTexture(unit);
        if (packed)
            glTexCoordPointer(2, GL_SHORT, sizeof(PackedVertex), at(offsetof(PackedVertex, textureCoordinates)));
        else
            glTexCoordPointer(2, GL_FLOAT, sizeof(FloatVertex), at(offsetof(FloatVertex, textureCoordinates)));
    }
    glClientActiveTexture(GL_TEXTURE0);
}

void EnableArrays(bool enabled)
{
    auto set = [enabled](GLenum array) {
        if (enabled)
            glEnableClientState(array);
        else
            glDisableClientState(array);
    };
    set(GL_VERTEX_ARRAY);
    set(GL_COLOR_ARRAY);
    for (GLenum unit : {GL_TEXTURE0, GL_TEXTURE1}) {
        glClientActiveTexture(unit);
        set(GL_TEXTURE_COORD_ARRAY);
    }
    glClientActiveTexture(GL_TEXTURE0);
}

// The panels in the order settings ask for, sorted by their distance each frame.
void DrawPanels(const Graphics &graphics, const Settings &settings, float time)
{
    std::array<Placement, PANELS> placements{};
    std::array<int, PANELS> order{};
    for (int panel = 0; panel < PANELS; panel++) {
        placements[static_cast<size_t>(panel)] = PlaceAt(panel, time);
        order[static_cast<size_t>(panel)] = panel;
    }
    std::sort(order.begin(), order.end(), [&placements, &settings](int left, int right) {
        float leftDistance = placements[static_cast<size_t>(left)].distance;
        float rightDistance = placements[static_cast<size_t>(right)].distance;
        return settings.frontToBack ? leftDistance < rightDistance : leftDistance > rightDistance;
    });

    SetUpTextures(graphics, time);
    EnableArrays(true);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, graphics.indexBuffer);
    for (int panel : order) {
        const Placement &placement = placements[static_cast<size_t>(panel)];
        glLoadIdentity();
        glTranslatef(placement.x, placement.y, -placement.distance);
        glRotatef(placement.tiltDegrees, 0.0f, 1.0f, 0.0f);
        glRotatef(placement.rollDegrees, 0.0f, 0.0f, 1.0f);
        glScalef(placement.scale / POSITION_UNITS, placement.scale / POSITION_UNITS, placement.scale / POSITION_UNITS);
        PointArraysAt(graphics, panel, settings.packedVertices);
        glDrawRangeElements(GL_TRIANGLES, 0, VERTICES_PER_PANEL - 1, INDICES_PER_PANEL, GL_UNSIGNED_SHORT, nullptr);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    EnableArrays(false);
    DisableTextures();
}

// A night-blue gradient over the whole screen at the far end of the depth range: behind every panel, so drawn last it
// is culled wherever they cover it.
void DrawBackdrop()
{
    constexpr float FAR = 0.999f;
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glBegin(GL_QUADS);
    glColor3f(0.02f, 0.03f, 0.08f);
    glVertex3f(-1.0f, -1.0f, FAR);
    glVertex3f(1.0f, -1.0f, FAR);
    glColor3f(0.1f, 0.14f, 0.3f);
    glVertex3f(1.0f, 1.0f, FAR);
    glVertex3f(-1.0f, 1.0f, FAR);
    glEnd();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

// The frame's scene: nearest first with the backdrop last, or farthest first with the backdrop first. The backdrop
// covers the screen, so only depth (and stencil, with it) is cleared.
void DrawScene(const Graphics &graphics, const Settings &settings, float time)
{
    SetUpProjection(graphics);
    glClear(GL_DEPTH_BUFFER_BIT);
    if (!settings.frontToBack)
        DrawBackdrop();
    DrawPanels(graphics, settings, time);
    if (settings.frontToBack)
        DrawBackdrop();
}

// --- The widgets

// The layout in logical units (ui::GetScreenArea: 854 x 480 at 720p, 640 x 480 at 480p).
constexpr float PANEL_MARGIN = 16;
constexpr float PANEL_WIDTH = 600;
constexpr float PANEL_PADDING = 12;
constexpr float LINE_HEIGHT = 12;
constexpr float ROW_HEIGHT = 18;
constexpr float GAP = 6;
constexpr float SECTION_HEIGHT = 16;
constexpr float VALUE_X = 150;
constexpr float NOTE_GAP = 10;
constexpr float HINTS_FROM_BOTTOM = 32;
constexpr size_t RESULTS_SHOWN = 4;

// The figures at the top of the panel, label and value, made again twice a second so they can be read.
struct Figure {
    std::string label;
    std::string value;
};

// The settings' rows: the chosen one under the selection bar, each value as a switch or between arrows.
void DrawSettings(ui::Panel &panel, const Settings &settings, Row chosen, ui::ListState &list)
{
    const ui::Theme &theme = ui::GetTheme();
    constexpr int ROWS = static_cast<int>(Row::COUNT);
    float height = ROW_HEIGHT * ROWS;
    ui::ListView view = ui::BeginList(ui::Rect{panel.x, panel.y, panel.width, height}, ROWS, ROW_HEIGHT, static_cast<int>(chosen), list);
    for (int index = 0; index < ROWS; index++) {
        if (!ui::IsRowVisible(view, index))
            continue;
        auto row = static_cast<Row>(index);
        bool selected = row == chosen;
        ui::Rect area = ui::ListRow(view, index);
        ui::DrawText(area.x + 16, area.y + 5, RowName(row), selected ? theme.accentPale : theme.text);
        float x = area.x + VALUE_X;
        if (!IsSwitch(row)) {
            ui::DrawSelector(x, area.y + 2, DescribeValue(row, settings), true, true);
            continue;
        }
        x += ui::DrawSwitch(x, area.y + 3, IsOn(row, settings), selected) + NOTE_GAP;
        std::string note = DescribeNote(row, settings);
        if (!note.empty())
            ui::DrawText(x, area.y + 5, note, theme.warning);
    }
    ui::EndList(view);
    panel.y += height;
}

// The panel: the figures, the settings, the last settings measured and what failed; the buttons' hints at the bottom.
void DrawHud(const std::vector<Figure> &figures, const Settings &settings, Row chosen, ui::ListState &list, const std::vector<std::string> &results,
             const std::string &error)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    float height = 2 * PANEL_PADDING + LINE_HEIGHT * static_cast<float>(figures.size()) + GAP + ROW_HEIGHT * static_cast<float>(Row::COUNT) + GAP +
                   SECTION_HEIGHT + LINE_HEIGHT * static_cast<float>(RESULTS_SHOWN + 1);
    ui::Panel panel = ui::DrawPanel(ui::Rect{PANEL_MARGIN, PANEL_MARGIN, std::min(PANEL_WIDTH, screen.w - 2 * PANEL_MARGIN), height}, PANEL_PADDING);
    for (size_t index = 0; index < figures.size(); index++) {
        ui::DrawText(panel.x, panel.y, figures[index].label, theme.dimText);
        // The scene's time is what the lab measures: it stands out.
        ui::DrawText(panel.x + VALUE_X, panel.y, figures[index].value, index == 2 ? theme.accentLight : theme.text);
        panel.y += LINE_HEIGHT;
    }
    panel.y += GAP;
    DrawSettings(panel, settings, chosen, list);
    panel.y += GAP;
    ui::DrawPanelSection(panel, "MEASURED");
    if (results.empty())
        ui::DrawText(panel.x, panel.y, "change a setting to compare", theme.dimText);
    for (const std::string &result : results) {
        ui::DrawText(panel.x, panel.y, result, theme.text);
        panel.y += LINE_HEIGHT;
    }
    if (!error.empty())
        ui::DrawText(panel.x, panel.bottom - LINE_HEIGHT, error, theme.warning);
    ui::DrawHints(PANEL_MARGIN, screen.h - HINTS_FROM_BOTTOM,
                  {{ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "CHOOSE"},
                   {ui::ArrowGlyph(ui::ButtonShape::LEFT_RIGHT), "CHANGE"},
                   {ui::GamepadGlyph(Button::BACK), "END"}});
}

// --- The title

// The averages of the frames measured since the last HUD update.
struct Timing {
    double sceneMilliseconds = 0.0;
    double frameMilliseconds = 0.0;
};

std::vector<Figure> MakeFigures(const Graphics &graphics, const Timing &timing)
{
    constexpr int TRIANGLES = PANELS * GRID_COLUMNS * GRID_ROWS * 2;
    constexpr double MEBIBYTE = 1024.0 * 1024.0;
    char line[160];
    std::vector<Figure> figures;
    SDL_snprintf(line, sizeof(line), "%d x %d, %d triangles", graphics.width, graphics.height, TRIANGLES);
    figures.push_back({"Fill rate lab", line});
    // The multisampled buffers, the textures and the vertices live in the GPU heap, beside the framebuffers.
    SDL_snprintf(line, sizeof(line), "framebuffers %.1f MiB, GPU heap %.1f MiB", static_cast<double>(gpu::GetFramebufferBytes()) / MEBIBYTE,
                 static_cast<double>(gpu::GetMemoryStatistics().usedBytes) / MEBIBYTE);
    figures.push_back({"Memory", line});
    SDL_snprintf(line, sizeof(line), "%.2f ms   (frame %.1f ms)", timing.sceneMilliseconds, timing.frameMilliseconds);
    figures.push_back({"Scene on the GPU", line});
    return figures;
}

// Shows what failed and its reason in a message box, or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("gl_fill_rate_lab: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "GL Fill Rate Lab", message.c_str(), nullptr) &&
        xodk::graphics::video::SetMode(640, 480, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ)) {
        xodk::debug::screen::Print("%s\n", message.c_str());
        SDL_Delay(10000);
    }
    SDL_Quit();
    return 1;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        return Fail("SDL_Init");
    SDL_DisplayMode mode{};
    if (!ChooseMode(mode))
        return Fail("No video modes");
    // Two colour buffers leave room for multisampling at 720p.
    SDL_SetHint(SDL_HINT_VIDEO_DOUBLE_BUFFER, "1");
    Settings settings;
    Graphics graphics;
    if (!Open(graphics, mode, settings))
        return Fail("Window or context");

    // Frames left out after a change (first uses cost), then the sums of the frames measured.
    constexpr int SETTLING_FRAMES = 10;
    int settlingFrames = SETTLING_FRAMES;
    double sceneSum = 0.0;
    double frameSum = 0.0;
    int framesSummed = 0;
    Timing timing;
    bool timingValid = false;
    std::vector<std::string> results;
    std::string error;
    Row chosen = Row::DRAW_ORDER;
    ui::ListState list;
    std::vector<Figure> figures;
    Uint64 start = SDL_GetTicksNS();
    Uint64 lastFrame = start;
    Uint64 nextHudUpdate = 0;
    Uint64 nextLog = start + SDL_NS_PER_SECOND;
    bool running = true;
    while (running) {
        Settings asked = settings;
        bool reopen = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                continue;
            constexpr int ROWS = static_cast<int>(Row::COUNT);
            switch (event.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_UP:
                chosen = static_cast<Row>((static_cast<int>(chosen) + ROWS - 1) % ROWS);
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                chosen = static_cast<Row>((static_cast<int>(chosen) + 1) % ROWS);
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
                reopen = ChangeValue(chosen, asked, -1) || reopen;
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
            case SDL_GAMEPAD_BUTTON_SOUTH:
                reopen = ChangeValue(chosen, asked, 1) || reopen;
                break;
            case SDL_GAMEPAD_BUTTON_BACK:
                running = false;
                break;
            default:
                break;
            }
            nextHudUpdate = 0;
        }

        // A change keeps the last settings' time in the list, then starts measuring afresh.
        bool changed = DescribeSettings(asked) != DescribeSettings(settings);
        if (changed) {
            if (timingValid) {
                char line[160];
                SDL_snprintf(line, sizeof(line), "%s:  %.2f ms", DescribeSettings(settings).c_str(), timing.sceneMilliseconds);
                results.insert(results.begin(), line);
                if (results.size() > RESULTS_SHOWN)
                    results.pop_back();
            }
            error.clear();
            if (reopen && !Open(graphics, mode, asked)) {
                // No memory for these framebuffers (4x at 720p, say): the settings stay as they were.
                error = std::string("Could not make ") + RowName(chosen) + " " + DescribeValue(chosen, asked) + ": " + SDL_GetError();
                if (!Open(graphics, mode, settings))
                    return Fail("Window or context");
            } else {
                settings = asked;
                if (!xodk::graphics::gl::SetDepthCullingEnabled(settings.depthCulling))
                    return Fail("No current OpenGL context");
            }
            settlingFrames = SETTLING_FRAMES;
            sceneSum = 0.0;
            frameSum = 0.0;
            framesSummed = 0;
            timing = Timing{};
            timingValid = false;
            lastFrame = SDL_GetTicksNS();
        }

        // The scene alone, from an idle GPU to the end of its last draw.
        float time = static_cast<float>(SDL_GetTicksNS() - start) / SDL_NS_PER_SECOND;
        glFinish();
        Uint64 sceneStart = SDL_GetTicksNS();
        DrawScene(graphics, settings, time);
        glFinish();
        Uint64 sceneEnd = SDL_GetTicksNS();
        ui::BeginFrame();
        DrawHud(figures, settings, chosen, list, results, error);
        ui::EndFrame();
        SDL_GL_SwapWindow(graphics.window);

        Uint64 now = SDL_GetTicksNS();
        if (settlingFrames > 0) {
            settlingFrames--;
        } else {
            sceneSum += static_cast<double>(sceneEnd - sceneStart) / SDL_NS_PER_MS;
            frameSum += static_cast<double>(now - lastFrame) / SDL_NS_PER_MS;
            framesSummed++;
        }
        lastFrame = now;
        if (now >= nextHudUpdate) {
            if (framesSummed > 0) {
                timing = Timing{sceneSum / framesSummed, frameSum / framesSummed};
                timingValid = true;
                sceneSum = 0.0;
                frameSum = 0.0;
                framesSummed = 0;
            }
            figures = MakeFigures(graphics, timing);
            nextHudUpdate = now + SDL_NS_PER_SECOND / 2;
        }
        if (now >= nextLog) {
            std::printf("gl_fill_rate_lab: %s: scene %.2f ms on the GPU, frame %.2f ms, GL error 0x%04X\n", DescribeSettings(settings).c_str(),
                        timing.sceneMilliseconds, timing.frameMilliseconds, glGetError());
            nextLog = now + SDL_NS_PER_SECOND;
        }
    }
    Close(graphics);
    SDL_Quit();
    return 0;
}
