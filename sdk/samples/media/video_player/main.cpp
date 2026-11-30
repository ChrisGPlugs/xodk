// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Video Player: plays the .mpg files in the title's clips folder (D:\clips) full screen with their sound, through
// xodk::media::video (MPEG-1 or MPEG-2 video, MP2 or MP3 sound, the picture converted to RGB on the GPU). The clips the
// build makes with ffmpeg are its own test patterns and tones: colour bars, a 720p test pattern, a Mandelbrot zoom with
// MP3 sound, a sync test that flashes and beeps once a second (the flash and the beep should come together), and in
// MPEG-2 interlaced colour bars and a 720p test pattern.
//
//     D-pad up and down   choose a clip
//     A                   play it
//     B                   stop playing
//     L and R triggers    back and forward 5 minutes while playing
//     D-pad left, right   back and forward 1 minute while playing
//     X                   letterbox, crop or stretch
//     Y                   sound on or off
//     START               end the title
//
// After each clip the screen shows how it played: the decode, upload and present times, the frames per second, the
// frames skipped and the picture's drift from the sound (the same lines go to the debug output). Each seek prints the
// new position to the debug output.

#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <xodk.hpp>
#include <string>
#include <thread>
#include <vector>

using namespace xodk;
namespace video = xodk::media::video;
using debug::screen::Print;

namespace {

constexpr const char *CLIP_FOLDER = "D:\\clips";

constexpr uint32_t TITLE_COLOR = 0x80C0FF;
constexpr uint32_t TEXT_COLOR = 0xFFFFFF;
constexpr uint32_t CHOSEN_COLOR = 0xFFE060;
constexpr uint32_t ERROR_COLOR = 0xFF6060;

constexpr const char *FIT_NAMES[] = {"letterbox", "crop", "stretch"};

// The seeks: the triggers' and the D-pad's steps, and how far a trigger is pulled (of 32767) to count as pressed.
constexpr double TRIGGER_SEEK_SECONDS = 5.0 * 60.0;
constexpr double DPAD_SEEK_SECONDS = 60.0;
constexpr int16_t TRIGGER_PRESSED = 16000;

// --- The pad

// The gamepad (the first one plugged in), and the buttons and triggers (left, right) pressed since the last look.
struct Pad {
    SDL_Gamepad *gamepad = nullptr;
    bool held[SDL_GAMEPAD_BUTTON_COUNT] = {};
    bool pressed[SDL_GAMEPAD_BUTTON_COUNT] = {};
    bool triggerHeld[2] = {};
    bool triggerPressed[2] = {};
};

// Reads SDL's events: opens a gamepad when one is plugged in, and notes the buttons pressed.
void ReadPad(Pad &pad)
{
    std::fill(std::begin(pad.pressed), std::end(pad.pressed), false);
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_GAMEPAD_ADDED && pad.gamepad == nullptr)
            pad.gamepad = SDL_OpenGamepad(event.gdevice.which);
        if (event.type == SDL_EVENT_GAMEPAD_REMOVED && pad.gamepad != nullptr && event.gdevice.which == SDL_GetGamepadID(pad.gamepad)) {
            SDL_CloseGamepad(pad.gamepad);
            pad.gamepad = nullptr;
        }
    }
    if (pad.gamepad == nullptr)
        return;
    for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; button++) {
        bool down = SDL_GetGamepadButton(pad.gamepad, static_cast<SDL_GamepadButton>(button));
        pad.pressed[button] = down && !pad.held[button];
        pad.held[button] = down;
    }
    // The triggers are axes: pulled past TRIGGER_PRESSED is down.
    const SDL_GamepadAxis triggers[2] = {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
    for (int trigger = 0; trigger < 2; trigger++) {
        bool down = SDL_GetGamepadAxis(pad.gamepad, triggers[trigger]) > TRIGGER_PRESSED;
        pad.triggerPressed[trigger] = down && !pad.triggerHeld[trigger];
        pad.triggerHeld[trigger] = down;
    }
}

// The time as hours, minutes and seconds.
std::string Clock(double seconds)
{
    const auto whole = static_cast<long>(seconds);
    char text[32];
    std::snprintf(text, sizeof(text), "%ld:%02ld:%02ld", whole / 3600, whole / 60 % 60, whole % 60);
    return text;
}

// Play's control callback: B stops the clip, the triggers and the D-pad seek.
video::PlayCommand ControlPlaying(const video::PlayPosition &position, void *context)
{
    auto *pad = static_cast<Pad *>(context);
    ReadPad(*pad);
    if (pad->pressed[SDL_GAMEPAD_BUTTON_EAST])
        return {video::PlayAction::STOP, 0.0};
    double step = 0.0;
    if (pad->triggerPressed[0])
        step = -TRIGGER_SEEK_SECONDS;
    else if (pad->triggerPressed[1])
        step = TRIGGER_SEEK_SECONDS;
    else if (pad->pressed[SDL_GAMEPAD_BUTTON_DPAD_LEFT])
        step = -DPAD_SEEK_SECONDS;
    else if (pad->pressed[SDL_GAMEPAD_BUTTON_DPAD_RIGHT])
        step = DPAD_SEEK_SECONDS;
    if (step == 0.0)
        return {};
    const double target = std::clamp(position.seconds + step, 0.0, position.durationSeconds);
    debug::output::Print("video_player: %s -> %s of %s\n", Clock(position.seconds).c_str(), Clock(target).c_str(), Clock(position.durationSeconds).c_str());
    return {video::PlayAction::SEEK_TO, target};
}

// --- The screen

struct Menu {
    std::vector<std::string> clips;
    size_t chosen = 0;
    video::Fit fit = video::Fit::LETTERBOX;
    bool sound = true;
    // What the last clip said: its result and how it played, or an error.
    std::vector<std::string> report;
    bool reportIsError = false;
};

std::vector<std::string> FindClips()
{
    std::vector<console::storage::DirectoryEntry> entries;
    std::vector<std::string> clips;
    if (console::storage::ListDirectory(CLIP_FOLDER, &entries) != console::storage::ListResult::SUCCESS)
        return clips;
    for (const console::storage::DirectoryEntry &entry : entries) {
        const std::string &name = entry.name;
        bool mpeg = name.size() > 4 && (name.ends_with(".mpg") || name.ends_with(".MPG") || name.ends_with(".mpeg"));
        if (!entry.isDirectory && mpeg)
            clips.push_back(name);
    }
    std::sort(clips.begin(), clips.end());
    return clips;
}

void Draw(const Menu &menu)
{
    debug::screen::Clear();
    debug::screen::SetTextColor(TITLE_COLOR);
    Print("XODK Video Player\n\n");
    debug::screen::SetTextColor(TEXT_COLOR);
    if (menu.clips.empty()) {
        debug::screen::SetTextColor(ERROR_COLOR);
        Print("No .mpg files in %s.\nCopy some there and start again.\n", CLIP_FOLDER);
        debug::screen::SetTextColor(TEXT_COLOR);
    }
    for (size_t index = 0; index < menu.clips.size(); index++) {
        debug::screen::SetTextColor(index == menu.chosen ? CHOSEN_COLOR : TEXT_COLOR);
        Print("%s %s\n", index == menu.chosen ? ">" : " ", menu.clips[index].c_str());
    }
    debug::screen::SetTextColor(TEXT_COLOR);
    Print("\nA play  B stop  X fit: %s  Y sound: %s  START end\n\n", FIT_NAMES[static_cast<int>(menu.fit)], menu.sound ? "on" : "off");
    debug::screen::SetTextColor(menu.reportIsError ? ERROR_COLOR : TEXT_COLOR);
    for (const std::string &line : menu.report)
        Print("%s\n", line.c_str());
    debug::screen::SetTextColor(TEXT_COLOR);
}

std::string Line(const char *format, ...) __attribute__((format(printf, 1, 2)));

std::string Line(const char *format, ...)
{
    char text[160];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    return text;
}

// --- Playing

void PlayClip(Menu &menu, Pad &pad)
{
    menu.report.clear();
    menu.reportIsError = false;
    const std::string &name = menu.clips[menu.chosen];
    std::string path = std::string(CLIP_FOLDER) + "\\" + name;
    video::Video *clip = nullptr;
    video::OpenResult opened = video::Open(path.c_str(), &clip);
    if (opened != video::OpenResult::SUCCESS) {
        menu.report.push_back(Line("%s: %s", name.c_str(), video::DescribeOpenResult(opened)));
        menu.reportIsError = true;
        return;
    }
    video::Information information = video::GetInformation(*clip);
    video::PlayOptions options;
    options.fit = menu.fit;
    options.sound = menu.sound;
    options.control = ControlPlaying;
    options.context = &pad;
    video::PlayStatistics statistics;
    video::PlayResult played = video::Play(*clip, options, &statistics);
    video::Close(clip);
    graphics::gpu::ShowDebugScreen();

    menu.reportIsError = played != video::PlayResult::ENDED && played != video::PlayResult::STOPPED;
    menu.report.push_back(Line("%s: %s", name.c_str(), video::DescribePlayResult(played)));
    menu.report.push_back(Line("%s%s %lu x %lu, %.2f fps, %s %lu Hz", video::DescribeVideoCodec(information.videoCodec),
                               information.interlaced ? " interlaced" : "", static_cast<unsigned long>(information.width),
                               static_cast<unsigned long>(information.height), information.framesPerSecond, video::DescribeAudioCodec(information.audioCodec),
                               static_cast<unsigned long>(information.sampleRate)));
    menu.report.push_back(Line("%lu shown, %lu skipped of %lu, %.1f fps over %.1f s", static_cast<unsigned long>(statistics.framesShown),
                               static_cast<unsigned long>(statistics.framesSkipped), static_cast<unsigned long>(statistics.framesDecoded),
                               statistics.framesPerSecond, statistics.playedSeconds));
    menu.report.push_back(Line("decode %.1f ms (longest %.1f), upload %.1f ms, present %.1f ms", statistics.averageDecodeMilliseconds,
                               statistics.longestDecodeMilliseconds, statistics.averageUploadMilliseconds, statistics.averagePresentMilliseconds));
    menu.report.push_back(Line("sound %s, %lu gaps; drift %+.1f ms (first %+.1f, last %+.1f)", statistics.soundPlayed ? "played" : "off",
                               static_cast<unsigned long>(statistics.soundGaps), statistics.averageDriftMilliseconds,
                               statistics.firstMinuteDriftMilliseconds, statistics.lastMinuteDriftMilliseconds));
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    // The GPU runs for the whole title: the menu is on the debug screen between clips (gpu::ShowDebugScreen).
    graphics::gpu::InitializeResult started = graphics::gpu::Initialize();
    if (started != graphics::gpu::InitializeResult::SUCCESS) {
        Print("The GPU did not start: %s\n", graphics::gpu::DescribeInitializeResult(started));
        for (;;)
            std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    graphics::gpu::ShowDebugScreen();
    Menu menu;
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        menu.report.push_back(Line("No pad: SDL_Init failed: %s", SDL_GetError()));
        menu.reportIsError = true;
    }
    menu.clips = FindClips();
    Pad pad;
    Draw(menu);
    for (;;) {
        ReadPad(pad);
        bool changed = true;
        if (pad.pressed[SDL_GAMEPAD_BUTTON_START]) {
            break;
        } else if (pad.pressed[SDL_GAMEPAD_BUTTON_DPAD_UP] && !menu.clips.empty()) {
            menu.chosen = (menu.chosen + menu.clips.size() - 1) % menu.clips.size();
        } else if (pad.pressed[SDL_GAMEPAD_BUTTON_DPAD_DOWN] && !menu.clips.empty()) {
            menu.chosen = (menu.chosen + 1) % menu.clips.size();
        } else if (pad.pressed[SDL_GAMEPAD_BUTTON_WEST]) {
            menu.fit = static_cast<video::Fit>((static_cast<int>(menu.fit) + 1) % 3);
        } else if (pad.pressed[SDL_GAMEPAD_BUTTON_NORTH]) {
            menu.sound = !menu.sound;
        } else if (pad.pressed[SDL_GAMEPAD_BUTTON_SOUTH] && !menu.clips.empty()) {
            PlayClip(menu, pad);
        } else {
            changed = false;
        }
        if (changed)
            Draw(menu);
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    if (pad.gamepad != nullptr)
        SDL_CloseGamepad(pad.gamepad);
    SDL_Quit();
    graphics::gpu::Shutdown();
    return 0;
}
