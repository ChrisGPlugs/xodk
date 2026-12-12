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
// new position to the debug output. The menu is XODK UI's widgets (ui::Open), read with gamepad button events; their
// canvas closes while a clip plays (Play takes the GPU) and opens again after it.

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
#include <xodk.hpp>

using namespace xodk;
namespace video = xodk::media::video;
namespace gamepad = xodk::input::gamepad;
namespace ui = xodk::ui;
using gamepad::Button;

namespace {

constexpr const char *CLIP_FOLDER = "D:\\clips";

constexpr const char *FIT_NAMES[] = {"letterbox", "crop", "stretch"};

// The seeks: the triggers' and the D-pad's steps.
constexpr double TRIGGER_SEEK_SECONDS = 5.0 * 60.0;
constexpr double DPAD_SEEK_SECONDS = 60.0;

// The layout in logical units (ui::GetScreenArea): the margin, the clips' rows (at most this many shown, the list
// scrolls), and a line of text.
constexpr float MARGIN = 24;
constexpr float ROW_HEIGHT = 18;
constexpr int ROWS_SHOWN = 10;
constexpr float LINE_HEIGHT = 14;
constexpr float HINTS_FROM_BOTTOM = 32;

// The time as hours, minutes and seconds.
std::string Clock(double seconds)
{
    const auto whole = static_cast<long>(seconds);
    char text[32];
    std::snprintf(text, sizeof(text), "%ld:%02ld:%02ld", whole / 3600, whole / 60 % 60, whole % 60);
    return text;
}

// Play's control callback: B stops the clip, the triggers and the D-pad seek (a held D-pad's repeats do not).
video::PlayCommand ControlPlaying(const video::PlayPosition &position, void *)
{
    double step = 0.0;
    gamepad::ButtonEvent event;
    while (gamepad::NextButtonEvent(&event)) {
        if (!event.pressed || event.repeat)
            continue;
        if (event.button == Button::B)
            return {video::PlayAction::STOP, 0.0};
        if (event.button == Button::LEFT_TRIGGER)
            step = -TRIGGER_SEEK_SECONDS;
        else if (event.button == Button::RIGHT_TRIGGER)
            step = TRIGGER_SEEK_SECONDS;
        else if (event.button == Button::DPAD_LEFT)
            step = -DPAD_SEEK_SECONDS;
        else if (event.button == Button::DPAD_RIGHT)
            step = DPAD_SEEK_SECONDS;
    }
    if (step == 0.0)
        return {};
    const double target = std::clamp(position.seconds + step, 0.0, position.durationSeconds);
    debug::output::Print("video_player: %s -> %s of %s\n", Clock(position.seconds).c_str(), Clock(target).c_str(), Clock(position.durationSeconds).c_str());
    return {video::PlayAction::SEEK_TO, target};
}

// --- The screen

struct Menu {
    std::vector<std::string> clips;
    int chosen = 0;
    ui::ListState list;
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

// The heading, a panel with the clips, the fit and the sound, then the last clip's report, and the buttons.
void Draw(Menu &menu)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    ui::BeginFrame();
    ui::DrawText(MARGIN, 16, "XODK Video Player", theme.accentLight, 2);

    int count = static_cast<int>(menu.clips.size());
    float listHeight = ROW_HEIGHT * static_cast<float>(std::clamp(count, 2, ROWS_SHOWN));
    float reportHeight = LINE_HEIGHT * static_cast<float>(menu.report.size());
    ui::Panel panel = ui::DrawPanel(ui::Rect{MARGIN, 52, screen.w - 2 * MARGIN, listHeight + 56 + reportHeight});
    if (menu.clips.empty()) {
        ui::DrawTextAsWritten(panel.x, panel.y, std::string("No .mpg files in ") + CLIP_FOLDER + ".", theme.error);
        ui::DrawText(panel.x, panel.y + LINE_HEIGHT, "Copy some there and start again.", theme.error);
    } else {
        ui::ListView view = ui::BeginList(ui::Rect{panel.x, panel.y, panel.width, listHeight}, count, ROW_HEIGHT, menu.chosen, menu.list);
        for (int index = 0; index < count; index++) {
            if (!ui::IsRowVisible(view, index))
                continue;
            ui::Rect row = ui::ListRow(view, index);
            ui::DrawTextAsWritten(row.x + 16, row.y + 5, menu.clips[static_cast<size_t>(index)], index == menu.chosen ? theme.accentPale : theme.text);
        }
        ui::EndList(view);
    }
    panel.y += listHeight + 8;
    ui::DrawText(panel.x, panel.y + 5, "fit:", theme.text);
    float x = panel.x + 48;
    x += ui::DrawBadge(x, panel.y, FIT_NAMES[static_cast<int>(menu.fit)], theme.accent) + 32;
    ui::DrawText(x, panel.y + 5, "sound:", theme.text);
    ui::DrawSwitch(x + 64, panel.y, menu.sound);
    panel.y += 32;
    for (const std::string &line : menu.report) {
        ui::DrawTextAsWritten(panel.x, panel.y, line, menu.reportIsError ? theme.error : theme.text);
        panel.y += LINE_HEIGHT;
    }

    ui::DrawHints(MARGIN, screen.h - HINTS_FROM_BOTTOM,
                  {{ui::GamepadGlyph(Button::A), "PLAY"},
                   {ui::GamepadGlyph(Button::B), "STOP"},
                   {ui::GamepadGlyph(Button::X), "FIT"},
                   {ui::GamepadGlyph(Button::Y), "SOUND"},
                   {ui::GamepadGlyph(Button::START), "END"}});
    ui::EndFrame();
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

void PlayClip(Menu &menu)
{
    menu.report.clear();
    menu.reportIsError = false;
    const std::string &name = menu.clips[static_cast<size_t>(menu.chosen)];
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
    video::PlayStatistics statistics;
    // Play shares the GPU with the widgets' canvas and draws over the screen; the next frame draws the menu again.
    video::PlayResult played = video::Play(*clip, options, &statistics);
    video::Close(clip);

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
    // The menu's screen and the pads; Play shares the GPU with the widgets (the debug output says why it cannot open).
    if (!ui::Open())
        return 1;
    Menu menu;
    menu.clips = FindClips();
    int count = static_cast<int>(menu.clips.size());
    for (bool running = true; running;) {
        gamepad::ButtonEvent event;
        while (running && gamepad::NextButtonEvent(&event)) {
            if (!event.pressed)
                continue;
            ui::Direction direction = ui::GetDirection(event.button);
            if (event.button == Button::START) {
                running = false;
            } else if (direction == ui::Direction::UP && count > 0) {
                menu.chosen = (menu.chosen + count - 1) % count;
            } else if (direction == ui::Direction::DOWN && count > 0) {
                menu.chosen = (menu.chosen + 1) % count;
            } else if (event.button == Button::X) {
                menu.fit = static_cast<video::Fit>((static_cast<int>(menu.fit) + 1) % 3);
            } else if (event.button == Button::Y) {
                menu.sound = !menu.sound;
            } else if (event.button == Button::A && count > 0) {
                PlayClip(menu);
            }
        }
        Draw(menu);
    }
    ui::Close();
    return 0;
}
