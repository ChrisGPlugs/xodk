// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Transitions: every effect of <xodk/graphics/gl/transitions.hpp>, from one screen to the next, at 720p (640 x 480
// where 720p is off). Four scenes, each its own colours and shapes, with the list of effects over them: up and down
// choose an effect, left and right its length, X plays it inside the title (gl::BeginOldScreen, then the
// next scene), Y held pauses it, A plays it across a relaunch: the title starts itself again with the effect, its
// length and the scene in its launch data, its last frame stays on screen through the reboot, and the new run takes it
// (video::TakePreviousTitleFrame) and plays the effect from it into the next scene. Started from XODK Dash, the dash's
// last frame turns to dust and the sample forms out of dust. BACK on a pad (or Escape) ends the title. The list, the
// transition time slider and the buttons are XODK UI's widgets drawn over the OpenGL frame (ui::OpenOverlay), so they
// stay put while the scenes change under them.

#include <GL/gl.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <xodk.hpp>

namespace {

namespace gl = xodk::graphics::gl;
namespace video = xodk::graphics::video;
namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

// 720p, or 640 x 480 where the console's video settings do not allow 720p.
constexpr int HD_WIDTH = 1280;
constexpr int HD_HEIGHT = 720;
constexpr int SD_WIDTH = 640;
constexpr int SD_HEIGHT = 480;
constexpr float PI = std::numbers::pi_v<float>;
// A transition's length in seconds: the slider's range, step and starting value.
constexpr int SHORTEST_TENTHS = 3;
constexpr int LONGEST_TENTHS = 50;
constexpr int DEFAULT_TENTHS = 16;
// The longest step a frame takes the transition: a pause (a debugger's stop, a screenshot) does not skip it.
constexpr float LONGEST_STEP_SECONDS = 0.1f;
constexpr int SCENE_COUNT = 4;
// The widgets' layout in logical units (ui::GetScreenArea): the effects panel at the left, the buttons along the bottom.
constexpr float PANEL_LEFT = 24;
constexpr float PANEL_TOP = 24;
constexpr float PANEL_WIDTH = 300;
constexpr float ROW_HEIGHT = 18;
constexpr float HINTS_FROM_BOTTOM = 32;

// What a relaunch hands the next run: the effect to play from the last frame, its length in tenths of a second, and
// the scene it was on.
struct RelaunchData {
    char tag[16];
    uint32_t effect;
    uint32_t tenths;
    uint32_t scene;
};

constexpr char RELAUNCH_TAG[16] = "gl_transitions";

// The window's size, and the layout's unit: a pixel at 640 x 480, one and a half at 720p.
float screenWidth = SD_WIDTH;
float screenHeight = SD_HEIGHT;
float unit = 1.0f;

// A scene's look: the background's top and bottom colours, the shapes' colour and how many corners they have.
struct SceneLook {
    float top[3];
    float bottom[3];
    float shapes[3];
    int corners;
    const char *name;
};

constexpr SceneLook SCENES[SCENE_COUNT] = {
    {{0.05f, 0.10f, 0.35f}, {0.00f, 0.55f, 0.65f}, {1.00f, 0.85f, 0.20f}, 3, "Lagoon"},
    {{0.45f, 0.05f, 0.25f}, {0.95f, 0.45f, 0.10f}, {0.20f, 0.95f, 0.90f}, 4, "Sunset"},
    {{0.02f, 0.20f, 0.05f}, {0.55f, 0.75f, 0.15f}, {0.95f, 0.30f, 0.60f}, 5, "Meadow"},
    {{0.10f, 0.02f, 0.20f}, {0.35f, 0.20f, 0.60f}, {0.40f, 1.00f, 0.40f}, 6, "Nebula"},
};

// The scene's background, a ring of turning shapes, and its name.
void DrawScene(gl::TextFont *font, int scene, float seconds)
{
    const SceneLook &look = SCENES[scene];
    glClear(GL_COLOR_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, screenWidth, screenHeight, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    const GLfloat background[] = {0.0f, 0.0f, screenWidth, 0.0f, screenWidth, screenHeight, 0.0f, screenHeight};
    const GLfloat backgroundColors[] = {
        look.top[0],    look.top[1],    look.top[2],    look.top[0],    look.top[1],    look.top[2],
        look.bottom[0], look.bottom[1], look.bottom[2], look.bottom[0], look.bottom[1], look.bottom[2],
    };
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, background);
    glColorPointer(3, GL_FLOAT, 0, backgroundColors);
    glDrawArrays(GL_QUADS, 0, 4);
    glDisableClientState(GL_COLOR_ARRAY);

    // Eight shapes on a ring around the centre, each a fan of its corners.
    constexpr int SHAPES = 8;
    std::array<GLfloat, 2 * 8> fan{};
    for (int shape = 0; shape < SHAPES; shape++) {
        float ringAngle = seconds * 0.4f + 2.0f * PI * static_cast<float>(shape) / SHAPES;
        float centerX = screenWidth * 0.5f + std::cos(ringAngle) * 170.0f * unit;
        float centerY = screenHeight * 0.5f + std::sin(ringAngle) * 150.0f * unit;
        float spin = seconds * 1.5f + static_cast<float>(shape);
        for (int corner = 0; corner < look.corners; corner++) {
            float angle = spin + 2.0f * PI * static_cast<float>(corner) / static_cast<float>(look.corners);
            fan[static_cast<size_t>(corner) * 2] = centerX + std::cos(angle) * 40.0f * unit;
            fan[static_cast<size_t>(corner) * 2 + 1] = centerY + std::sin(angle) * 40.0f * unit;
        }
        float shade = 0.6f + 0.4f * std::sin(seconds * 2.0f + static_cast<float>(shape));
        glColor3f(look.shapes[0] * shade, look.shapes[1] * shade, look.shapes[2] * shade);
        glVertexPointer(2, GL_FLOAT, 0, fan.data());
        glDrawArrays(GL_POLYGON, 0, look.corners);
    }
    glDisableClientState(GL_VERTEX_ARRAY);
    gl::TextStyle style{.scale = 4.0f * unit, .shadowColor = 0xC0000000};
    gl::TextSize size = gl::MeasureString(look.name, style.scale);
    gl::PrintString(font, (screenWidth - size.width) * 0.5f, (screenHeight - size.height) * 0.5f, style, "%s", look.name);
}

// The list of effects at the left in a panel, the chosen one under the selection bar, the transition time on a slider
// under it, and the buttons along the bottom.
void DrawMenu(int chosen, int tenths, ui::ListState &list)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    float listHeight = ROW_HEIGHT * gl::TRANSITION_EFFECT_COUNT;
    ui::Panel panel = ui::DrawPanel(ui::Rect{PANEL_LEFT, PANEL_TOP, PANEL_WIDTH, listHeight + 58});
    ui::ListView view = ui::BeginList(ui::Rect{panel.x, panel.y, panel.width, listHeight}, gl::TRANSITION_EFFECT_COUNT, ROW_HEIGHT, chosen, list);
    for (int effect = 0; effect < gl::TRANSITION_EFFECT_COUNT; effect++) {
        if (!ui::IsRowVisible(view, effect))
            continue;
        ui::Rect row = ui::ListRow(view, effect);
        ui::DrawText(row.x + 16, row.y + 5, gl::DescribeTransitionEffect(static_cast<gl::TransitionEffect>(effect)),
                     effect == chosen ? theme.accentPale : theme.text);
    }
    ui::EndList(view);
    panel.y += listHeight + 8;
    ui::DrawPanelSection(panel, "TRANSITION TIME");
    char length[16];
    std::snprintf(length, sizeof(length), "%d.%d S", tenths / 10, tenths % 10);
    float lengthWidth = ui::MeasureText("0.0 S");
    float fraction = static_cast<float>(tenths - SHORTEST_TENTHS) / (LONGEST_TENTHS - SHORTEST_TENTHS);
    ui::DrawSlider(ui::Rect{panel.x, panel.y + 1, panel.width - lengthWidth - 12, 12}, fraction);
    ui::DrawText(panel.x + panel.width - lengthWidth, panel.y + 3, length, theme.text);
    ui::DrawHints(PANEL_LEFT, screen.h - HINTS_FROM_BOTTOM,
                  {{ui::GamepadGlyph(Button::A), "RELAUNCH"},
                   {ui::GamepadGlyph(Button::X), "PLAY"},
                   {ui::GamepadGlyph(Button::Y), "PAUSE"},
                   {ui::ArrowGlyph(ui::ButtonShape::LEFT_RIGHT), "TRANSITION TIME"}});
}

// Starts this title again with the effect and the scene in its launch data. The GL context stays up: the GPU's
// shutdown at the reboot leaves the frame on screen for the next run.
void Relaunch(int effect, int tenths, int scene)
{
    std::array<uint8_t, xodk::title::LAUNCH_DATA_BYTES> data{};
    RelaunchData relaunch{};
    std::memcpy(relaunch.tag, RELAUNCH_TAG, sizeof(RELAUNCH_TAG));
    relaunch.effect = static_cast<uint32_t>(effect);
    relaunch.tenths = static_cast<uint32_t>(tenths);
    relaunch.scene = static_cast<uint32_t>(scene);
    std::memcpy(data.data(), &relaunch, sizeof(relaunch));
    char path[256];
    if (!xodk::title::GetImagePath(path, sizeof(path)) || !xodk::title::LaunchTitle(path, data.data()))
        std::printf("gl_transitions: the relaunch failed\n");
}

// The launch data of a relaunch by this title, or false when it was started some other way.
bool ReadRelaunch(RelaunchData *relaunch)
{
    const uint8_t *data = nullptr;
    if (xodk::title::GetLaunchData(&data) != xodk::title::LaunchKind::BY_TITLE || data == nullptr)
        return false;
    std::memcpy(relaunch, data, sizeof(*relaunch));
    return std::memcmp(relaunch->tag, RELAUNCH_TAG, sizeof(RELAUNCH_TAG)) == 0 && relaunch->effect < gl::TRANSITION_EFFECT_COUNT
           && relaunch->scene < SCENE_COUNT && relaunch->tenths >= SHORTEST_TENTHS && relaunch->tenths <= LONGEST_TENTHS;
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
    // The frame the previous run left, taken before the window sets the mode. The window keeps it on screen until the
    // first frame, so nothing black comes between.
    RelaunchData relaunch{};
    bool relaunched = ReadRelaunch(&relaunch);
    video::PreviousTitleFrame previous{};
    bool havePrevious = video::TakePreviousTitleFrame(&previous);

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("gl_transitions: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Transitions", HD_WIDTH, HD_HEIGHT, SDL_WINDOW_OPENGL);
    if (window == nullptr) {
        std::printf("gl_transitions: no 720p (%s), 640 x 480 instead\n", SDL_GetError());
        window = SDL_CreateWindow("GL Transitions", SD_WIDTH, SD_HEIGHT, SDL_WINDOW_OPENGL);
    }
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_transitions: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window, &width, &height);
    screenWidth = static_cast<float>(width);
    screenHeight = static_cast<float>(height);
    unit = screenHeight / SD_HEIGHT;
    gl::TextFont *font = gl::CreateTextFont();
    // The widgets over the OpenGL frame: the window keeps the screen, its swap shows them.
    if (!ui::OpenOverlay())
        std::printf("gl_transitions: the widgets did not open\n");
    ui::ListState list;

    int scene = 0;
    int chosen = static_cast<int>(gl::TransitionEffect::DUST_TO_DUST);
    int tenths = DEFAULT_TENTHS;
    // The transition's targets, made once: making GPU memory mid-frame stalls.
    gl::Transition *transition = gl::CreateTransition();
    if (transition == nullptr) {
        std::printf("gl_transitions: no GPU memory for the transition's screens\n");
        return 1;
    }
    bool transitioning = false;
    gl::TransitionEffect playing = gl::TransitionEffect::CROSSFADE;
    float progress = 0.0f;
    // Started by this title's relaunch: its effect, length and next scene. Started by anything else that left its last
    // frame (XODK Dash): dust to dust.
    if (havePrevious) {
        transitioning = gl::SetPreviousTitleScreen(transition, previous);
        video::ReleasePreviousTitleFrame();
        playing = relaunched ? static_cast<gl::TransitionEffect>(relaunch.effect) : gl::TransitionEffect::DUST_TO_DUST;
        progress = 0.0f;
        std::printf("gl_transitions: %s from the previous title's %d x %d frame\n", gl::DescribeTransitionEffect(playing), previous.width,
                    previous.height);
    } else {
        std::printf("gl_transitions: the previous title left no frame\n");
    }
    if (relaunched) {
        chosen = static_cast<int>(relaunch.effect);
        tenths = static_cast<int>(relaunch.tenths);
        scene = static_cast<int>((relaunch.scene + 1) % SCENE_COUNT);
    }

    Uint64 lastTicks = SDL_GetTicks();
    Uint64 lastTicksBefore = lastTicks;
    Uint64 secondStart = lastTicks;
    Uint64 longestFrame = 0;
    int framesThisSecond = 0;
    bool paused = false;
    bool running = true;
    while (running) {
        bool relaunch = false;
        bool playHere = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
            if ((event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) && event.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH)
                paused = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN || transitioning)
                continue;
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP)
                chosen = (chosen + gl::TRANSITION_EFFECT_COUNT - 1) % gl::TRANSITION_EFFECT_COUNT;
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN)
                chosen = (chosen + 1) % gl::TRANSITION_EFFECT_COUNT;
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT)
                tenths = std::max(tenths - 1, SHORTEST_TENTHS);
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT)
                tenths = std::min(tenths + 1, LONGEST_TENTHS);
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
                relaunch = true;
            if (event.gbutton.button == SDL_GAMEPAD_BUTTON_WEST)
                playHere = true;
        }
        Uint64 ticks = SDL_GetTicks();
        float step = std::min(static_cast<float>(ticks - lastTicks) / 1000.0f, LONGEST_STEP_SECONDS);
        lastTicks = ticks;
        float seconds = static_cast<float>(ticks) / 1000.0f;
        if (relaunch) {
            std::printf("gl_transitions: relaunching with %s\n", gl::DescribeTransitionEffect(static_cast<gl::TransitionEffect>(chosen)));
            Relaunch(chosen, tenths, scene);
        }
        if (playHere) {
            // The old scene drawn once more, into the old screen; the next scene follows under the effect.
            gl::BeginOldScreen(transition);
            DrawScene(font, scene, seconds);
            gl::EndScreen(transition);
            transitioning = true;
            playing = static_cast<gl::TransitionEffect>(chosen);
            scene = (scene + 1) % SCENE_COUNT;
            progress = 0.0f;
        }

        // While a transition plays, the scene goes into its new screen, and the effect onto the window.
        if (transitioning)
            gl::BeginNewScreen(transition);
        DrawScene(font, scene, seconds);
        if (transitioning) {
            gl::EndScreen(transition);
            // Y held pauses the transition, to look at one of its frames.
            if (!paused)
                progress += step / (static_cast<float>(tenths) / 10.0f);
            gl::DrawTransition(transition, playing, std::min(progress, 1.0f));
            transitioning = progress < 1.0f;
        }
        ui::BeginFrame();
        DrawMenu(chosen, tenths, list);
        ui::EndFrame();
        SDL_GL_SwapWindow(window);

        // Once a second: frames drawn and the longest frame, to the debug output.
        framesThisSecond++;
        longestFrame = std::max(longestFrame, ticks - lastTicksBefore);
        lastTicksBefore = ticks;
        if (ticks - secondStart >= 1000) {
            std::printf("gl_transitions: %d frames a second, longest %d ms, %s\n", framesThisSecond, static_cast<int>(longestFrame),
                        transitioning ? gl::DescribeTransitionEffect(playing) : "no transition");
            secondStart = ticks;
            framesThisSecond = 0;
            longestFrame = 0;
        }
    }
    ui::Close();
    gl::DestroyTransition(transition);
    gl::DestroyTextFont(font);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
