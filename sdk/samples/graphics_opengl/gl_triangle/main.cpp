// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Triangle: OpenGL 1.5's two ways of sending vertices, side by side. The left half draws a spinning colour triangle in
// immediate mode (glBegin, glColor3f, glVertex3f, glEnd); the right half draws the same triangle from client arrays
// (glVertexPointer, glColorPointer, glDrawArrays). Each half has its own viewport, a perspective projection
// (glFrustum) and a model-view matrix built with glTranslatef and glRotatef; a grey square behind the triangle is
// hidden where the triangle passes in front of it (the depth test). SDL makes the window and the context; the frame
// rate goes to the debug output once a second. BACK on a pad (or Escape) ends the title.

#include <GL/gl.h>
#include <SDL3/SDL.h>
#include <cstdio>

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

// The triangle: a position (x, y, z) and a colour (red, green, blue) for each corner.
constexpr GLfloat POSITIONS[] = {
    -1.0f, -0.8f, 0.0f,
    1.0f,  -0.8f, 0.0f,
    0.0f,  1.0f,  0.0f,
};

constexpr GLfloat COLORS[] = {
    1.0f, 0.0f, 0.0f,
    0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 1.0f,
};

// The viewport of one half of the screen, with a perspective projection for its shape, and the scene 4 units in front
// of the eye.
void SetUpHalf(int left)
{
    glViewport(left, 0, WIDTH / 2, HEIGHT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH / 2) / HEIGHT;
    glFrustum(-0.5 * aspect, 0.5 * aspect, -0.5, 0.5, 1.0, 10.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, 0.0f, -4.0f);
}

// A grey square behind the triangle, which the triangle covers as it turns.
void DrawBackdrop()
{
    glColor3f(0.4f, 0.4f, 0.4f);
    glBegin(GL_QUADS);
    glVertex3f(-0.6f, -0.6f, -0.3f);
    glVertex3f(0.6f, -0.6f, -0.3f);
    glVertex3f(0.6f, 0.6f, -0.3f);
    glVertex3f(-0.6f, 0.6f, -0.3f);
    glEnd();
}

// Immediate mode: each corner's colour, then its position.
void DrawImmediate(float angle)
{
    glPushMatrix();
    glRotatef(angle, 0.0f, 1.0f, 0.0f);
    glBegin(GL_TRIANGLES);
    for (int corner = 0; corner < 3; corner++) {
        glColor3f(COLORS[corner * 3], COLORS[corner * 3 + 1], COLORS[corner * 3 + 2]);
        glVertex3f(POSITIONS[corner * 3], POSITIONS[corner * 3 + 1], POSITIONS[corner * 3 + 2]);
    }
    glEnd();
    glPopMatrix();
}

// Client arrays: the positions and colours stay in the title's memory; glDrawArrays reads them.
void DrawArrays(float angle)
{
    glPushMatrix();
    glRotatef(angle, 0.0f, 1.0f, 0.0f);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, POSITIONS);
    glColorPointer(3, GL_FLOAT, 0, COLORS);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();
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
        std::printf("gl_triangle: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Triangle", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_triangle: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.05f, 0.05f, 0.15f, 1.0f);

    bool running = true;
    Uint64 secondStart = SDL_GetTicks();
    int framesThisSecond = 0;
    for (int frame = 0; running; frame++) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        float angle = static_cast<float>(frame) * 1.5f;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        SetUpHalf(0);
        DrawBackdrop();
        DrawImmediate(angle);
        SetUpHalf(WIDTH / 2);
        DrawBackdrop();
        DrawArrays(angle);
        SDL_GL_SwapWindow(window);

        framesThisSecond++;
        Uint64 now = SDL_GetTicks();
        if (now - secondStart >= 1000) {
            std::printf("gl_triangle: %d frames a second, GL error 0x%04X\n", framesThisSecond, glGetError());
            secondStart = now;
            framesThisSecond = 0;
        }
    }
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
