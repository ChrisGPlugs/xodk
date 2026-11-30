// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL multisample pattern: how sharp the multisampled buffers' resolve is, for screenshots. A 1-pixel checkerboard (a
// nearest-filtered texture mapped one texel to one pixel), 1-pixel lines and a fan of slanted lines are drawn at
// 640 x 480 three ways, twelve seconds each, each announced on the debug output: without multisampling, with 4 samples
// and GL_MULTISAMPLE_FILTER_HINT_NV GL_FASTEST (each pixel the average of its own samples: the checkerboard must stay
// crisp), and with GL_NICEST (the 3x3 gaussian, softer by design).

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <array>
#include <cstdio>
#include <xodk.hpp>

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr int CHECKER_SIZE = 64;
constexpr Uint64 PHASE_MILLISECONDS = 12000;

struct Phase {
    const char *name;
    int samples;
    GLenum filter;
};

constexpr Phase PHASES[3] = {{"no multisampling", 0, GL_FASTEST}, {"4 samples, GL_FASTEST", 4, GL_FASTEST}, {"4 samples, GL_NICEST", 4, GL_NICEST}};

GLuint MakeChecker()
{
    std::array<GLubyte, CHECKER_SIZE * CHECKER_SIZE * 4> texels{};
    for (int y = 0; y < CHECKER_SIZE; y++) {
        for (int x = 0; x < CHECKER_SIZE; x++) {
            GLubyte value = (x + y) % 2 == 0 ? 255 : 0;
            GLubyte *texel = &texels[static_cast<size_t>((y * CHECKER_SIZE + x) * 4)];
            texel[0] = value;
            texel[1] = value;
            texel[2] = value;
            texel[3] = 255;
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, CHECKER_SIZE, CHECKER_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
    return texture;
}

// The pattern in window pixels: the checkerboard at (64, 64) to (320, 320), lines and a grid beside it.
void DrawPattern(GLuint checker)
{
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, 0.0, HEIGHT, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, checker);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    constexpr float REPEATS = 256.0f / CHECKER_SIZE;
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(64.0f, 64.0f);
    glTexCoord2f(REPEATS, 0.0f);
    glVertex2f(320.0f, 64.0f);
    glTexCoord2f(REPEATS, REPEATS);
    glVertex2f(320.0f, 320.0f);
    glTexCoord2f(0.0f, REPEATS);
    glVertex2f(64.0f, 320.0f);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glColor3f(1.0f, 1.0f, 1.0f);
    glBegin(GL_LINES);
    for (int line = 0; line < 32; line++) {
        float x = 360.0f + 4.0f * static_cast<float>(line) + 0.5f;
        glVertex2f(x, 64.0f);
        glVertex2f(x, 320.0f);
    }
    // A slanted fan: edges at every angle, for the antialiasing.
    for (int line = 0; line < 16; line++) {
        glVertex2f(360.0f, 340.0f);
        glVertex2f(600.0f, 340.0f + 8.0f * static_cast<float>(line));
    }
    glEnd();
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("gl_multisample_pattern: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    for (const Phase &phase : PHASES) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, phase.samples > 0 ? 1 : 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, phase.samples);
        SDL_Window *window = SDL_CreateWindow("GL multisample pattern", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
        SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
        if (context == nullptr) {
            std::printf("gl_multisample_pattern: %s\n", SDL_GetError());
            return 1;
        }
        SDL_GL_SetSwapInterval(1);
        glHint(GL_MULTISAMPLE_FILTER_HINT_NV, phase.filter);
        GLuint checker = MakeChecker();
        std::printf("gl_multisample_pattern: %s\n", phase.name);
        Uint64 start = SDL_GetTicks();
        while (SDL_GetTicks() - start < PHASE_MILLISECONDS) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                // Nothing to answer: the phases run on time.
            }
            DrawPattern(checker);
            SDL_GL_SwapWindow(window);
        }
        glDeleteTextures(1, &checker);
        SDL_GL_DestroyContext(context);
        SDL_DestroyWindow(window);
    }
    std::printf("gl_multisample_pattern: done\n");
    SDL_Quit();
    return 0;
}
