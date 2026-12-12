// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// NEON_NV2A: a rain-slicked alley at night, XODK's tech demo.
// Everything is made at start-up, from nothing but the code and a font built into the XBE: the textures (cobblestones,
// bricks, metal, their normal maps, a normalization cube map, raindrop ripples, the neon signs from SDL_ttf's glyphs
// and stroked tubes, the banners' prints), the street and walls in vertex buffers, the props in display lists.
// Per-pixel lighting comes from ARB_vertex_program and all eight NV_register_combiners stages, the banners wave and the
// rain falls in vertex programs, steam rises from the vents and mist crawls along the street, lightning strikes with
// thunder, and a "Built with XODK" sign at the far archway ignites the first time it comes into view and stays on the
// fritz. The sound is synthesised as it plays, and the music (Joth's "Cyberpunk Moonlight Sonata", CC0, from the
// disc's music folder) streams through SDL_mixer, both through SDL3's audio on the APU. The making takes seconds, so a
// neon splash (splash.hpp) shows within a quarter of a second of the start and follows it with a meter, the textures
// made on a loading thread (loading.hpp) and the rest between its frames, then fades into the alley.
//
// The pad: the left stick flies (the right trigger speeds moving and turning up, to 4 times when fully pressed), the right stick looks
// (pushed up it looks down, unless the options say otherwise); A cycles the render modes (a toast names each), B pauses
// the animation, D-pad right calls a lightning strike, START opens the options (saved with xodk::console::saves; drawn
// with XODK UI's widgets over the OpenGL frame, ui::OpenOverlay), BACK ends the title. The options' video mode switches
// between 480p, 720p and 1080i (those the console offers) by making the window, the GL context and everything in it
// again. Once a second the frame rate, frame time, draws and the effects in use go to the debug output; at the start
// and at each mode change, the video mode, the framebuffers' bytes
// and the textures'. A start-up failure is shown on the screen, and the title waits there.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <xodk.hpp>
#include <string>

#include "atmosphere.hpp"
#include "finale_sign.hpp"
#include "hud.hpp"
#include "loading.hpp"
#include "options.hpp"
#include "passes.hpp"
#include "procedural_textures.hpp"
#include "renderer.hpp"
#include "scene.hpp"
#include "shaders.hpp"
#include "sound.hpp"
#include "splash.hpp"

namespace {

using namespace neon_alley;

// --- Start-up

#ifdef _WIN32
constexpr const char *PATH_SEPARATOR = "\\";
#else
constexpr const char *PATH_SEPARATOR = "/";
#endif

// The music: a file on the disc (not in the XBE), so a netbooted XBE plays without it.
constexpr const char *MUSIC_FILE = "cyberpunk_moonlight_sonata.ogg";

std::string MusicPath()
{
    const char *base = SDL_GetBasePath();
    return std::string(base != nullptr ? base : "") + "music" + PATH_SEPARATOR + MUSIC_FILE;
}

// The video modes' sizes, in VideoChoice's order.
constexpr SDL_Point VIDEO_SIZES[VIDEO_CHOICES] = {{640, 480}, {1280, 720}, {1920, 1080}};

// Which of the video modes the console offers (its video settings and AV pack).
void FindOfferedModes(Menu &menu)
{
    int count = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &count);
    for (int choice = 0; choice < VIDEO_CHOICES; choice++) {
        menu.offered[choice] = false;
        for (int index = 0; index < count; index++) {
            if (modes[index]->w == VIDEO_SIZES[choice].x && modes[index]->h == VIDEO_SIZES[choice].y)
                menu.offered[choice] = true;
        }
    }
    SDL_free(modes);
    menu.offered[0] = true;
}

bool HasExtension(const char *name)
{
    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    return extensions != nullptr && SDL_strstr(extensions, name) != nullptr;
}

// The video mode the window got: its size, refresh rate and whether it is interlaced (XODK's display property).
void PrintVideoMode(SDL_Window *window)
{
    SDL_DisplayID display = SDL_GetDisplayForWindow(window);
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(display);
    if (mode == nullptr)
        return;
    bool interlaced = SDL_GetBooleanProperty(SDL_GetDisplayProperties(display), "XODK.display.interlaced", false);
    std::printf("neon_alley: mode %d x %d, %.0f Hz, %s\n", mode->w, mode->h, static_cast<double>(mode->refresh_rate),
                interlaced ? "interlaced" : "progressive");
}

// A failure the title cannot go on from: printed on the debug output and, with SDL and the GPU put away, on the debug
// screen under heading; the title then waits there rather than going back to the dashboard, so the reason stays
// readable.
[[noreturn]] void ShowError(const char *heading, const char *what)
{
    std::printf("neon_alley: %s %s\n", heading, what);
    xodk::ui::Close();
    SDL_Quit();
    if (xodk::graphics::video::SetMode(640, 480, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ)) {
        xodk::debug::screen::SetTextColor(0xFF6060);
        xodk::debug::screen::Print("Neon Alley %s\n\n", heading);
        xodk::debug::screen::SetTextColor(0xFFFFFF);
        xodk::debug::screen::Print("%s\n", what);
    }
    for (;;)
        SDL_Delay(1000);
}

[[noreturn]] void ShowStartupError(const char *what)
{
    ShowError("could not start:", what);
}

// --- The window and everything in its GL context

struct Graphics {
    SDL_Window *window;
    SDL_GLContext context;
    SDL_Point size;
    Textures textures;
    Programs programs;
    Scene scene;
    Passes passes;
    Hud hud;
    bool reduced;  // 1080i in 32-bit: smaller shadow maps and no reflection (its framebuffers take 25 MB of the 64; 12 MB in 16-bit)
};

void CloseGraphics(Graphics &graphics)
{
    if (graphics.context != nullptr) {
        DestroyPasses(graphics.passes);
        DestroyHud(graphics.hud);
        DestroyScene(graphics.scene);
        DeletePrograms(graphics.programs);
        DestroyTextures(graphics.textures);
        SDL_GL_DestroyContext(graphics.context);
    }
    if (graphics.window != nullptr)
        SDL_DestroyWindow(graphics.window);
    graphics = {};
}

// The colour and depth the next windows get (SDL's GL attributes): 16-bit colour (R5G6B5, dithered by the GL's default
// GL_DITHER) with a 16-bit depth buffer, or 32-bit colour with a 24-bit one.
void SetColorDepth(bool sixteenBit)
{
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, sixteenBit ? 5 : 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, sixteenBit ? 6 : 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, sixteenBit ? 5 : 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, sixteenBit ? 0 : 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, sixteenBit ? 16 : 24);
}

// Makes the window at the video mode (its size picks the mode) and its GL context. 1080i keeps two framebuffers, not
// three: each is 8 MB at 32 bits a pixel, 4 MB at 16; in 32-bit it also reduces the effects. Returns null or what failed.
const char *OpenWindow(Graphics &graphics, VideoChoice choice)
{
    graphics = {};
    graphics.size = VIDEO_SIZES[static_cast<int>(choice)];
    SDL_SetHint(SDL_HINT_VIDEO_DOUBLE_BUFFER, choice == VideoChoice::HIGH_1080I ? "1" : "0");
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    // 480p is drawn with 4 samples a pixel (ARB_multisample), reduced through the 3x3 gaussian filter.
    bool multisampled = choice == VideoChoice::STANDARD_480P;
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, multisampled ? 1 : 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, multisampled ? 4 : 0);
    graphics.window = SDL_CreateWindow("Neon Alley", graphics.size.x, graphics.size.y, SDL_WINDOW_OPENGL);
    graphics.context = graphics.window != nullptr ? SDL_GL_CreateContext(graphics.window) : nullptr;
    if (graphics.context == nullptr)
        return "The window or its OpenGL context could not be made.";
    if (!HasExtension("GL_ARB_vertex_program") || !HasExtension("GL_NV_register_combiners"))
        return "The OpenGL lacks GL_ARB_vertex_program or GL_NV_register_combiners.";
    SDL_GL_SetSwapInterval(1);
    SDL_GetWindowSizeInPixels(graphics.window, &graphics.size.x, &graphics.size.y);
    int redBits = 8;
    static_cast<void>(SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &redBits));
    graphics.reduced = choice == VideoChoice::HIGH_1080I && redBits > 5;
    return nullptr;
}

// The video mode and the memory budget: the framebuffers, the textures, the render targets, and the GPU heap's use.
void PrintGraphics(const Graphics &graphics)
{
    PrintVideoMode(graphics.window);
    std::printf("neon_alley: framebuffer bytes %zu, texture bytes %zu\n", xodk::graphics::gpu::GetFramebufferBytes(), graphics.textures.bytes);
    constexpr double MEGABYTE = 1048576.0;
    xodk::graphics::gpu::MemoryStatistics memory = xodk::graphics::gpu::GetMemoryStatistics();
    std::printf("neon_alley: memory budget: framebuffers %.1f MB, textures %.1f MB, targets %.1f MB (%s), GPU heap %.1f MB used of %.1f MB, "
                "largest free %.1f MB, console RAM %d MB\n",
                static_cast<double>(xodk::graphics::gpu::GetFramebufferBytes()) / MEGABYTE, static_cast<double>(graphics.textures.bytes) / MEGABYTE,
                static_cast<double>(PassBytes(graphics.passes)) / MEGABYTE, graphics.reduced ? "reduced effects" : "full effects",
                static_cast<double>(memory.usedBytes) / MEGABYTE, static_cast<double>(memory.reservedBytes) / MEGABYTE,
                static_cast<double>(memory.largestFreeBlock) / MEGABYTE, SDL_GetSystemRAM());
}

// Makes the window, the GL context and everything drawn with it at once (a video mode change; the start-up spreads the
// same work over the splash's frames, LoadAlley below). Returns null or what failed.
const char *OpenGraphics(Graphics &graphics, VideoChoice choice)
{
    if (const char *failure = OpenWindow(graphics, choice))
        return failure;
    if (!CreateTextures(graphics.textures))
        return "The neon signs' font did not load.";
    if (!LoadPrograms(graphics.programs))
        return "A vertex program did not assemble (the debug output says which).";
    if (!CreateHud(graphics.hud, graphics.size.x, graphics.size.y))
        return "The HUD's font did not load.";
    CreateScene(graphics.scene);
    if (!CreatePasses(graphics.passes, graphics.reduced))
        return "A framebuffer object of the shadows or the reflection is not complete.";
    SetUpRenderer();
    PrintGraphics(graphics);
    if (glGetError() == GL_OUT_OF_MEMORY)
        return "The GPU's memory ran out.";
    return nullptr;
}

// Opens the graphics at choice, catching a failed allocation; null or what failed.
const char *TryOpenGraphics(Graphics &graphics, VideoChoice choice)
{
    try {
        return OpenGraphics(graphics, choice);
    } catch (const std::bad_alloc &) {
        return "The memory ran out.";
    }
}

// Switches to another video mode; if it fails (out of memory, most likely at 1080i), to the one before, then 720p, then
// 480p. choice becomes the mode opened; false when none opens.
bool SwitchVideoMode(Graphics &graphics, VideoChoice &choice, VideoChoice previous)
{
    const VideoChoice tries[4] = {choice, previous, VideoChoice::HIGH_720P, VideoChoice::STANDARD_480P};
    for (VideoChoice attempt : tries) {
        CloseGraphics(graphics);
        const char *failure = TryOpenGraphics(graphics, attempt);
        if (failure == nullptr) {
            choice = attempt;
            return true;
        }
        std::printf("neon_alley: %s: %s\n", DescribeVideoChoice(attempt), failure);
    }
    return false;
}

// The last frame before a video mode change: "Switching to 720p..." in a wait dialog (XODK UI) over the darkened
// frame, shown before the window goes.
void ShowSwitching(const Graphics &graphics, VideoChoice choice)
{
    xodk::ui::Dialog dialog;
    dialog.kind = xodk::ui::DialogKind::WAIT;
    dialog.title = std::string("Switching to ") + DescribeVideoChoice(choice) + "...";
    xodk::ui::BeginFrame();
    xodk::ui::DrawDialog(xodk::ui::GetScreenArea(), dialog);
    xodk::ui::EndFrame();
    SDL_GL_SwapWindow(graphics.window);
}

// --- The start-up: the splash while the alley is made

// The textures' uploads in the order CreateTextures makes them: how long making each takes (milliseconds in xemu,
// 2026-11-27; the meter's weights) and what the status line says while it is made. Uploads past the list (textures
// added later) weigh LATER_TEXTURE_WEIGHT.
struct TextureStep {
    float weight;
    const char *status;
};

constexpr TextureStep TEXTURE_STEPS[] = {
    {120.0f, "bending neon tubes..."},     // the "NV2A" sign
    {260.0f, "bending neon tubes..."},     // the finale's sign
    {350.0f, "wiring the signs..."},       // the neon atlas
    {620.0f, "printing banners..."},
    {620.0f, "printing banners..."},
    {620.0f, "printing banners..."},
    {900.0f, "laying cobblestones..."},
    {250.0f, "laying cobblestones..."},    // their normal map
    {5.0f, "laying cobblestones..."},      // the puddle mask
    {550.0f, "stacking bricks..."},
    {170.0f, "stacking bricks..."},
    {80.0f, "rusting the metal..."},
    {30.0f, "rusting the metal..."},
    {70.0f, "rusting the metal..."},
    {305.0f, "rippling the puddles..."},
    {5.0f, "generating textures..."},      // the normalization cube map
    {13.0f, "generating textures..."},     // the lamp's halo
    {4.0f, "generating textures..."},      // the steam puff
    {4.0f, "generating textures..."},      // the ripple ring
    {30.0f, "stirring the mist..."},       // the ground mist's noise
};
constexpr float LATER_TEXTURE_WEIGHT = 100.0f;

// The GL thread's steps after the textures, their weights on the meter and their status lines.
enum class LoadingStep : uint8_t { TEXTURES, PROGRAMS, SCENE, PASSES, RENDERER, CONTROLLERS, READY };
// Their names for the log, in their order.
constexpr const char *LOADING_STEP_NAMES[] = {"textures", "programs", "scene", "passes", "renderer", "controllers", "ready"};

constexpr float PROGRAMS_WEIGHT = 10.0f;
constexpr float SCENE_WEIGHT = 50.0f;
constexpr float PASSES_WEIGHT = 10.0f;
constexpr float RENDERER_WEIGHT = 20.0f;

// The splash stays at least this long, and its tubes this long after their ignition, before it fades; a status stays
// on its line at least this long, so it can be read.
constexpr float SPLASH_LEAST_SECONDS = 1.5f;
constexpr float IGNITION_LEAST_SECONDS = 2.6f;
constexpr float STATUS_LEAST_SECONDS = 0.3f;

// The start-up's work in progress: the loading threads (textures, controllers), the GL thread's step, and the status
// line and frame times shown and measured along the way. Times are nanoseconds from SDL_GetTicksNS.
struct Loading {
    LoadingTask textureTask;
    LoadingTask controllerTask;
    bool texturesMade;
    LoadingStep step;
    int uploads;
    Uint64 lastUpload;
    Uint64 texturesDone;
    Uint64 controllersDone;
    Uint64 programsNanoseconds;
    Uint64 sceneNanoseconds;
    bool sceneGlitched;  // the splash glitched on the frame before the scene's long step
    const char *status;
    Uint64 statusSince;
    int frames;
    Uint64 longestFrame;
    int slowFrames;  // over 20 ms
};

float TextureWeight(int upload)
{
    return upload < static_cast<int>(std::size(TEXTURE_STEPS)) ? TEXTURE_STEPS[upload].weight : LATER_TEXTURE_WEIGHT;
}

// The share of the loading done, 0 to 1: the uploads made and the one being made (by the time it has taken, at most
// nine tenths of its weight), then the GL thread's steps.
float MeasureProgress(const Loading &loading, Uint64 now)
{
    float listed = 0.0f;
    for (const TextureStep &step : TEXTURE_STEPS)
        listed += step.weight;
    float made = 0.0f;
    for (int upload = 0; upload < loading.uploads; upload++)
        made += TextureWeight(upload);
    float textures = std::max(listed, made);
    float done = made;
    if (loading.step == LoadingStep::TEXTURES) {
        float elapsed = static_cast<float>(now - loading.lastUpload) / 1e6f;
        done += std::min(elapsed, 0.9f * TextureWeight(loading.uploads));
    } else {
        done = textures;
    }
    if (loading.step > LoadingStep::PROGRAMS)
        done += PROGRAMS_WEIGHT;
    if (loading.step > LoadingStep::SCENE)
        done += SCENE_WEIGHT;
    if (loading.step > LoadingStep::PASSES)
        done += PASSES_WEIGHT;
    if (loading.step > LoadingStep::RENDERER)
        done += RENDERER_WEIGHT;
    if (loading.step == LoadingStep::READY)
        return 1.0f;
    return std::min(done / (textures + PROGRAMS_WEIGHT + SCENE_WEIGHT + PASSES_WEIGHT + RENDERER_WEIGHT), 0.99f);
}

const char *DescribeLoadingStep(const Loading &loading)
{
    switch (loading.step) {
    case LoadingStep::TEXTURES:
        return loading.uploads < static_cast<int>(std::size(TEXTURE_STEPS)) ? TEXTURE_STEPS[loading.uploads].status : "generating textures...";
    case LoadingStep::PROGRAMS:
        return "assembling shaders...";
    case LoadingStep::SCENE:
        return "building the alley...";
    case LoadingStep::PASSES:
        return "casting shadows...";
    case LoadingStep::RENDERER:
        return "tuning the rain...";
    case LoadingStep::CONTROLLERS:
        return "waking the controllers...";
    case LoadingStep::READY:
        break;
    }
    return "ready";
}

// Runs the GL thread's next step once the textures are made (one step a frame), and moves on when the threads finish;
// returns null or what failed.
const char *AdvanceLoading(Loading &loading, Graphics &graphics, Splash &splash, Uint64 now)
{
    int uploads = CountGraphicsWork();
    if (uploads != loading.uploads) {
        loading.uploads = uploads;
        loading.lastUpload = now;
    }
    if (loading.controllersDone == 0 && IsLoadingTaskFinished(loading.controllerTask))
        loading.controllersDone = now;
    switch (loading.step) {
    case LoadingStep::TEXTURES:
        if (!IsLoadingTaskFinished(loading.textureTask))
            return nullptr;
        loading.texturesDone = now;
        if (!loading.texturesMade)
            return "The neon signs' font did not load.";
        loading.step = LoadingStep::PROGRAMS;
        return nullptr;
    case LoadingStep::PROGRAMS: {
        Uint64 start = SDL_GetTicksNS();
        if (!LoadPrograms(graphics.programs))
            return "A vertex program did not assemble (the debug output says which).";
        loading.programsNanoseconds = SDL_GetTicksNS() - start;
        loading.step = LoadingStep::SCENE;
        return nullptr;
    }
    case LoadingStep::SCENE: {
        // The scene holds the GL thread for a few frames: a glitch on the frame before makes the pause part of it.
        if (!loading.sceneGlitched) {
            GlitchSplash(splash);
            loading.sceneGlitched = true;
            return nullptr;
        }
        Uint64 start = SDL_GetTicksNS();
        CreateScene(graphics.scene);
        loading.sceneNanoseconds = SDL_GetTicksNS() - start;
        loading.step = LoadingStep::PASSES;
        return nullptr;
    }
    case LoadingStep::PASSES:
        if (!CreatePasses(graphics.passes, graphics.reduced))
            return "A framebuffer object of the shadows or the reflection is not complete.";
        loading.step = LoadingStep::RENDERER;
        return nullptr;
    case LoadingStep::RENDERER:
        SetUpRenderer();
        loading.step = LoadingStep::CONTROLLERS;
        return nullptr;
    case LoadingStep::CONTROLLERS:
        if (loading.controllersDone != 0)
            loading.step = LoadingStep::READY;
        return nullptr;
    case LoadingStep::READY:
        break;
    }
    return nullptr;
}

// The music comes in over the tubes' first seconds: its share of the set volume, seconds after their ignition.
float MusicFadeIn(float ignitionSeconds)
{
    float rise = std::clamp((ignitionSeconds - 0.8f) / 3.2f, 0.0f, 1.0f);
    return rise * rise * (3.0f - 2.0f * rise);
}

// Draws a frame of the splash alone (the alley is not there yet) and shows it.
void ShowSplashFrame(const Graphics &graphics, const Splash &splash)
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    DrawSplash(splash, graphics.hud);
    SDL_GL_SwapWindow(graphics.window);
}

double MillisecondsSince(Uint64 start, Uint64 now)
{
    return static_cast<double>(now - start) / 1e6;
}

// Makes the alley behind the splash: the textures on a loading thread, the controllers' USB start-up on another (it
// waits for the hubs to settle, up to 1.5 s; no events are read meanwhile, as SDL's joysticks are not ready), then the
// vertex programs, the scene and the renderer's state on the GL thread, one step a frame, with the splash drawn at
// every frame and the music coming in. Returns once the alley is ready and the splash has had its time, its fade
// begun, or with what failed.
const char *LoadAlley(Graphics &graphics, Splash &splash, const Settings &settings, Uint64 mainStart, Uint64 splashShown)
{
    Loading loading{};
    StartLoadingTask(loading.controllerTask, [] {
        if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
            std::printf("neon_alley: no controllers: %s\n", SDL_GetError());
    });
    StartLoadingTask(loading.textureTask, [&loading, &graphics] {
        // A failed allocation here would end the title (an exception cannot leave a thread): it fails the loading.
        try {
            loading.texturesMade = CreateTextures(graphics.textures);
        } catch (const std::bad_alloc &) {
            std::printf("neon_alley: the memory ran out making the textures\n");
            loading.texturesMade = false;
        }
    });
    Uint64 start = SDL_GetTicksNS();
    loading.lastUpload = start;
    loading.status = DescribeLoadingStep(loading);
    loading.statusSince = start;
    Uint64 ready = 0;
    Uint64 previous = start;
    Uint64 lastShown = splashShown;
    const char *failure = nullptr;
    // Each step's start goes to the log, so a start that stops shows where.
    LoadingStep loggedStep = loading.step;
    std::printf("neon_alley: loading step %s at %.0f ms\n", LOADING_STEP_NAMES[static_cast<int>(loggedStep)], MillisecondsSince(mainStart, start));
    for (;;) {
        ServiceGraphicsWork();
        Uint64 now = SDL_GetTicksNS();
        failure = AdvanceLoading(loading, graphics, splash, now);
        if (failure != nullptr)
            break;
        if (loading.step != loggedStep) {
            loggedStep = loading.step;
            std::printf("neon_alley: loading step %s at %.0f ms\n", LOADING_STEP_NAMES[static_cast<int>(loggedStep)], MillisecondsSince(mainStart, now));
        }
        if (loading.step == LoadingStep::READY && ready == 0)
            ready = now;
        const char *status = DescribeLoadingStep(loading);
        if (status != loading.status && static_cast<float>(now - loading.statusSince) / 1e9f >= STATUS_LEAST_SECONDS) {
            loading.status = status;
            loading.statusSince = now;
        }
        float progress = MeasureProgress(loading, now);
        UpdateSplash(splash, static_cast<float>(now - previous) / 1e9f, progress, loading.status);
        SetMusicVolume(settings.music * MusicFadeIn(splash.ignitionSeconds));
        SetRainLevel(settings.rain * (0.35f + 0.65f * progress));
        UpdateSound(static_cast<float>(now - previous) / 1e9f);
        ShowSplashFrame(graphics, splash);
        Uint64 shown = SDL_GetTicksNS();
        loading.frames++;
        loading.longestFrame = std::max(loading.longestFrame, shown - lastShown);
        if (shown - lastShown > 20 * SDL_NS_PER_MS)
            loading.slowFrames++;
        previous = now;
        lastShown = shown;
        ServiceGraphicsWork();
        bool longEnough = static_cast<float>(shown - splashShown) / 1e9f >= SPLASH_LEAST_SECONDS && splash.ignitionSeconds >= IGNITION_LEAST_SECONDS;
        if (ready != 0 && IsSplashLit(splash) && longEnough && splash.progress >= 1.0f)
            break;
    }
    JoinLoadingTask(loading.textureTask);
    JoinLoadingTask(loading.controllerTask);
    if (failure != nullptr)
        return failure;
    StartSplashFade(splash);
    Uint64 fade = SDL_GetTicksNS();
    std::printf("neon_alley: splash shown at %.0f ms, ready at %.0f ms\n", MillisecondsSince(mainStart, splashShown), MillisecondsSince(mainStart, ready));
    std::printf("neon_alley: loading: textures %.0f ms (%d uploads), controllers %.0f ms, programs %.1f ms, scene %.1f ms; fade at %.0f ms; "
                "splash frames %d, longest %.1f ms, %d over 20 ms\n",
                MillisecondsSince(start, loading.texturesDone), loading.uploads, MillisecondsSince(start, loading.controllersDone),
                static_cast<double>(loading.programsNanoseconds) / 1e6, static_cast<double>(loading.sceneNanoseconds) / 1e6,
                MillisecondsSince(mainStart, fade), loading.frames, static_cast<double>(loading.longestFrame) / 1e6, loading.slowFrames);
    return nullptr;
}

// --- The pad

void ShowToast(const char *text)
{
    SDL_SetHint("XODK_TOAST", text);
}

// What the pad's buttons and the menu asked for this frame.
struct Requests {
    bool quit;
    int modeStep;  // A: one feature step forward (+1), X: one back (-1)
    bool togglePause;
    bool lightning;
    bool settingsChanged;
    bool videoChanged;
    bool benchmark;  // run the GPU benchmark
};

// The pad: the gamepad in use.
struct Controls {
    SDL_Gamepad *gamepad;
};

void HandleMenuButton(SDL_Window *window, Menu &menu, Settings &settings, Controls &controls, Requests &requests, int button)
{
    MenuAction action = PressMenuButton(menu, settings, button);
    if (action == MenuAction::CHANGED) {
        requests.settingsChanged = true;
    } else if (action == MenuAction::VIDEO_CHANGED) {
        requests.videoChanged = true;
    } else if (action == MenuAction::BENCHMARK) {
        menu.open = false;
        static_cast<void>(SaveSettings(settings));
        requests.benchmark = true;
    } else if (action == MenuAction::CLOSED) {
        static_cast<void>(SaveSettings(settings));
    }
}

void HandleButton(SDL_Window *window, Menu &menu, Settings &settings, Controls &controls, Requests &requests, int button)
{
    if (menu.open) {
        HandleMenuButton(window, menu, settings, controls, requests, button);
        return;
    }
    if (button == SDL_GAMEPAD_BUTTON_SOUTH)
        requests.modeStep = 1;
    else if (button == SDL_GAMEPAD_BUTTON_WEST)
        requests.modeStep = -1;
    else if (button == SDL_GAMEPAD_BUTTON_EAST)
        requests.togglePause = true;
    else if (button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT)
        requests.lightning = true;
    else if (button == SDL_GAMEPAD_BUTTON_START)
        menu.open = true;
    else if (button == SDL_GAMEPAD_BUTTON_BACK)
        requests.quit = true;
}

Requests ReadEvents(SDL_Window *window, Menu &menu, Settings &settings, Controls &controls)
{
    Requests requests{};
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            requests.quit = true;
        } else if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
            if (controls.gamepad == nullptr)
                controls.gamepad = SDL_OpenGamepad(event.gdevice.which);
        } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
            if (controls.gamepad != nullptr && SDL_GetGamepadID(controls.gamepad) == event.gdevice.which) {
                SDL_CloseGamepad(controls.gamepad);
                controls.gamepad = nullptr;
            }
        } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            HandleButton(window, menu, settings, controls, requests, event.gbutton.button);
        }
    }
    return requests;
}

// --- The finale sign's sound

// Sends the sign's sounds to the synthesiser, and where the sign is heard from: louder near it, panned to its side.
void PlaySignSounds(const FinaleSign &finale, const SignSounds &sounds, const Camera &camera)
{
    if (sounds.clunk)
        PlayIgnitionClunk();
    if (sounds.pop)
        PlayPop();
    for (int crackle = 0; crackle < std::min(sounds.crackles, 3); crackle++)
        PlayCrackle(sounds.crackleStrength);
    SetSignHum(finale.state == SignState::DARK ? 0.0f : finale.average);
    Vector3 toSign = FINALE_PLACEMENT.center - camera.position;
    float distance = xodk::math::Length(toSign);
    float closeness = distance / 8.0f;
    float pan = distance > 0.01f ? xodk::math::Dot(toSign / distance, CameraRight(camera)) : 0.0f;
    SetSignPlace(1.0f / (1.0f + closeness * closeness), pan);
}

// --- Telemetry

// The frames of the second being measured, and the last second's figures for the HUD.
struct Telemetry {
    Uint64 secondStart;
    int frames;
    int draws;
    int framesPerSecond;
    double milliseconds;
    Uint64 renderNanoseconds;  // the processor's time in RenderFrame this second (a wait on the GPU shows here)
    PassTimes passTimes;       // this second's, with the options' GPU timing
};

// The passes' GPU times averaged over frames: "shadow maps 0.52, reflection 0.10, ..., sum 21.40" (milliseconds).
std::string DescribePassTimes(const PassTimes &times, int frames)
{
    std::string text;
    uint64_t sum = 0;
    for (int pass = 0; pass < FRAME_PASSES; pass++) {
        char part[48];
        std::snprintf(part, sizeof(part), "%s %.2f, ", NameFramePass(static_cast<FramePass>(pass)),
                      static_cast<double>(times[static_cast<size_t>(pass)]) / 1e6 / frames);
        text += part;
        sum += times[static_cast<size_t>(pass)];
    }
    char total[32];
    std::snprintf(total, sizeof(total), "sum %.2f", static_cast<double>(sum) / 1e6 / frames);
    return text + total;
}

void CountFrame(Telemetry &telemetry, int draws, const FrameState &frame, const Settings &settings, const FinaleSign &finale, const Passes &passes)
{
    telemetry.frames++;
    telemetry.draws = draws;
    Uint64 now = SDL_GetTicksNS();
    Uint64 elapsed = now - telemetry.secondStart;
    if (elapsed < SDL_NS_PER_SECOND)
        return;
    telemetry.milliseconds = static_cast<double>(elapsed) / 1e6 / telemetry.frames;
    telemetry.framesPerSecond = static_cast<int>(static_cast<double>(telemetry.frames) * 1e9 / static_cast<double>(elapsed) + 0.5);
    EffectsLevels levels = TakeEffectsLevels();
    double renderMilliseconds = static_cast<double>(telemetry.renderNanoseconds) / 1e6 / telemetry.frames;
    telemetry.renderNanoseconds = 0;
    // The benchmark's timed frames add to its own times, not these.
    if (settings.gpuTiming && telemetry.passTimes[static_cast<size_t>(FramePass::SURFACES)] > 0)
        std::printf("neon_alley: gpu ms: %s\n", DescribePassTimes(telemetry.passTimes, telemetry.frames).c_str());
    telemetry.passTimes = {};
    std::printf("neon_alley: fps %d, frame ms %.1f, render ms %.2f, draws %d, mode %d, combiner stages %d, mist %d, steam %d, lightning %d, "
                "shadows %d, reflection %d, halos %d, halo occlusion %d, sign %d, audio mixes %d, effects rms %.3f peak %.3f, GL error 0x%04X\n",
                telemetry.framesPerSecond, telemetry.milliseconds, renderMilliseconds, telemetry.draws, static_cast<int>(frame.mode),
                CombinerStagesOf(frame.mode),
                settings.mist ? 1 : 0, settings.steam ? 1 : 0, settings.lightning ? 1 : 0, settings.shadows ? 1 : 0, settings.reflection ? 1 : 0,
                settings.halos ? 1 : 0, settings.haloOcclusion ? 1 : 0, static_cast<int>(finale.state), CountMixes(),
                static_cast<double>(levels.rms), static_cast<double>(levels.peak), glGetError());
    // Each halo's last occlusion counts: its proxy's pixels (or samples) that passed the depth test, of all of them.
    if (settings.halos && settings.haloOcclusion) {
        constexpr const char *HALO_NAMES[HALO_LIGHTS] = {"lamp", "NV2A sign", "finale sign"};
        for (int light = 0; light < HALO_LIGHTS; light++) {
            std::printf("neon_alley: halo %s: visible %u of %u (shown at %.0f%%)\n", HALO_NAMES[light], passes.seen[light], passes.open[light],
                        static_cast<double>(passes.visibility[light]) * 100.0);
        }
    }
    telemetry.secondStart = now;
    telemetry.frames = 0;
}

// The telemetry over the frame's top left corner.
void DrawTelemetry(const Hud &hud, const Telemetry &telemetry, const Graphics &graphics, const FrameState &frame)
{
    char lines[3][96];
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    std::snprintf(lines[0], sizeof(lines[0]), "%d fps   %.1f ms   %d draws   %d combiner stages   %dx MSAA", telemetry.framesPerSecond,
                  telemetry.milliseconds, telemetry.draws, CombinerStagesOf(frame.mode), samples > 1 ? samples : 1);
    std::snprintf(lines[1], sizeof(lines[1]), "%d x %d   framebuffers %.1f MB   textures %.1f MB", graphics.size.x, graphics.size.y,
                  static_cast<double>(xodk::graphics::gpu::GetFramebufferBytes()) / 1048576.0, static_cast<double>(graphics.textures.bytes) / 1048576.0);
    xodk::graphics::gpu::MemoryStatistics memory = xodk::graphics::gpu::GetMemoryStatistics();
    std::snprintf(lines[2], sizeof(lines[2]), "GPU heap %.1f MB used, largest free %.1f MB", static_cast<double>(memory.usedBytes) / 1048576.0,
                  static_cast<double>(memory.largestFreeBlock) / 1048576.0);
    constexpr float SCALE = 0.62f;
    float line = static_cast<float>(hud.lineHeight) * SCALE;
    float margin = static_cast<float>(hud.screenHeight) * 0.05f;
    float width = 0.0f;
    for (const char *text : lines)
        width = std::max(width, MeasureText(hud, text, SCALE));
    DrawPanel(margin - 6.0f, margin - 4.0f, width + 12.0f, line * 3.0f + 8.0f, Vector3{0.0f, 0.0f, 0.0f}, 0.35f);
    for (int index = 0; index < 3; index++)
        DrawText(hud, margin, margin + line * static_cast<float>(index), lines[index], Vector3{0.6f, 1.0f, 0.8f}, SCALE);
}

// Sends the options to the sound and the frame.
void ApplySettings(const Settings &settings, FrameState &frame)
{
    frame.mode = settings.renderMode;
    frame.mist = settings.mist;
    frame.fog = settings.fog;
    frame.trilinear = false;
    frame.timePasses = settings.gpuTiming;
    frame.steam = settings.steam;
    frame.shadows = settings.shadows;
    frame.reflection = settings.reflection;
    frame.halos = settings.halos;
    frame.haloOcclusion = settings.haloOcclusion;
    frame.rain = settings.rain;
    frame.shadowStrength = settings.shadowStrength;
    // The multisampled buffers' reduction: the box (each pixel its own 4 samples) or the 3x3 gaussian.
    glHint(GL_MULTISAMPLE_FILTER_HINT_NV, settings.msaaGaussian ? GL_NICEST : GL_FASTEST);
    SetMusicVolume(settings.music);
    SetEffectsVolume(settings.effects);
    // The rain is heard softly until it falls (the lightning and rain step).
    SetRainLevel(settings.rain * (HasFeature(settings.renderMode, BreakdownMode::WEATHER) ? 1.0f : 0.3f));
}

// --- The GPU benchmark

// Each case is a step of the breakdown, or the full beauty with one thing off (the options as they are otherwise). It
// settles for BENCHMARK_SETTLE, measures BENCHMARK_MEASURE of frames as they are (frame and render times), then
// BENCHMARK_MEASURE with each pass timed (FrameState::timePasses), and logs a line. The camera stays where it is (the
// pad still flies it: leave it alone) and no lightning strikes.
enum class BenchmarkCut : uint8_t { NONE, TRILINEAR, REFLECTION, SHADOWS, HALOS, HALO_OCCLUSION, STEAM, MIST };

struct BenchmarkCase {
    const char *name;
    BreakdownMode mode;
    BenchmarkCut cut;
};

constexpr BenchmarkCase BENCHMARK_CASES[] = {
    {"wireframe", BreakdownMode::WIREFRAME, BenchmarkCut::NONE},
    {"plain textures", BreakdownMode::TEXTURED, BenchmarkCut::NONE},
    {"+ bump, 8 stages", BreakdownMode::BUMP, BenchmarkCut::NONE},
    {"+ shadows", BreakdownMode::SHADOWS, BenchmarkCut::NONE},
    {"+ puddles", BreakdownMode::WET, BenchmarkCut::NONE},
    {"+ halos", BreakdownMode::HALOS, BenchmarkCut::NONE},
    {"+ mist, steam", BreakdownMode::ATMOSPHERE, BenchmarkCut::NONE},
    {"+ lightning, rain", BreakdownMode::WEATHER, BenchmarkCut::NONE},
    {"full beauty", BreakdownMode::BEAUTY, BenchmarkCut::NONE},
    {"full beauty, trilinear mipmaps", BreakdownMode::BEAUTY, BenchmarkCut::TRILINEAR},
    {"full beauty, no puddles", BreakdownMode::BEAUTY, BenchmarkCut::REFLECTION},
    {"full beauty, no shadows", BreakdownMode::BEAUTY, BenchmarkCut::SHADOWS},
    {"full beauty, no halos", BreakdownMode::BEAUTY, BenchmarkCut::HALOS},
    {"full beauty, no halo occlusion", BreakdownMode::BEAUTY, BenchmarkCut::HALO_OCCLUSION},
    {"full beauty, no steam", BreakdownMode::BEAUTY, BenchmarkCut::STEAM},
    {"full beauty, no mist", BreakdownMode::BEAUTY, BenchmarkCut::MIST},
};
constexpr int BENCHMARK_CASE_COUNT = static_cast<int>(std::size(BENCHMARK_CASES));

constexpr Uint64 BENCHMARK_SETTLE = SDL_NS_PER_SECOND;
constexpr Uint64 BENCHMARK_MEASURE = 2 * SDL_NS_PER_SECOND;
constexpr Uint64 BENCHMARK_DELAY = 3 * SDL_NS_PER_SECOND;
#ifdef NEON_ALLEY_BENCHMARK_AT_START
constexpr bool BENCHMARK_AT_START = true;
#else
constexpr bool BENCHMARK_AT_START = false;
#endif

struct Benchmark {
    bool running;
    int index;
    Uint64 caseStart;
    Uint64 previousFrame;
    Uint64 frameNanoseconds;   // the untimed frames', swap to swap
    Uint64 renderNanoseconds;  // their processor time in RenderFrame
    int frames;
    int timedFrames;
    PassTimes times;           // the timed frames'
};

void StartBenchmarkCase(Benchmark &benchmark, const Settings &settings, FrameState &frame, Uint64 now)
{
    ApplySettings(settings, frame);
    const BenchmarkCase &test = BENCHMARK_CASES[benchmark.index];
    frame.mode = test.mode;
    frame.timePasses = false;
    switch (test.cut) {
    case BenchmarkCut::NONE:
        break;
    case BenchmarkCut::TRILINEAR:
        frame.trilinear = true;
        break;
    case BenchmarkCut::REFLECTION:
        frame.reflection = false;
        break;
    case BenchmarkCut::SHADOWS:
        frame.shadows = false;
        break;
    case BenchmarkCut::HALOS:
        frame.halos = false;
        break;
    case BenchmarkCut::HALO_OCCLUSION:
        frame.haloOcclusion = false;
        break;
    case BenchmarkCut::STEAM:
        frame.steam = false;
        break;
    case BenchmarkCut::MIST:
        frame.mist = false;
        break;
    }
    benchmark.caseStart = now;
    benchmark.previousFrame = now;
    benchmark.frameNanoseconds = 0;
    benchmark.renderNanoseconds = 0;
    benchmark.frames = 0;
    benchmark.timedFrames = 0;
    benchmark.times = {};
    std::string toast = "Benchmark " + std::to_string(benchmark.index + 1) + "/" + std::to_string(BENCHMARK_CASE_COUNT) + ": " + test.name;
    ShowToast(toast.c_str());
}

void StartBenchmark(Benchmark &benchmark, const Settings &settings, FrameState &frame, SDL_Point size, Uint64 now)
{
    benchmark = {};
    benchmark.running = true;
    std::printf("neon_alley: benchmark: %d cases at %d x %d, camera at (%.1f, %.1f, %.1f)\n", BENCHMARK_CASE_COUNT, size.x, size.y,
                static_cast<double>(frame.camera.position.x),
                static_cast<double>(frame.camera.position.y), static_cast<double>(frame.camera.position.z));
    StartBenchmarkCase(benchmark, settings, frame, now);
}

// Before each frame: moves to the case's timed half, or logs the case and starts the next (or ends).
void StepBenchmark(Benchmark &benchmark, const Settings &settings, FrameState &frame, Uint64 now)
{
    if (!benchmark.running)
        return;
    Uint64 elapsed = now - benchmark.caseStart;
    if (elapsed < BENCHMARK_SETTLE + 2 * BENCHMARK_MEASURE) {
        frame.timePasses = elapsed >= BENCHMARK_SETTLE + BENCHMARK_MEASURE;
        return;
    }
    int frames = std::max(benchmark.frames, 1);
    std::printf("neon_alley: benchmark %d %s: frame ms %.2f, render ms %.2f; gpu ms: %s\n", benchmark.index + 1,
                BENCHMARK_CASES[benchmark.index].name, static_cast<double>(benchmark.frameNanoseconds) / 1e6 / frames,
                static_cast<double>(benchmark.renderNanoseconds) / 1e6 / frames,
                DescribePassTimes(benchmark.times, std::max(benchmark.timedFrames, 1)).c_str());
    benchmark.index++;
    if (benchmark.index < BENCHMARK_CASE_COUNT) {
        StartBenchmarkCase(benchmark, settings, frame, now);
        return;
    }
    benchmark.running = false;
    ApplySettings(settings, frame);
    std::printf("neon_alley: benchmark done\n");
    ShowToast("Benchmark done: the results are in the log");
}

// After each frame: its time (swap to swap) and processor time go to the case's untimed half; timed frames are counted.
void CountBenchmarkFrame(Benchmark &benchmark, Uint64 now, Uint64 renderNanoseconds, bool timed)
{
    if (!benchmark.running)
        return;
    Uint64 since = now - benchmark.previousFrame;
    benchmark.previousFrame = now;
    if (now - benchmark.caseStart < BENCHMARK_SETTLE)
        return;
    if (timed) {
        benchmark.timedFrames++;
        return;
    }
    benchmark.frameNanoseconds += since;
    benchmark.renderNanoseconds += renderNanoseconds;
    benchmark.frames++;
}

}  // namespace

int main()
{
    Uint64 mainStart = SDL_GetTicksNS();
    // BLACK is the title's, not the on-screen keyboard's toggle: the demo takes no typed input.
    SDL_SetHint("XODK_KEYBOARD_TOGGLE_BUTTON", "none");
    // The controllers start behind the splash (LoadAlley): their USB start-up waits up to 1.5 s for the hubs.
    if (!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init())
        ShowStartupError(SDL_GetError());
    Menu menu{};
    FindOfferedModes(menu);
    Settings settings;
    if (!menu.offered[static_cast<int>(VideoChoice::HIGH_720P)])
        settings.video = VideoChoice::STANDARD_480P;
    if (LoadSettings(settings))
        std::printf("neon_alley: options loaded\n");
    if (!menu.offered[static_cast<int>(settings.video)])
        settings.video = menu.offered[static_cast<int>(VideoChoice::HIGH_720P)] ? VideoChoice::HIGH_720P : VideoChoice::STANDARD_480P;

    SetColorDepth(settings.sixteenBitColor);

    // The splash first, from the window, the HUD's font and a few small textures; then the sound, the tubes' ignition
    // and, behind the splash, the rest of the alley.
    // A saved mode that does not fit (1080i, out of memory) falls back to 720p, then 480p, and the setting is fixed.
    Graphics graphics{};
    // Static: the splash's rain and ripples are larger than a thread's stack should carry.
    static Splash splash{};
    const VideoChoice tries[3] = {settings.video, VideoChoice::HIGH_720P, VideoChoice::STANDARD_480P};
    const char *failure = "No video mode could be opened.";
    VideoChoice opened = settings.video;
    bool sound = false;
    bool soundStarted = false;
    Uint64 splashShown = 0;
    bool tried[VIDEO_CHOICES] = {};
    for (VideoChoice attempt : tries) {
        if (!menu.offered[static_cast<int>(attempt)] || tried[static_cast<int>(attempt)])
            continue;
        tried[static_cast<int>(attempt)] = true;
        try {
            failure = OpenWindow(graphics, attempt);
            if (failure == nullptr && !CreateHud(graphics.hud, graphics.size.x, graphics.size.y))
                failure = "The HUD's font did not load.";
            if (failure == nullptr && !CreateSplash(splash, graphics.size.x, graphics.size.y))
                failure = "The splash's font did not load.";
            if (failure == nullptr) {
                UpdateSplash(splash, 0.0f, 0.0f, "starting...");
                ShowSplashFrame(graphics, splash);
                if (splashShown == 0)
                    splashShown = SDL_GetTicksNS();
                if (!soundStarted) {
                    SetMusicVolume(0.0f);
                    sound = StartSound(MusicPath().c_str());
                    soundStarted = true;
                    SetEffectsVolume(settings.effects);
                    SetRainLevel(settings.rain * 0.35f);
                }
                IgniteSplash(splash);
                failure = LoadAlley(graphics, splash, settings, mainStart, splashShown);
                if (failure == nullptr && glGetError() == GL_OUT_OF_MEMORY)
                    failure = "The GPU's memory ran out.";
            }
        } catch (const std::bad_alloc &) {
            failure = "The memory ran out.";
        }
        if (failure == nullptr) {
            opened = attempt;
            break;
        }
        std::printf("neon_alley: %s: %s\n", DescribeVideoChoice(attempt), failure);
        DestroySplash(splash);
        CloseGraphics(graphics);
    }
    if (failure != nullptr)
        ShowStartupError(failure);
    PrintGraphics(graphics);
    if (!OpenMenuWidgets())
        std::printf("neon_alley: the options menu's widgets did not open\n");
    std::string startToast = "Wireframe. A: next feature   X: back   START: options";
    if (opened != settings.video) {
        startToast = std::string(DescribeVideoChoice(settings.video)) + " needs too much memory: using " + DescribeVideoChoice(opened);
        settings.video = opened;
        static_cast<void>(SaveSettings(settings));
    }
    bool splashShowing = true;

    Controls controls{nullptr};
    FrameState frame{};
    frame.mode = settings.renderMode;
    frame.camera = MakeStartCamera();
    frame.width = graphics.size.x;
    frame.height = graphics.size.y;
    frame.aspectRatio = static_cast<float>(graphics.size.x) / static_cast<float>(graphics.size.y);
    ApplySettings(settings, frame);
    // Static: the puffs and sparks are larger than a thread's stack should carry.
    static Atmosphere atmosphere{};
    StartAtmosphere(atmosphere);
    static FinaleSign finale{};
    StartFinaleSign(finale, graphics.textures.finaleLetters);
    bool paused = false;
    // Without its file the music is the only sound lost; the toast says why.
    if (!GetMusicError().empty())
        startToast = "Music: " + GetMusicError();
    ShowToast(startToast.c_str());
    Telemetry telemetry{SDL_GetTicksNS(), 0, 0, 0, 0.0, 0, {}};
    Benchmark benchmark{};
    // A build with NEON_ALLEY_BENCHMARK=yes runs the benchmark BENCHMARK_DELAY after the splash, unattended.
    Uint64 benchmarkDue = 0;
    Uint64 previousFrame = SDL_GetTicksNS();
    try {
        for (;;) {
            VideoChoice videoBefore = settings.video;
            Requests requests = ReadEvents(graphics.window, menu, settings, controls);
            if (requests.quit)
                break;
            if (requests.modeStep != 0) {
                int mode = (static_cast<int>(settings.renderMode) + requests.modeStep + BREAKDOWN_MODE_COUNT) % BREAKDOWN_MODE_COUNT;
                settings.renderMode = static_cast<BreakdownMode>(mode);
                requests.settingsChanged = true;
                ShowToast(DescribeBreakdownMode(settings.renderMode));
            }
            if (requests.settingsChanged)
                ApplySettings(settings, frame);
            if (requests.videoChanged) {
                // The splash's textures are the old context's.
                if (splashShowing) {
                    DestroySplash(splash);
                    splashShowing = false;
                }
                ShowSwitching(graphics, settings.video);
                // The widgets' GPU memory and state are the old context's.
                xodk::ui::Close();
                SetColorDepth(settings.sixteenBitColor);
                VideoChoice asked = settings.video;
                if (!SwitchVideoMode(graphics, settings.video, videoBefore))
                    ShowStartupError("No video mode could be opened again.");
                if (!OpenMenuWidgets())
                    std::printf("neon_alley: the options menu's widgets did not open\n");
                std::string result = std::string("Video: ") + DescribeVideoChoice(settings.video) + (settings.sixteenBitColor ? ", 16-bit" : ", 32-bit");
                if (settings.video != asked)
                    result = std::string(DescribeVideoChoice(asked)) + " needs too much memory: using " + DescribeVideoChoice(settings.video);
                ShowToast(result.c_str());
                static_cast<void>(SaveSettings(settings));
                frame.width = graphics.size.x;
                frame.height = graphics.size.y;
                frame.aspectRatio = static_cast<float>(graphics.size.x) / static_cast<float>(graphics.size.y);
                // The new context starts with the GL's defaults (the MSAA filter's hint among them).
                ApplySettings(settings, frame);
                previousFrame = SDL_GetTicksNS();
            }
            if (requests.togglePause) {
                paused = !paused;
                ShowToast(paused ? "Paused" : "Resumed");
            }
            if (requests.lightning)
                StrikeLightning(atmosphere, frame.animationSeconds);
            Uint64 now = SDL_GetTicksNS();
            if (requests.benchmark || (benchmarkDue != 0 && now >= benchmarkDue)) {
                benchmarkDue = 0;
                StartBenchmark(benchmark, settings, frame, graphics.size, now);
            }
            StepBenchmark(benchmark, settings, frame, now);
            float seconds = static_cast<float>(now - previousFrame) / 1e9f;
            previousFrame = now;
            FlyCamera(frame.camera, controls.gamepad, seconds, settings.invertLook);
            if (IsFinaleSignInView(frame.camera, frame.aspectRatio))
                IgniteFinaleSign(finale);
            if (!paused) {
                frame.animationSeconds += seconds;
                if (!settings.lightning || !HasFeature(frame.mode, BreakdownMode::WEATHER) || benchmark.running)
                    atmosphere.lightning.nextStrike = frame.animationSeconds + 10.0f;
                AirLights lights{ComputeLamp(frame.animationSeconds).bulb, finale.average, frame.camera.position, CameraForward(frame.camera), settings.rain};
                AirEvents air = UpdateAtmosphere(atmosphere, seconds, frame.animationSeconds, lights);
                if (air.strobe == 1)
                    PlayThunder(air.strength);
                else if (air.strobe > 1)
                    PlayThunderCrack(air.strength);
                PlaySignSounds(finale, UpdateFinaleSign(finale, seconds), frame.camera);
            }
            // The splash fading over the first frames: after the finale's sounds, so its own hum wins while it lasts.
            if (splashShowing) {
                UpdateSplash(splash, seconds, 1.0f, "ready");
                SetMusicVolume(settings.music * MusicFadeIn(splash.ignitionSeconds));
            }
            int thunderOffset = TakeThunderOffset();
            if (thunderOffset >= 0)
                std::printf("neon_alley: lightning, thunder offset %d ms\n", thunderOffset);
            UpdateSound(seconds);
            frame.flash = atmosphere.flash;
            Uint64 renderStart = SDL_GetTicksNS();
            PassTimes &passTimes = benchmark.running ? benchmark.times : telemetry.passTimes;
            int draws = RenderFrame(graphics.scene, graphics.textures, graphics.programs, graphics.passes, atmosphere, finale, frame, passTimes);
            Uint64 renderNanoseconds = SDL_GetTicksNS() - renderStart;
            telemetry.renderNanoseconds += renderNanoseconds;
            frame.frameNumber++;
            if (settings.shadowMapView)
                DrawShadowMapView(graphics.passes, graphics.size.x, graphics.size.y);
            if (settings.hud) {
                BeginOverlay(graphics.hud);
                DrawTelemetry(graphics.hud, telemetry, graphics, frame);
                EndOverlay();
            }
            if (splashShowing) {
                DrawSplash(splash, graphics.hud);
                if (IsSplashGone(splash)) {
                    DestroySplash(splash);
                    splashShowing = false;
                    SetMusicVolume(settings.music);
                    std::printf("neon_alley: splash gone at %.0f ms\n", MillisecondsSince(mainStart, SDL_GetTicksNS()));
                    if (BENCHMARK_AT_START)
                        benchmarkDue = SDL_GetTicksNS() + BENCHMARK_DELAY;
                }
            }
            // The options menu last, over everything, with XODK UI's widgets; nothing of them is drawn while it is shut.
            if (menu.open) {
                xodk::ui::BeginFrame();
                DrawMenu(menu, settings);
                xodk::ui::EndFrame();
            }
            SDL_GL_SwapWindow(graphics.window);
            CountBenchmarkFrame(benchmark, SDL_GetTicksNS(), renderNanoseconds, frame.timePasses);
            CountFrame(telemetry, draws, frame, settings, finale, graphics.passes);
        }

    } catch (const std::exception &error) {
        ShowError("stopped:", error.what());
    }
    if (sound)
        StopSound();
    if (controls.gamepad != nullptr)
        SDL_CloseGamepad(controls.gamepad);
    xodk::ui::Close();
    CloseGraphics(graphics);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
