// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Video on Mesh: an MPEG clip as the texture of 3D objects. xodk::media::video decodes the clip frame by frame
// (NextFrame), and DrawFrameToTexture converts each new picture to RGB on the GPU into one OpenGL texture of the
// picture's size, which then covers a television's screen, the faces of a spinning cube and a flag waving on its pole.
// The clip's sound plays on the player's own voice (StartSound); its clock (GetSoundSeconds) says when each picture is
// due, and at the clip's end Rewind starts picture and sound again together, so the clip loops. BACK on a pad (or
// Escape) ends the title; the frame rate and the clip's pictures a second go to the debug output once a second.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>
#include <xodk.hpp>

namespace {

namespace math = xodk::math;
namespace video = xodk::media::video;
using math::Vector3;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float>;

// The clip, as the Makefile puts it on the disc.
constexpr const char *CLIP_PATH = "D:\\clip.mpg";

// The size of the picture shown when there is no clip.
constexpr int STAND_IN_WIDTH = 320;
constexpr int STAND_IN_HEIGHT = 240;

// --- The video texture

// The texture every object draws with, at the picture's size: BGRA, the GPU's own order, which DrawFrameToTexture
// draws into as it is. With sides that are not powers of two it is linear (one level, clamped).
GLuint CreateVideoTexture(int width, int height)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    return texture;
}

// A grey checkerboard in squares of 20 pixels, for when the clip is missing.
void FillStandIn(GLuint texture)
{
    std::vector<uint32_t> texels(static_cast<size_t>(STAND_IN_WIDTH) * STAND_IN_HEIGHT);
    for (int y = 0; y < STAND_IN_HEIGHT; y++) {
        for (int x = 0; x < STAND_IN_WIDTH; x++)
            texels[static_cast<size_t>(y * STAND_IN_WIDTH + x)] = ((x / 20 + y / 20) % 2) != 0 ? 0xFFB4B4B4u : 0xFF3C3C3Cu;
    }
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, STAND_IN_WIDTH, STAND_IN_HEIGHT, GL_BGRA, GL_UNSIGNED_BYTE, texels.data());
}

// --- The clip

// The clip, the next picture it decoded (drawn into the texture once the clock reaches its time), and its clock: the
// sound's, or the processor's when the clip has none.
struct Clip {
    video::Video *video = nullptr;
    video::Frame next{};
    bool haveNext = false;
    double lastTime = 0.0;  // the time of the last picture drawn
    double framePeriod = 1.0 / 30.0;
    bool withSound = false;
    Uint64 startTicks = 0;  // the processor's clock's start, without sound
    uint32_t shownThisSecond = 0;
};

double ClipSeconds(const Clip &clip)
{
    if (clip.withSound)
        return video::GetSoundSeconds(*clip.video);
    return static_cast<double>(SDL_GetTicks() - clip.startTicks) / 1000.0;
}

// From the clip's start again: Rewind starts its sound (and so its clock) over too.
void RestartClip(Clip &clip)
{
    video::Rewind(*clip.video);
    clip.startTicks = SDL_GetTicks();
    clip.haveNext = video::NextFrame(*clip.video, &clip.next);
}

// Brings the texture up to the clock: every picture whose time has come is drawn into it (a picture's planes are valid
// only until the next NextFrame, so each is drawn before the next is decoded); once the last picture has had its time,
// the clip starts again.
void AdvanceClip(Clip &clip, GLuint texture)
{
    const double seconds = ClipSeconds(clip);
    if (!clip.haveNext && seconds >= clip.lastTime + clip.framePeriod) {
        RestartClip(clip);
        return;
    }
    while (clip.haveNext && clip.next.time <= seconds) {
        if (!video::DrawFrameToTexture(*clip.video, clip.next, texture))
            std::printf("video_on_mesh: no GPU memory for the picture\n");
        clip.lastTime = clip.next.time;
        clip.shownThisSecond++;
        clip.haveNext = video::NextFrame(*clip.video, &clip.next);
    }
}

// --- The scene

// A box of half-sizes half around the origin, each face with its normal.
void DrawBox(const Vector3 &half)
{
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 0.0f, 1.0f);
    glVertex3f(-half.x, -half.y, half.z);
    glVertex3f(half.x, -half.y, half.z);
    glVertex3f(half.x, half.y, half.z);
    glVertex3f(-half.x, half.y, half.z);
    glNormal3f(0.0f, 0.0f, -1.0f);
    glVertex3f(half.x, -half.y, -half.z);
    glVertex3f(-half.x, -half.y, -half.z);
    glVertex3f(-half.x, half.y, -half.z);
    glVertex3f(half.x, half.y, -half.z);
    glNormal3f(1.0f, 0.0f, 0.0f);
    glVertex3f(half.x, -half.y, half.z);
    glVertex3f(half.x, -half.y, -half.z);
    glVertex3f(half.x, half.y, -half.z);
    glVertex3f(half.x, half.y, half.z);
    glNormal3f(-1.0f, 0.0f, 0.0f);
    glVertex3f(-half.x, -half.y, -half.z);
    glVertex3f(-half.x, -half.y, half.z);
    glVertex3f(-half.x, half.y, half.z);
    glVertex3f(-half.x, half.y, -half.z);
    glNormal3f(0.0f, 1.0f, 0.0f);
    glVertex3f(-half.x, half.y, half.z);
    glVertex3f(half.x, half.y, half.z);
    glVertex3f(half.x, half.y, -half.z);
    glVertex3f(-half.x, half.y, -half.z);
    glNormal3f(0.0f, -1.0f, 0.0f);
    glVertex3f(-half.x, -half.y, -half.z);
    glVertex3f(half.x, -half.y, -half.z);
    glVertex3f(half.x, -half.y, half.z);
    glVertex3f(-half.x, -half.y, half.z);
    glEnd();
}

// A cube of half-size half with the video on every face (texture coordinates, normals): lit, the texture modulating the
// light.
void DrawVideoCube(float half)
{
    // Each face: its normal and the corners' directions along its right and up, so the picture stands upright.
    struct Face {
        Vector3 normal;
        Vector3 right;
        Vector3 up;
    };
    static const Face FACES[6] = {
        {{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},  {{0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
        {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}}, {{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}},
        {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}, {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
    };
    // The corners counter-clockwise from the bottom left, and where they are in the picture (its top at t = 0).
    constexpr float CORNERS[4][4] = {{-1.0f, -1.0f, 0.0f, 1.0f}, {1.0f, -1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f, 0.0f}};
    glBegin(GL_QUADS);
    for (const Face &face : FACES) {
        glNormal3f(face.normal.x, face.normal.y, face.normal.z);
        for (const auto &corner : CORNERS) {
            Vector3 point = (face.normal + face.right * corner[0] + face.up * corner[1]) * half;
            glTexCoord2f(corner[2], corner[3]);
            glVertex3f(point.x, point.y, point.z);
        }
    }
    glEnd();
}

// The television: a dark cabinet on a stand, the video on its screen at full brightness (unlit, GL_REPLACE), rocking from
// side to side so the screen always faces the camera.
void DrawTelevision(GLuint videoTexture, float time)
{
    glPushMatrix();
    glTranslatef(-1.75f, 0.0f, 0.0f);
    glRotatef(35.0f * std::sin(0.5f * time), 0.0f, 1.0f, 0.0f);
    glEnable(GL_LIGHTING);
    glColor3f(0.35f, 0.35f, 0.4f);
    glPushMatrix();
    glTranslatef(0.0f, 0.2f, 0.0f);
    DrawBox(Vector3{0.3f, 0.2f, 0.3f});
    glPopMatrix();
    glColor3f(0.16f, 0.15f, 0.18f);
    glTranslatef(0.0f, 1.15f, 0.0f);
    DrawBox(Vector3{0.95f, 0.75f, 0.55f});
    glDisable(GL_LIGHTING);

    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, videoTexture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    constexpr float SCREEN_HALF_WIDTH = 0.8f;
    constexpr float SCREEN_HALF_HEIGHT = 0.6f;
    constexpr float SCREEN_FRONT = 0.551f;
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 1.0f);
    glVertex3f(-SCREEN_HALF_WIDTH, -SCREEN_HALF_HEIGHT, SCREEN_FRONT);
    glTexCoord2f(1.0f, 1.0f);
    glVertex3f(SCREEN_HALF_WIDTH, -SCREEN_HALF_HEIGHT, SCREEN_FRONT);
    glTexCoord2f(1.0f, 0.0f);
    glVertex3f(SCREEN_HALF_WIDTH, SCREEN_HALF_HEIGHT, SCREEN_FRONT);
    glTexCoord2f(0.0f, 0.0f);
    glVertex3f(-SCREEN_HALF_WIDTH, SCREEN_HALF_HEIGHT, SCREEN_FRONT);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glPopMatrix();
}

// The cube floats in front, between the television and the flag, turning about two axes.
void DrawFloatingCube(GLuint videoTexture, float time)
{
    glPushMatrix();
    glTranslatef(-0.05f, 0.75f + 0.12f * std::sin(1.3f * time), 1.3f);
    glRotatef(time * 40.0f, 0.0f, 1.0f, 0.0f);
    glRotatef(time * 23.0f, 1.0f, 0.0f, 0.3f);
    glEnable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, videoTexture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawVideoCube(0.42f);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glPopMatrix();
}

// --- The flag

constexpr int FLAG_COLUMNS = 32;
constexpr int FLAG_ROWS = 20;
constexpr int FLAG_ROW_VERTICES = FLAG_COLUMNS + 1;
constexpr int FLAG_VERTICES = FLAG_ROW_VERTICES * (FLAG_ROWS + 1);
constexpr float FLAG_WIDTH = 2.3f;
constexpr float FLAG_HEIGHT = 1.7f;
constexpr float POLE_X = 0.75f;
constexpr float POLE_HEIGHT = 3.25f;

// The flag's grid: positions and colours worked out each frame, texture coordinates and triangles made once.
struct Flag {
    std::array<Vector3, FLAG_VERTICES> positions;
    std::array<uint32_t, FLAG_VERTICES> colours;  // the light on each vertex, as RGBA bytes
    std::array<float, FLAG_VERTICES * 2> textureCoordinates;
    std::vector<GLushort> indices;
};

void BuildFlag(Flag &flag)
{
    for (int row = 0; row <= FLAG_ROWS; row++) {
        for (int column = 0; column <= FLAG_COLUMNS; column++) {
            const size_t vertex = static_cast<size_t>(row * FLAG_ROW_VERTICES + column);
            // Row 0 is the flag's top, the picture's top row.
            flag.textureCoordinates[vertex * 2] = static_cast<float>(column) / FLAG_COLUMNS;
            flag.textureCoordinates[vertex * 2 + 1] = static_cast<float>(row) / FLAG_ROWS;
        }
    }
    for (int row = 0; row < FLAG_ROWS; row++) {
        for (int column = 0; column < FLAG_COLUMNS; column++) {
            auto corner = [row, column](int down, int across) {
                return static_cast<GLushort>((row + down) * FLAG_ROW_VERTICES + column + across);
            };
            flag.indices.insert(flag.indices.end(), {corner(0, 0), corner(1, 0), corner(1, 1), corner(0, 0), corner(1, 1), corner(0, 1)});
        }
    }
}

// Where each vertex is at time: waves running out from the pole, growing towards the free edge, and the flag hanging a
// little at its free end. Then each vertex's light from its normal (across its neighbours), lit the same from either
// side.
void WaveFlag(Flag &flag, float time)
{
    for (int row = 0; row <= FLAG_ROWS; row++) {
        for (int column = 0; column <= FLAG_COLUMNS; column++) {
            const float along = static_cast<float>(column) / FLAG_COLUMNS;
            const float down = static_cast<float>(row) / FLAG_ROWS;
            const float wave = std::sin(FULL_TURN * (1.3f * along - 0.55f * time) + 1.1f * down) + 0.35f * std::sin(FULL_TURN * (2.7f * along - 0.9f * time));
            const float swing = 0.42f * along * wave;
            const float droop = 0.12f * along * along;
            flag.positions[static_cast<size_t>(row * FLAG_ROW_VERTICES + column)] =
                Vector3{POLE_X + FLAG_WIDTH * along * (1.0f - 0.04f * wave * wave), POLE_HEIGHT - 0.05f - FLAG_HEIGHT * down - droop, swing};
        }
    }
    const Vector3 toLight = math::Normalize(Vector3{-0.3f, 0.8f, 0.6f});
    for (int row = 0; row <= FLAG_ROWS; row++) {
        for (int column = 0; column <= FLAG_COLUMNS; column++) {
            auto positionAt = [&flag](int gridRow, int gridColumn) {
                return flag.positions[static_cast<size_t>(std::clamp(gridRow, 0, FLAG_ROWS) * FLAG_ROW_VERTICES + std::clamp(gridColumn, 0, FLAG_COLUMNS))];
            };
            const Vector3 across = positionAt(row, column + 1) - positionAt(row, column - 1);
            const Vector3 downwards = positionAt(row + 1, column) - positionAt(row - 1, column);
            const Vector3 normal = math::Normalize(math::Cross(downwards, across));
            const float light = 0.3f + 0.75f * std::abs(math::Dot(normal, toLight));
            const auto level = static_cast<uint32_t>(std::min(light, 1.0f) * 255.0f);
            flag.colours[static_cast<size_t>(row * FLAG_ROW_VERTICES + column)] = 0xFF000000u | level << 16 | level << 8 | level;
        }
    }
}

// The flag from client arrays (they change every frame), the video modulated by each vertex's light, both sides drawn.
void DrawFlag(const Flag &flag, GLuint videoTexture)
{
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, videoTexture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_CULL_FACE);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(Vector3), flag.positions.data());
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, flag.colours.data());
    glTexCoordPointer(2, GL_FLOAT, 0, flag.textureCoordinates.data());
    glDrawRangeElements(GL_TRIANGLES, 0, FLAG_VERTICES - 1, static_cast<GLsizei>(flag.indices.size()), GL_UNSIGNED_SHORT, flag.indices.data());
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glEnable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
}

// The flag's pole: a thin lit box from the floor to just above the flag, with a knob on top.
void DrawPole()
{
    glEnable(GL_LIGHTING);
    glColor3f(0.75f, 0.72f, 0.65f);
    glPushMatrix();
    glTranslatef(POLE_X - 0.04f, POLE_HEIGHT / 2.0f, 0.0f);
    DrawBox(Vector3{0.04f, POLE_HEIGHT / 2.0f, 0.04f});
    glTranslatef(0.0f, POLE_HEIGHT / 2.0f + 0.06f, 0.0f);
    glColor3f(0.9f, 0.75f, 0.3f);
    DrawBox(Vector3{0.08f, 0.06f, 0.08f});
    glPopMatrix();
    glDisable(GL_LIGHTING);
}

// The floor: a disc, lighter in the middle, fading into the background at its edge.
void DrawFloor()
{
    constexpr int SEGMENTS = 48;
    constexpr float RADIUS = 7.0f;
    glBegin(GL_TRIANGLE_FAN);
    glColor3f(0.3f, 0.3f, 0.36f);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glColor3f(0.04f, 0.04f, 0.07f);
    for (int segment = SEGMENTS; segment >= 0; segment--) {
        float angle = FULL_TURN * static_cast<float>(segment) / SEGMENTS;
        glVertex3f(RADIUS * std::cos(angle), 0.0f, RADIUS * std::sin(angle));
    }
    glEnd();
}

// The camera looks a little down at the scene, swaying gently from side to side.
void SetUpCamera(float time)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-0.4 * aspect, 0.4 * aspect, -0.4, 0.4, 1.0, 40.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, -1.55f, -7.2f);
    glRotatef(10.0f, 1.0f, 0.0f, 0.0f);
    glRotatef(12.0f * std::sin(0.25f * time), 0.0f, 1.0f, 0.0f);
    // The light is placed with the camera's view, so it stays put in the scene.
    const GLfloat toLight[4] = {-0.4f, 0.8f, 0.6f, 0.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, toLight);
}

void SetUpLighting()
{
    const GLfloat diffuse[4] = {0.95f, 0.92f, 0.85f, 1.0f};
    const GLfloat ambient[4] = {0.3f, 0.3f, 0.35f, 1.0f};
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glEnable(GL_LIGHT0);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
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
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("video_on_mesh: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("Video on Mesh", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("video_on_mesh: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);

    Clip clip;
    GLuint videoTexture = 0;
    video::OpenResult opened = video::Open(CLIP_PATH, &clip.video);
    if (opened == video::OpenResult::SUCCESS) {
        video::Information information = video::GetInformation(*clip.video);
        clip.framePeriod = 1.0 / information.framesPerSecond;
        videoTexture = CreateVideoTexture(static_cast<int>(information.width), static_cast<int>(information.height));
        std::printf("video_on_mesh: %s, %u x %u, %.2f frames a second\n", CLIP_PATH, information.width, information.height, information.framesPerSecond);
        video::SoundResult sound = video::StartSound(*clip.video, 1.0f);
        clip.withSound = sound == video::SoundResult::STARTED;
        if (!clip.withSound)
            std::printf("video_on_mesh: no sound: %s\n", video::DescribeSoundResult(sound));
        clip.startTicks = SDL_GetTicks();
        clip.haveNext = video::NextFrame(*clip.video, &clip.next);
    } else {
        std::printf("video_on_mesh: %s: %s\n", CLIP_PATH, video::DescribeOpenResult(opened));
        videoTexture = CreateVideoTexture(STAND_IN_WIDTH, STAND_IN_HEIGHT);
        FillStandIn(videoTexture);
    }

    Flag flag;
    BuildFlag(flag);
    SetUpLighting();
    glEnable(GL_CULL_FACE);
    glClearColor(0.04f, 0.04f, 0.07f, 1.0f);

    bool running = true;
    Uint64 start = SDL_GetTicks();
    Uint64 secondStart = start;
    int framesThisSecond = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        float time = static_cast<float>(SDL_GetTicks() - start) / 1000.0f;
        if (clip.video != nullptr)
            AdvanceClip(clip, videoTexture);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        SetUpCamera(time);
        WaveFlag(flag, time);
        DrawFloatingCube(videoTexture, time);
        DrawTelevision(videoTexture, time);
        DrawFlag(flag, videoTexture);
        DrawPole();
        DrawFloor();
        SDL_GL_SwapWindow(window);

        framesThisSecond++;
        Uint64 now = SDL_GetTicks();
        if (now - secondStart >= 1000) {
            std::printf("video_on_mesh: %d frames a second, %u clip pictures, GL error 0x%04X\n", framesThisSecond, clip.shownThisSecond, glGetError());
            secondStart = now;
            framesThisSecond = 0;
            clip.shownThisSecond = 0;
        }
    }
    video::Close(clip.video);
    glDeleteTextures(1, &videoTexture);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
