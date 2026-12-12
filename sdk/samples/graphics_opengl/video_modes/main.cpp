// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Video modes: the modes the console offers and what each costs. SDL lists every mode the AV pack and the dashboard's
// video settings allow (480i or 480p, 720p, 1080i; 50 Hz too on a PAL console); the display's XODK properties say
// whether the TV is widescreen and which AV pack is plugged in, and xodk::console::settings the video standard. Choose
// a mode from the list and switch to it, and switch between 32-bit colour (A8R8G8B8 with Z24S8 depth) and 16-bit
// (R5G6B5 with Z16): each switch makes the window and the OpenGL context again. On screen: the framebuffers' memory
// (xodk::graphics::gpu::GetFramebufferBytes), the frame time, and the time the GPU takes to draw the frame, which
// includes twelve blended full-screen layers, the kind of work 16-bit colour speeds up (sdk/docs/opengl.md). The text,
// the list of modes and the buttons are XODK UI's widgets drawn over the OpenGL frame (ui::OpenOverlay), closed before
// each switch and opened again over the new mode.
//
// The test scene: circles that stay round in every mode (the projection follows the TV's shape, 4:3 or 16:9, not the
// mode's pixels), and grey and blue gradients that show 16-bit colour's banding, which the console's dithering hides
// (xemu does not dither, so it shows the bands).
//
// D-pad up and down choose a mode, A switches to it, X switches the colour depth, BACK ends the title.

#include <GL/gl.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <xodk.hpp>
#include <string>
#include <vector>

namespace {

namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

constexpr int BLENDED_LAYERS = 12;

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
    bool sixteenBit = false;
    int width = 0;
    int height = 0;
};

// Closes the widgets first: they draw with the GPU the context started, which goes with it.
void Close(Graphics &graphics)
{
    ui::Close();
    if (graphics.context != nullptr)
        SDL_GL_DestroyContext(graphics.context);
    if (graphics.window != nullptr)
        SDL_DestroyWindow(graphics.window);
    graphics.window = nullptr;
    graphics.context = nullptr;
}

// Makes the window at mode and its context in the colour depth asked for, and opens the widgets over it (at the new
// mode's logical size); false with SDL_GetError set on failure.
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
    if (!ui::OpenOverlay())
        SDL_Log("video_modes: the widgets did not open");
    return true;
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

// --- The title

struct Timing {
    double frameMilliseconds = 0.0;
    double drawMilliseconds = 0.0;
};

// The panel at the screen's top left and the buttons along the bottom, in logical units (ui::GetScreenArea).
constexpr float PANEL_MARGIN = 24;
constexpr float LINE_HEIGHT = 12;
constexpr float MODE_ROW_HEIGHT = 16;
constexpr int MOST_MODE_ROWS = 8;
constexpr float HINTS_FROM_BOTTOM = 32;

// The console's video settings, the mode now, its memory and times in a panel, the modes as a list with the chosen one
// selected, and the buttons along the bottom: XODK UI's widgets over the frame.
void DrawPanel(const Graphics &graphics, const std::vector<SDL_DisplayMode> &modes, int chosen, ui::ListState &list, const Timing &timing,
               const std::string &error)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    int modeRows = std::min(static_cast<int>(modes.size()), MOST_MODE_ROWS);
    float listHeight = MODE_ROW_HEIGHT * static_cast<float>(modeRows);
    float height = 4 * LINE_HEIGHT + listHeight + 40;
    ui::Panel panel = ui::DrawPanel(ui::Rect{PANEL_MARGIN, PANEL_MARGIN, screen.w - 2 * PANEL_MARGIN, height});
    panel.y += 6;
    const char *avPack = SDL_GetStringProperty(SDL_GetDisplayProperties(SDL_GetPrimaryDisplay()), "XODK.display.av_pack", "unknown");
    char line[160];
    SDL_snprintf(line, sizeof(line), "Video standard %s, AV pack %s, widescreen %s, letterbox %s",
                 DescribeVideoStandard(xodk::console::settings::GetTvStandard()), avPack, DisplayFlag("XODK.display.widescreen") ? "on" : "off",
                 DisplayFlag("XODK.display.letterbox") ? "on" : "off");
    ui::DrawText(panel.x, panel.y, line, theme.dimText);
    panel.y += LINE_HEIGHT;
    SDL_snprintf(line, sizeof(line), "Now %d x %d, %s, %s colour", graphics.width, graphics.height,
                 DisplayFlag("XODK.display.interlaced") ? "interlaced" : "progressive", graphics.sixteenBit ? "16-bit" : "32-bit");
    ui::DrawText(panel.x, panel.y, line, theme.text);
    panel.y += LINE_HEIGHT;
    SDL_snprintf(line, sizeof(line), "Framebuffers %.2f MiB   frame %.1f ms   GPU draw %.1f ms",
                 static_cast<double>(xodk::graphics::gpu::GetFramebufferBytes()) / (1024.0 * 1024.0), timing.frameMilliseconds, timing.drawMilliseconds);
    ui::DrawText(panel.x, panel.y, line, theme.accentLight);
    panel.y += LINE_HEIGHT;
    ui::DrawText(panel.x, panel.y, error, theme.warning);
    panel.y += LINE_HEIGHT;
    ui::DrawPanelSection(panel, "Modes");
    ui::ListView view = ui::BeginList(ui::Rect{panel.x, panel.y, panel.width, listHeight}, static_cast<int>(modes.size()), MODE_ROW_HEIGHT, chosen, list);
    for (int index = 0; index < static_cast<int>(modes.size()); index++) {
        if (!ui::IsRowVisible(view, index))
            continue;
        ui::Rect row = ui::ListRow(view, index);
        ui::DrawText(row.x + 12, row.y + 4, DescribeMode(modes[static_cast<size_t>(index)]), index == chosen ? theme.accentPale : theme.text);
    }
    ui::EndList(view);
    ui::DrawHints(PANEL_MARGIN, screen.h - HINTS_FROM_BOTTOM,
                  {{ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "CHOOSE"},
                   {ui::GamepadGlyph(Button::A), "SWITCH"},
                   {ui::GamepadGlyph(Button::X), "16/32-BIT COLOUR"},
                   {ui::GamepadGlyph(Button::BACK), "END"}});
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
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        return Fail("SDL_Init");
    std::vector<SDL_DisplayMode> modes = ListModes();
    if (modes.empty())
        return Fail("No video modes");
    int chosen = 0;
    Graphics graphics;
    if (!Open(graphics, modes[0], false))
        return Fail("Window or context");

    ui::ListState list;
    std::string error;
    Timing timing;
    Uint64 lastFrame = SDL_GetTicksNS();
    Uint64 nextTiming = 0;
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
        }

        // The TV's shape: 16:9 for HD modes and widescreen TVs, else 4:3.
        bool wide = graphics.height >= 720 || DisplayFlag("XODK.display.widescreen");
        float sceneWidth = 480.0f * (wide ? 16.0f / 9.0f : 4.0f / 3.0f);
        Uint64 drawStart = SDL_GetTicksNS();
        glViewport(0, 0, graphics.width, graphics.height);
        DrawScene(sceneWidth, static_cast<float>(drawStart) / SDL_NS_PER_SECOND);
        glFinish();
        Uint64 drawEnd = SDL_GetTicksNS();
        // The widgets after the timed draw: the GPU time shown is the test scene's alone.
        ui::BeginFrame();
        DrawPanel(graphics, modes, chosen, list, timing, error);
        ui::EndFrame();
        SDL_GL_SwapWindow(graphics.window);

        Uint64 now = SDL_GetTicksNS();
        frameSum += static_cast<double>(now - lastFrame) / SDL_NS_PER_MS;
        drawSum += static_cast<double>(drawEnd - drawStart) / SDL_NS_PER_MS;
        framesSummed++;
        lastFrame = now;
        if (now >= nextTiming) {
            timing = Timing{frameSum / framesSummed, drawSum / framesSummed};
            frameSum = 0.0;
            drawSum = 0.0;
            framesSummed = 0;
            nextTiming = now + SDL_NS_PER_SECOND / 2;
        }
    }
    Close(graphics);
    SDL_Quit();
    return 0;
}
