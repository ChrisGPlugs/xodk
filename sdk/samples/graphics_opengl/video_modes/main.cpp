// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Video modes: the modes the console offers and what each costs. SDL lists every mode the AV pack and the dashboard's
// video settings allow (480i or 480p, 720p, 1080i; 50 Hz too on a PAL console); the display's XODK properties say
// whether the TV is widescreen and which AV pack is plugged in, and xodk::console::settings the video standard. Choose
// a mode from the list and switch to it, and switch between 32-bit colour (A8R8G8B8 with Z24S8 depth) and 16-bit
// (R5G6B5 with Z16): each switch makes the window and the OpenGL context again. On screen: the framebuffers' memory
// (xodk::graphics::gpu::GetFramebufferBytes), the frame time, and the time the GPU takes to draw the frame, which
// includes twelve blended full-screen layers, the kind of work 16-bit colour speeds up (sdk/docs/opengl.md).
//
// The test scene: circles that stay round in every mode (the projection follows the TV's shape, 4:3 or 16:9, not the
// mode's pixels), and grey and blue gradients that show 16-bit colour's banding, which the console's dithering hides
// (xemu does not dither, so it shows the bands).
//
// D-pad up and down choose a mode, A switches to it, X switches the colour depth, BACK ends the title.

#include <GL/gl.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <cmath>
#include <numbers>
#include <xodk.hpp>
#include <string>
#include <vector>

namespace {

constexpr int HUD_WIDTH = 1024;
constexpr int HUD_HEIGHT = 512;
constexpr float HUD_SCALE = 0.6f;  // HUD pixels to scene units (the scene is 480 units high)
constexpr int BLENDED_LAYERS = 12;

// The font, built into the XBE (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};

// --- The console's modes

// The 32-bit modes SDL lists, one per size and refresh (each also exists at 16 bits a pixel).
std::vector<SDL_DisplayMode> ListModes()
{
    std::vector<SDL_DisplayMode> modes;
    int count = 0;
    SDL_DisplayMode **listed = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &count);
    for (int index = 0; index < count; index++) {
        if (SDL_BYTESPERPIXEL(listed[index]->format) == 4)
            modes.push_back(*listed[index]);
    }
    SDL_free(listed);
    return modes;
}

std::string DescribeMode(const SDL_DisplayMode &mode)
{
    const char *name = mode.h == 720 ? " (720p)" : mode.h == 1080 ? " (1080i)" : "";
    return std::to_string(mode.w) + " x " + std::to_string(mode.h) + " @ " + std::to_string(static_cast<int>(std::lround(mode.refresh_rate))) + " Hz" +
           name;
}

const char *DescribeVideoStandard(xodk::console::settings::TvStandard standard)
{
    switch (standard) {
    case xodk::console::settings::TvStandard::NTSC_M:
        return "NTSC-M";
    case xodk::console::settings::TvStandard::NTSC_J:
        return "NTSC-J";
    case xodk::console::settings::TvStandard::PAL_I:
        return "PAL-I";
    case xodk::console::settings::TvStandard::PAL_M:
        return "PAL-M";
    default:
        return "unknown";
    }
}

bool DisplayFlag(const char *property)
{
    return SDL_GetBooleanProperty(SDL_GetDisplayProperties(SDL_GetPrimaryDisplay()), property, false);
}

// --- The window and its context

struct Graphics {
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
    GLuint hudTexture = 0;
    bool sixteenBit = false;
    int width = 0;
    int height = 0;
};

void Close(Graphics &graphics)
{
    if (graphics.context != nullptr) {
        glDeleteTextures(1, &graphics.hudTexture);
        SDL_GL_DestroyContext(graphics.context);
    }
    if (graphics.window != nullptr)
        SDL_DestroyWindow(graphics.window);
    graphics.window = nullptr;
    graphics.context = nullptr;
}

// Makes the window at mode and its context in the colour depth asked for; false with SDL_GetError set on failure.
bool Open(Graphics &graphics, const SDL_DisplayMode &mode, bool sixteenBit)
{
    Close(graphics);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, sixteenBit ? 5 : 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, sixteenBit ? 6 : 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, sixteenBit ? 5 : 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, sixteenBit ? 0 : 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, sixteenBit ? 16 : 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    // The window's size picks the mode; the refresh (50 or 60 Hz on a PAL console) is set as its full-screen mode.
    graphics.window = SDL_CreateWindow("Video Modes", mode.w, mode.h, SDL_WINDOW_OPENGL);
    if (graphics.window == nullptr || !SDL_SetWindowFullscreenMode(graphics.window, &mode))
        return false;
    graphics.context = SDL_GL_CreateContext(graphics.window);
    if (graphics.context == nullptr)
        return false;
    SDL_GL_SetSwapInterval(1);
    SDL_GetWindowSizeInPixels(graphics.window, &graphics.width, &graphics.height);
    graphics.sixteenBit = sixteenBit;
    glGenTextures(1, &graphics.hudTexture);
    glBindTexture(GL_TEXTURE_2D, graphics.hudTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, HUD_WIDTH, HUD_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return true;
}

// --- The text

// Draws the lines into a surface with SDL_ttf and uploads it into the HUD texture.
void UpdateHud(TTF_Font *font, const Graphics &graphics, const std::vector<std::string> &lines)
{
    SDL_Surface *hud = SDL_CreateSurface(HUD_WIDTH, HUD_HEIGHT, SDL_PIXELFORMAT_RGBA32);
    if (hud == nullptr)
        return;
    SDL_FillSurfaceRect(hud, nullptr, SDL_MapSurfaceRGBA(hud, 0, 0, 0, 150));
    int y = 8;
    for (const std::string &line : lines) {
        SDL_Surface *text = line.empty() ? nullptr : TTF_RenderText_Blended(font, line.c_str(), 0, SDL_Color{255, 255, 255, 255});
        if (text != nullptr) {
            SDL_Rect where{12, y, text->w, text->h};
            SDL_BlitSurface(text, nullptr, hud, &where);
            SDL_DestroySurface(text);
        }
        y += TTF_GetFontLineSkip(font);
    }
    glBindTexture(GL_TEXTURE_2D, graphics.hudTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HUD_WIDTH, HUD_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, hud->pixels);
    SDL_DestroySurface(hud);
}

// --- The test scene

void FillCircle(float centreX, float centreY, float radius)
{
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(centreX, centreY);
    for (int segment = 0; segment <= 48; segment++) {
        float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(segment) / 48.0f;
        glVertex2f(centreX + radius * std::cos(angle), centreY + radius * std::sin(angle));
    }
    glEnd();
}

// A horizontal gradient band between two colours.
void Gradient(float top, float bottom, float width, const GLfloat from[3], const GLfloat to[3])
{
    glBegin(GL_QUADS);
    glColor3fv(from);
    glVertex2f(0.0f, top);
    glVertex2f(0.0f, bottom);
    glColor3fv(to);
    glVertex2f(width, bottom);
    glVertex2f(width, top);
    glEnd();
}

// The scene in units 480 high and as wide as the TV's shape makes them, so a unit is as wide as it is high on screen.
void DrawScene(float sceneWidth, float time)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, sceneWidth, 480.0, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClear(GL_COLOR_BUFFER_BIT);

    static const GLfloat BLACK[3] = {0.0f, 0.0f, 0.0f};
    static const GLfloat WHITE[3] = {1.0f, 1.0f, 1.0f};
    static const GLfloat NIGHT[3] = {0.0f, 0.02f, 0.08f};
    static const GLfloat DUSK[3] = {0.1f, 0.2f, 0.45f};
    Gradient(410.0f, 445.0f, sceneWidth, BLACK, WHITE);
    Gradient(445.0f, 480.0f, sceneWidth, NIGHT, DUSK);

    // Circles of one radius across the width: round on the TV in every mode.
    for (int index = 0; index < 4; index++) {
        float x = sceneWidth * (0.2f + 0.2f * static_cast<float>(index));
        glColor3f(0.9f - 0.2f * static_cast<float>(index), 0.4f, 0.2f + 0.2f * static_cast<float>(index));
        FillCircle(x, 352.0f + 8.0f * std::sin(time + static_cast<float>(index)), 44.0f);
    }

    // The blending load: full-screen layers, each adding a little light.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    for (int layer = 0; layer < BLENDED_LAYERS; layer++) {
        glColor4f(0.06f, 0.03f, 0.08f, 0.5f);
        glRectf(0.0f, 0.0f, sceneWidth, 300.0f);
    }
    glDisable(GL_BLEND);
}

void DrawHud(const Graphics &graphics)
{
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, graphics.hudTexture);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    constexpr float RIGHT = HUD_WIDTH * HUD_SCALE;
    constexpr float BOTTOM = HUD_HEIGHT * HUD_SCALE;
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(0.0f, 0.0f);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(0.0f, BOTTOM);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(RIGHT, BOTTOM);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(RIGHT, 0.0f);
    glEnd();
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

// --- The title

struct Timing {
    double frameMilliseconds = 0.0;
    double drawMilliseconds = 0.0;
};

std::vector<std::string> HudLines(const Graphics &graphics, const std::vector<SDL_DisplayMode> &modes, int chosen, const Timing &timing,
                                  const std::string &error)
{
    const char *avPack = SDL_GetStringProperty(SDL_GetDisplayProperties(SDL_GetPrimaryDisplay()), "XODK.display.av_pack", "unknown");
    char line[160];
    std::vector<std::string> lines;
    SDL_snprintf(line, sizeof(line), "Video standard %s, AV pack %s, widescreen %s, letterbox %s",
                 DescribeVideoStandard(xodk::console::settings::GetTvStandard()), avPack, DisplayFlag("XODK.display.widescreen") ? "on" : "off",
                 DisplayFlag("XODK.display.letterbox") ? "on" : "off");
    lines.push_back(line);
    SDL_snprintf(line, sizeof(line), "Now %d x %d, %s, %s colour", graphics.width, graphics.height,
                 DisplayFlag("XODK.display.interlaced") ? "interlaced" : "progressive", graphics.sixteenBit ? "16-bit" : "32-bit");
    lines.push_back(line);
    SDL_snprintf(line, sizeof(line), "Framebuffers %.2f MiB   frame %.1f ms   GPU draw %.1f ms",
                 static_cast<double>(xodk::graphics::gpu::GetFramebufferBytes()) / (1024.0 * 1024.0), timing.frameMilliseconds, timing.drawMilliseconds);
    lines.push_back(line);
    lines.push_back(error);
    lines.push_back("Modes:");
    for (int index = 0; index < static_cast<int>(modes.size()); index++)
        lines.push_back((index == chosen ? "  > " : "     ") + DescribeMode(modes[static_cast<size_t>(index)]));
    lines.push_back("");
    lines.push_back("D-pad: choose   A: switch   X: 16/32-bit colour   BACK: end");
    return lines;
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("video_modes: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Video Modes", message.c_str(), nullptr) &&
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
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) || !TTF_Init())
        return Fail("SDL_Init");
    TTF_Font *font = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 24.0f);
    std::vector<SDL_DisplayMode> modes = ListModes();
    if (font == nullptr || modes.empty())
        return Fail(font == nullptr ? "Font" : "No video modes");
    int chosen = 0;
    Graphics graphics;
    if (!Open(graphics, modes[0], false))
        return Fail("Window or context");

    std::string error;
    Timing timing;
    Uint64 lastFrame = SDL_GetTicksNS();
    Uint64 nextHudUpdate = 0;
    double frameSum = 0.0;
    double drawSum = 0.0;
    int framesSummed = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        bool reopen = false;
        bool sixteenBit = graphics.sixteenBit;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                continue;
            nextHudUpdate = 0;
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP)
                chosen = (chosen + static_cast<int>(modes.size()) - 1) % static_cast<int>(modes.size());
            else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN)
                chosen = (chosen + 1) % static_cast<int>(modes.size());
            reopen = reopen || event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH || event.gbutton.button == SDL_GAMEPAD_BUTTON_WEST;
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_WEST)
                sixteenBit = !sixteenBit;
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
                running = false;
        }
        if (reopen) {
            // A mode the console cannot make (no memory for its buffers) falls back to the first one.
            error.clear();
            if (!Open(graphics, modes[static_cast<size_t>(chosen)], sixteenBit)) {
                error = "Could not switch: " + std::string(SDL_GetError());
                if (!Open(graphics, modes[0], false))
                    return Fail("Window or context");
            }
            nextHudUpdate = 0;
        }

        // The TV's shape: 16:9 for HD modes and widescreen TVs, else 4:3.
        bool wide = graphics.height >= 720 || DisplayFlag("XODK.display.widescreen");
        float sceneWidth = 480.0f * (wide ? 16.0f / 9.0f : 4.0f / 3.0f);
        Uint64 drawStart = SDL_GetTicksNS();
        glViewport(0, 0, graphics.width, graphics.height);
        DrawScene(sceneWidth, static_cast<float>(drawStart) / SDL_NS_PER_SECOND);
        DrawHud(graphics);
        glFinish();
        Uint64 drawEnd = SDL_GetTicksNS();
        SDL_GL_SwapWindow(graphics.window);

        Uint64 now = SDL_GetTicksNS();
        frameSum += static_cast<double>(now - lastFrame) / SDL_NS_PER_MS;
        drawSum += static_cast<double>(drawEnd - drawStart) / SDL_NS_PER_MS;
        framesSummed++;
        lastFrame = now;
        if (now >= nextHudUpdate) {
            timing = Timing{frameSum / framesSummed, drawSum / framesSummed};
            frameSum = 0.0;
            drawSum = 0.0;
            framesSummed = 0;
            UpdateHud(font, graphics, HudLines(graphics, modes, chosen, timing, error));
            nextHudUpdate = now + SDL_NS_PER_SECOND / 2;
        }
    }
    Close(graphics);
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
