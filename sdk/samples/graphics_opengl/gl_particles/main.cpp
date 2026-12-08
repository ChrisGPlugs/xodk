// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Particles: point sprites (ARB_point_sprite) for particles. A fountain throws sparks that fall, bounce on the floor
// and cool from white to red, over a column of smoke that rises, drifts and fades. Every particle is one vertex: a
// GL_POINTS draw from client arrays of positions and colours, each point drawn as a square the size glPointSize gives,
// shrinking with distance (glPointParameterfv's GL_POINT_DISTANCE_ATTENUATION, between GL_POINT_SIZE_MIN and _MAX).
// GL_COORD_REPLACE on texture unit 0 runs the texture's coordinates across each square, so a soft round dot made at
// start-up shapes it; the NV2A replaces the coordinates of units 0 and 3 only. Sparks add their light (GL_ONE), smoke
// blends over what is behind it; neither writes depth, so they need no sorting against each other. The particle counts
// and the frame rate show at the top left (gl::PrintString), and the frame statistics (gl::BeginFrame, gl::EndFrame) go
// to the debug output every two seconds. BACK on a pad (or Escape) ends the title.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <random>
#include <vector>
#include <xodk.hpp>

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float>;

namespace gl = xodk::graphics::gl;
using xodk::math::Vector3;

// The randomness every particle's start draws from.
std::minstd_rand randomness(2026);

float RandomBetween(float low, float high)
{
    return std::uniform_real_distribution<float>(low, high)(randomness);
}

// --- The sprite

constexpr int DOT_SIZE = 32;

// A white dot whose alpha falls smoothly from 1 at its centre to 0 at its edge: the shape of every particle.
GLuint MakeDotTexture()
{
    std::vector<GLubyte> pixels(DOT_SIZE * DOT_SIZE * 4);
    for (int y = 0; y < DOT_SIZE; y++) {
        for (int x = 0; x < DOT_SIZE; x++) {
            float dx = (static_cast<float>(x) + 0.5f) / (DOT_SIZE / 2) - 1.0f;
            float dy = (static_cast<float>(y) + 0.5f) / (DOT_SIZE / 2) - 1.0f;
            float edge = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
            GLubyte *pixel = &pixels[static_cast<size_t>((y * DOT_SIZE + x) * 4)];
            pixel[0] = 255;
            pixel[1] = 255;
            pixel[2] = 255;
            pixel[3] = static_cast<GLubyte>(255.0f * edge * edge);
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, DOT_SIZE, DOT_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    return texture;
}

// Unit 0 textures every point with the dot, tinted by the point's colour, its coordinates running across the point
// (GL_COORD_REPLACE). Points shrink with distance: at DISTANCE_AT_FULL_SIZE a point is its glPointSize.
void SetUpSprites(GLuint dot)
{
    constexpr float DISTANCE_AT_FULL_SIZE = 6.0f;
    // Size divided by sqrt(a + b d + c d^2): with c alone, size * DISTANCE_AT_FULL_SIZE / d.
    const GLfloat attenuation[3] = {0.0f, 0.0f, 1.0f / (DISTANCE_AT_FULL_SIZE * DISTANCE_AT_FULL_SIZE)};
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, dot);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glTexEnvi(GL_POINT_SPRITE, GL_COORD_REPLACE, GL_TRUE);
    glEnable(GL_POINT_SPRITE);
    glPointParameterfv(GL_POINT_DISTANCE_ATTENUATION, attenuation);
    glPointParameterf(GL_POINT_SIZE_MIN, 1.0f);
    glPointParameterf(GL_POINT_SIZE_MAX, 63.0f);
}

// --- The particles

constexpr Vector3 GRAVITY = {0.0f, -9.0f, 0.0f};
constexpr float FLOOR_HEIGHT = 0.0f;
constexpr Vector3 FOUNTAIN = {0.0f, 0.3f, 0.0f};

// A particle: where it is, where it goes, and how far through its life it is (0 at birth, 1 at its end).
struct Particle {
    Vector3 position;
    Vector3 velocity;
    float age;
    float lifeSeconds;
};

// One kind of particle: its live particles, how many are born a second, and the arrays its draw sends.
struct Swarm {
    std::vector<Particle> particles;
    float birthsPerSecond;
    float birthsOwed;
    std::vector<GLfloat> positions;  // three floats a particle
    std::vector<GLfloat> colours;    // four floats a particle
};

Swarm sparks{{}, 900.0f, 0.0f, {}, {}};
Swarm smoke{{}, 40.0f, 0.0f, {}, {}};

Particle MakeSpark()
{
    float angle = RandomBetween(0.0f, FULL_TURN);
    float spread = RandomBetween(0.0f, 1.3f);
    Vector3 velocity{spread * std::cos(angle), RandomBetween(6.5f, 9.0f), spread * std::sin(angle)};
    return Particle{FOUNTAIN, velocity, 0.0f, RandomBetween(1.4f, 2.4f)};
}

Particle MakeSmoke()
{
    Vector3 start = FOUNTAIN + Vector3{RandomBetween(-0.3f, 0.3f), 0.0f, RandomBetween(-0.3f, 0.3f)};
    Vector3 velocity{RandomBetween(-0.15f, 0.15f), RandomBetween(0.7f, 1.1f), RandomBetween(-0.15f, 0.15f)};
    return Particle{start, velocity, 0.0f, RandomBetween(4.0f, 6.0f)};
}

// Ages every particle by seconds, drops the dead and adds the births owed.
void AgeSwarm(Swarm &swarm, float seconds, Particle (*make)())
{
    for (Particle &particle : swarm.particles)
        particle.age += seconds / particle.lifeSeconds;
    std::erase_if(swarm.particles, [](const Particle &particle) {
        return particle.age >= 1.0f;
    });
    swarm.birthsOwed += swarm.birthsPerSecond * seconds;
    while (swarm.birthsOwed >= 1.0f) {
        swarm.particles.push_back(make());
        swarm.birthsOwed -= 1.0f;
    }
}

// Sparks fall and bounce on the floor, losing most of their speed each time.
void MoveSparks(float seconds)
{
    for (Particle &spark : sparks.particles) {
        spark.velocity += GRAVITY * seconds;
        spark.position += spark.velocity * seconds;
        if (spark.position.y < FLOOR_HEIGHT && spark.velocity.y < 0.0f) {
            spark.position.y = FLOOR_HEIGHT;
            spark.velocity = Vector3{0.6f * spark.velocity.x, -0.35f * spark.velocity.y, 0.6f * spark.velocity.z};
        }
    }
}

// Smoke rises, slows and drifts with a wind that turns slowly.
void MoveSmoke(float seconds, float time)
{
    Vector3 wind{0.35f * std::cos(time * 0.2f), 0.0f, 0.35f * std::sin(time * 0.2f)};
    for (Particle &puff : smoke.particles) {
        puff.velocity = puff.velocity * (1.0f - 0.3f * seconds) + wind * seconds;
        puff.position += puff.velocity * seconds;
    }
}

// The arrays of a swarm, its colour at each age from colourAt (red, green, blue, alpha).
void FillArrays(Swarm &swarm, void (*colourAt)(float age, GLfloat *rgba))
{
    swarm.positions.resize(swarm.particles.size() * 3);
    swarm.colours.resize(swarm.particles.size() * 4);
    for (size_t index = 0; index < swarm.particles.size(); index++) {
        const Particle &particle = swarm.particles[index];
        std::memcpy(&swarm.positions[index * 3], &particle.position, 3 * sizeof(GLfloat));
        colourAt(particle.age, &swarm.colours[index * 4]);
    }
}

// White-hot at birth, through yellow and orange to a dim red, fading out at the end.
void SparkColour(float age, GLfloat *rgba)
{
    rgba[0] = 1.0f;
    rgba[1] = std::clamp(1.0f - 1.2f * age, 0.15f, 1.0f);
    rgba[2] = std::clamp(1.0f - 3.0f * age, 0.05f, 1.0f);
    rgba[3] = std::clamp(4.0f * (1.0f - age), 0.0f, 1.0f);
}

// Grey, fading in quickly and out slowly.
void SmokeColour(float age, GLfloat *rgba)
{
    float grey = 0.55f - 0.2f * age;
    rgba[0] = grey;
    rgba[1] = grey;
    rgba[2] = grey + 0.03f;
    rgba[3] = 0.35f * std::min(1.0f, 6.0f * age) * (1.0f - age);
}

// One GL_POINTS draw of a swarm at size pixels (at full-size distance).
void DrawSwarm(const Swarm &swarm, float size)
{
    if (swarm.particles.empty())
        return;
    glPointSize(size);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, swarm.positions.data());
    glColorPointer(4, GL_FLOAT, 0, swarm.colours.data());
    glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(swarm.particles.size()));
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

// Smoke over what is behind it, then sparks adding their light; both test depth against the floor but write none.
void DrawParticles()
{
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glEnable(GL_POINT_SPRITE);
    glEnable(GL_TEXTURE_2D);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    DrawSwarm(smoke, 60.0f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    DrawSwarm(sparks, 5.0f);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_POINT_SPRITE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
}

// --- The counts on screen

// The particle counts and the frame rate of the last report, at the top left over the scene.
void DrawCounts(gl::TextFont *font, const gl::FrameReport &report)
{
    const gl::TextStyle style{.scale = 2.0f, .color = 0xFFFFE6B0, .shadowColor = 0xC0000000};
    gl::PrintString(font, 24.0f, 20.0f, style, "%zu sparks\n%zu smoke puffs\n%.1f fps", sparks.particles.size(), smoke.particles.size(),
                    static_cast<double>(report.framesPerSecond));
}

// --- The scene

constexpr int FLOOR_LINES = 21;
constexpr float FLOOR_SIZE = 12.0f;

// A dark floor with a grid on it, lit orange under the fountain.
void DrawFloor()
{
    constexpr float HALF = FLOOR_SIZE / 2;
    glBegin(GL_QUADS);
    glColor3f(0.05f, 0.05f, 0.07f);
    glVertex3f(-HALF, FLOOR_HEIGHT, -HALF);
    glVertex3f(-HALF, FLOOR_HEIGHT, HALF);
    glVertex3f(HALF, FLOOR_HEIGHT, HALF);
    glVertex3f(HALF, FLOOR_HEIGHT, -HALF);
    glEnd();
    // The lines sit a little above the floor, so the depth test keeps them.
    glBegin(GL_LINES);
    for (int line = 0; line < FLOOR_LINES; line++) {
        float offset = -HALF + FLOOR_SIZE * static_cast<float>(line) / (FLOOR_LINES - 1);
        float glow = 0.25f * std::max(0.0f, 1.0f - std::abs(offset) / 4.0f);
        glColor3f(0.12f + glow, 0.12f + 0.4f * glow, 0.16f);
        glVertex3f(offset, FLOOR_HEIGHT + 0.01f, -HALF);
        glVertex3f(offset, FLOOR_HEIGHT + 0.01f, HALF);
        glVertex3f(-HALF, FLOOR_HEIGHT + 0.01f, offset);
        glVertex3f(HALF, FLOOR_HEIGHT + 0.01f, offset);
    }
    glEnd();
}

// The camera circles the fountain slowly, a little above it.
void SetUpCamera(float time)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-0.4 * aspect, 0.4 * aspect, -0.4, 0.4, 1.0, 40.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, -2.2f, -8.0f);
    glRotatef(14.0f, 1.0f, 0.0f, 0.0f);
    glRotatef(time * 8.0f, 0.0f, 1.0f, 0.0f);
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
        std::printf("gl_particles: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Particles", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_particles: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    if (extensions == nullptr || std::strstr(extensions, "GL_ARB_point_sprite") == nullptr)
        std::printf("gl_particles: no GL_ARB_point_sprite: the particles are plain squares\n");
    GLuint dot = MakeDotTexture();
    SetUpSprites(dot);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.02f, 0.02f, 0.04f, 1.0f);
    gl::TextFont *font = gl::CreateTextFont();
    gl::FrameStatistics *statistics = gl::CreateFrameStatistics({.reportSeconds = 2.0f, .name = "gl_particles"});

    bool running = true;
    Uint64 start = SDL_GetTicks();
    Uint64 last = start;
    while (running) {
        gl::BeginFrame(statistics);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        Uint64 now = SDL_GetTicks();
        // A long pause (a breakpoint) moves the particles one twentieth of a second at most.
        float seconds = std::min(0.05f, static_cast<float>(now - last) / 1000.0f);
        float time = static_cast<float>(now - start) / 1000.0f;
        last = now;
        AgeSwarm(sparks, seconds, MakeSpark);
        AgeSwarm(smoke, seconds, MakeSmoke);
        MoveSparks(seconds);
        MoveSmoke(seconds, time);
        FillArrays(sparks, SparkColour);
        FillArrays(smoke, SmokeColour);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        SetUpCamera(time);
        DrawFloor();
        DrawParticles();
        DrawCounts(font, gl::GetLastFrameReport(statistics));
        if (gl::EndFrame(statistics)) {
            GLenum error = glGetError();
            if (error != GL_NO_ERROR)
                std::printf("gl_particles: GL error 0x%04X\n", error);
        }
        SDL_GL_SwapWindow(window);
    }
    gl::DestroyFrameStatistics(statistics);
    gl::DestroyTextFont(font);
    glDeleteTextures(1, &dot);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
