// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Audio effects: the APU's DSP effects on a title's sound. Music streams through SDL_mixer (OGG Vorbis from the disc);
// four sound effects, synthesised at start-up, play on the APU's own voices and send to the I3DL2 reverb. Pick a reverb
// environment, an effect on the whole mix (the master chain) and the effects' reverb send, and hear the difference; the
// screen shows the DSP's load (its cycles a frame against its budget) and the speaker mode.
//
// A, B, X and Y play the effects; the D-pad up and down picks a row, left and right changes it; START changes the
// speaker mode (stereo, mono, surround; the console's setting at start-up); BACK ends the title. The screen is XODK UI's
// widgets (ui::Open) read with gamepad button events: SDL here only plays the music.
//
// The music: "Cyberpunk Moonlight Sonata" by Joth (CC0, https://opengameart.org/content/cyberpunk-moonlight-sonata).

#include <SDL3/SDL.h>
#include <SDL3/SDL_mixer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace apu = xodk::audio::apu;
namespace gamepad = xodk::input::gamepad;
namespace ui = xodk::ui;
using gamepad::Button;

namespace {

constexpr const char *MUSIC_PATH = "D:\\music\\cyberpunk_moonlight_sonata.ogg";
constexpr uint32_t SOUND_RATE = 22050;
constexpr int VOICES_PER_SOUND = 3;
constexpr float TAU = 2.0f * std::numbers::pi_v<float>;

// --- The sound effects (the APU's voices)

// A sound synthesised from a function of time in seconds: 16-bit mono PCM, and the voices that play it.
struct Sound {
    const char *name;
    std::vector<int16_t> samples;
    apu::Buffer buffer;
    std::array<apu::Voice, VOICES_PER_SOUND> voices;
    bool ready = false;
};

template <typename SampleFunction>
void Synthesise(Sound &sound, float seconds, SampleFunction sampleAt)
{
    sound.samples.resize(static_cast<size_t>(seconds * SOUND_RATE));
    for (size_t index = 0; index < sound.samples.size(); index++) {
        float value = std::clamp(sampleAt(static_cast<float>(index) / SOUND_RATE), -1.0f, 1.0f);
        sound.samples[index] = static_cast<int16_t>(value * 32767.0f);
    }
    sound.buffer = apu::Buffer{sound.samples.data(), static_cast<uint32_t>(sound.samples.size() * sizeof(int16_t))};
}

// A: a laser's falling sweep; B: a coin's two notes; X: an explosion's decaying noise; Y: a bell's partials.
void MakeSounds(std::array<Sound, 4> &sounds)
{
    std::minstd_rand noise(1);
    sounds[0].name = "Laser";
    Synthesise(sounds[0], 0.3f, [](float time) {
        float pitch = 1800.0f * std::exp(-time * 9.0f) + 200.0f;
        return 0.5f * (std::sin(TAU * pitch * time) > 0.0f ? 1.0f : -1.0f) * (1.0f - time / 0.3f);
    });
    sounds[1].name = "Coin";
    Synthesise(sounds[1], 0.35f, [](float time) {
        float pitch = time < 0.08f ? 988.0f : 1319.0f;
        return 0.6f * std::sin(TAU * pitch * time) * std::exp(-time * 6.0f);
    });
    sounds[2].name = "Explosion";
    Synthesise(sounds[2], 1.2f, [&noise, smoothed = 0.0f](float time) mutable {
        float white = static_cast<float>(noise() % 2001) / 1000.0f - 1.0f;
        smoothed += (white - smoothed) * (0.05f + 0.3f * std::exp(-time * 4.0f));
        return 1.6f * smoothed * std::exp(-time * 3.0f);
    });
    sounds[3].name = "Bell";
    Synthesise(sounds[3], 1.5f, [](float time) {
        float tone = std::sin(TAU * 660.0f * time) + 0.5f * std::sin(TAU * 1650.0f * time) + 0.25f * std::sin(TAU * 2970.0f * time);
        return 0.35f * tone * std::exp(-time * 2.5f);
    });
    for (Sound &sound : sounds) {
        sound.ready = true;
        for (apu::Voice &voice : sound.voices) {
            sound.ready = sound.ready && apu::CreateVoice(voice, {SOUND_RATE, 1, 2, apu::Codec::PCM, apu::VoiceType::STATIC_2D}) == apu::Result::SUCCESS
                          && apu::SubmitBuffer(voice, sound.buffer) == apu::Result::SUCCESS;
        }
    }
}

// Plays the sound on one of its voices that has stopped, sent to the reverb at send.
void Play(Sound &sound, float send)
{
    for (apu::Voice &voice : sound.voices) {
        if (apu::GetVoiceState(voice) != apu::VoiceState::STOPPED)
            continue;
        static_cast<void>(apu::SubmitBuffer(voice, sound.buffer));
        static_cast<void>(apu::SetVoiceSend(voice, apu::Send::REVERB, send));
        static_cast<void>(apu::StartVoice(voice));
        return;
    }
}

// --- The effects' settings

// The rows the D-pad picks.
enum class Row : int {
    REVERB,
    SEND,
    MASTER_EFFECT,
    MUSIC,
    COUNT,
};

struct Settings {
    int reverb = static_cast<int>(apu::ReverbPreset::CONCERT_HALL) + 1;  // 0: off, else the preset + 1
    float send = 0.6f;
    int masterEffect = 0;  // 0: none, else the effect type + 1
    float musicVolume = 0.5f;
    Row row = Row::REVERB;
    apu::Effect master{};
    std::string error;  // the last call that failed, for the screen
};

void Check(Settings &settings, const char *what, apu::Result result)
{
    if (result != apu::Result::SUCCESS)
        settings.error = std::string(what) + ": " + apu::DescribeResult(result);
}

void ApplyReverb(Settings &settings)
{
    if (settings.reverb == 0)
        Check(settings, "Reverb off", apu::DisableReverb());
    else
        Check(settings, "Reverb", apu::SetReverbPreset(static_cast<apu::ReverbPreset>(settings.reverb - 1)));
}

void ApplyMasterEffect(Settings &settings)
{
    if (settings.master.identifier != 0)
        Check(settings, "Remove effect", apu::RemoveEffect(settings.master));
    if (settings.masterEffect == 0)
        return;
    apu::EffectParameters parameters = apu::DefaultEffectParameters(static_cast<apu::EffectType>(settings.masterEffect - 1));
    // A little more of each so it is easy to hear.
    switch (parameters.type) {
    case apu::EffectType::DISTORTION:
        parameters.distortion.edge = 60.0f;
        parameters.distortion.gain = -12.0f;
        break;
    case apu::EffectType::PARAMETRIC_EQUALIZER:
        parameters.equalizer = apu::ParametricEqualizerParameters{250.0f, 24.0f, 12.0f};
        break;
    case apu::EffectType::ECHO:
        parameters.echo = apu::EchoParameters{40.0f, 40.0f, 300.0f, 450.0f, true};
        break;
    case apu::EffectType::COMPRESSOR:
        parameters.compressor = apu::CompressorParameters{12.0f, 1.0f, 200.0f, -30.0f, 8.0f};
        break;
    default:
        break;
    }
    Check(settings, "Add effect", apu::AddEffect(apu::EffectChain::MASTER, parameters, &settings.master));
}

// Left (-1) or right (+1) on the picked row.
void Change(Settings &settings, int step, MIX_Track *music)
{
    switch (settings.row) {
    case Row::REVERB:
        settings.reverb = (settings.reverb + step + static_cast<int>(apu::REVERB_PRESET_COUNT) + 1) % (static_cast<int>(apu::REVERB_PRESET_COUNT) + 1);
        ApplyReverb(settings);
        break;
    case Row::SEND:
        settings.send = std::clamp(settings.send + 0.1f * static_cast<float>(step), 0.0f, 1.0f);
        break;
    case Row::MASTER_EFFECT:
        settings.masterEffect = (settings.masterEffect + step + static_cast<int>(apu::EFFECT_TYPE_COUNT) + 1) % (static_cast<int>(apu::EFFECT_TYPE_COUNT) + 1);
        ApplyMasterEffect(settings);
        break;
    case Row::MUSIC:
        settings.musicVolume = std::clamp(settings.musicVolume + 0.1f * static_cast<float>(step), 0.0f, 1.0f);
        if (music != nullptr)
            MIX_SetTrackGain(music, settings.musicVolume);
        break;
    case Row::COUNT:
        break;
    }
}

// --- The screen

// The layout in logical units (ui::GetScreenArea): a margin at the sides, the rows' height, where each row's value starts.
constexpr float MARGIN = 24;
constexpr float ROW_HEIGHT = 22;
constexpr float VALUE_COLUMN = 220;
constexpr float SLIDER_WIDTH = 160;
constexpr float LINE_HEIGHT = 16;
constexpr float HINTS_FROM_BOTTOM = 32;

void Draw(const std::array<Sound, 4> &sounds, const Settings &settings, const std::string &musicLine, ui::ListState &list)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    ui::BeginFrame();
    ui::DrawText(MARGIN, 18, "XODK audio effects", theme.accentPale, 2);

    // The sounds, as the buttons that play them.
    const Button buttons[] = {Button::A, Button::B, Button::X, Button::Y};
    std::vector<ui::Hint> soundHints;
    for (size_t index = 0; index < sounds.size(); index++)
        soundHints.push_back({ui::GamepadGlyph(buttons[index]), ui::UpperCase(std::string(sounds[index].name) + (sounds[index].ready ? "" : " (failed)"))});
    ui::DrawHints(MARGIN, 52, soundHints);

    // The rows, the picked one under the selection bar: the named choices between arrows, the levels on sliders.
    constexpr int ROWS = static_cast<int>(Row::COUNT);
    ui::Panel panel = ui::DrawPanel(ui::Rect{MARGIN, 84, screen.w - 2 * MARGIN, 252});
    std::string reverb = settings.reverb == 0 ? "Off" : apu::DescribeReverbPreset(static_cast<apu::ReverbPreset>(settings.reverb - 1));
    std::string master = settings.masterEffect == 0 ? "None" : apu::DescribeEffectType(static_cast<apu::EffectType>(settings.masterEffect - 1));
    const std::string labels[] = {"Reverb", "Effects' send", "Effect on the mix", "Music volume"};
    const std::string values[] = {reverb, std::to_string(static_cast<int>(settings.send * 100.0f + 0.5f)) + " %", master,
                                  std::to_string(static_cast<int>(settings.musicVolume * 100.0f + 0.5f)) + " %"};
    const float levels[] = {-1.0f, settings.send, -1.0f, settings.musicVolume};
    int picked = static_cast<int>(settings.row);
    ui::ListView view = ui::BeginList(ui::Rect{panel.x, panel.y, panel.width, ROW_HEIGHT * ROWS}, ROWS, ROW_HEIGHT, picked, list);
    for (int row = 0; row < ROWS; row++) {
        ui::Rect rowArea = ui::ListRow(view, row);
        ui::DrawText(rowArea.x + 16, rowArea.y + 7, labels[row], row == picked ? theme.accentPale : theme.text);
        if (levels[row] >= 0.0f) {
            ui::DrawSlider(ui::Rect{rowArea.x + VALUE_COLUMN + 12, rowArea.y + 5, SLIDER_WIDTH, 12}, levels[row], row == picked);
            ui::DrawText(rowArea.x + VALUE_COLUMN + SLIDER_WIDTH + 24, rowArea.y + 7, values[row], row == picked ? theme.accentPale : theme.text);
            continue;
        }
        std::optional<ui::Colour> colour = row == picked ? std::nullopt : std::optional<ui::Colour>(theme.metal);
        ui::DrawSelector(rowArea.x + VALUE_COLUMN, rowArea.y + 2, values[row], true, true, colour);
    }
    ui::EndList(view);
    panel.y += ROW_HEIGHT * ROWS + 10;

    // The DSP.
    ui::DrawPanelSection(panel, "GP DSP");
    apu::EffectStatistics statistics{};
    static_cast<void>(apu::GetEffectStatistics(&statistics));
    if (!statistics.running) {
        ui::DrawText(panel.x, panel.y, "The DSP program does not run: no effects", theme.error);
        panel.y += LINE_HEIGHT;
    } else {
        float load = static_cast<float>(statistics.estimatedCycles) / static_cast<float>(statistics.cycleBudget);
        ui::DrawText(panel.x, panel.y, "Cycles a frame", theme.text);
        ui::DrawProgressBar(ui::Rect{panel.x + VALUE_COLUMN + 16, panel.y, panel.width - VALUE_COLUMN - 16, 8}, std::clamp(load, 0.0f, 1.0f), load >= 0.8f);
        panel.y += LINE_HEIGHT;
        std::string cycles = std::to_string(statistics.estimatedCycles) + " of " + std::to_string(statistics.cycleBudget);
        ui::DrawText(panel.x, panel.y, cycles + " (" + std::to_string(static_cast<int>(load * 100.0f)) + " %)", theme.dimText);
        panel.y += LINE_HEIGHT;
        ui::DrawText(panel.x, panel.y, "Frames " + std::to_string(statistics.framesProcessed) + ", skipped " + std::to_string(statistics.framesSkipped),
                     theme.dimText);
        panel.y += LINE_HEIGHT;
        ui::DrawText(panel.x, panel.y, "Idle before the last frame: " + std::to_string(statistics.idleCycles) + " cycles", theme.dimText);
        panel.y += LINE_HEIGHT;
    }
    panel.y += 8;
    ui::DrawText(panel.x, panel.y, std::string("Speakers: ") + apu::DescribeSpeakerMode(apu::GetSpeakerMode()) + " (console: "
                                       + apu::DescribeSpeakerMode(apu::GetConsoleSpeakerMode()) + ")", theme.text);
    panel.y += LINE_HEIGHT;
    ui::DrawText(panel.x, panel.y, musicLine, theme.text);
    panel.y += LINE_HEIGHT;
    if (!settings.error.empty())
        ui::DrawText(panel.x, panel.y, settings.error, theme.error);

    ui::DrawHints(MARGIN, screen.h - HINTS_FROM_BOTTOM,
                  {{ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "PICK"},
                   {ui::ArrowGlyph(ui::ButtonShape::LEFT_RIGHT), "CHANGE"},
                   {ui::GamepadGlyph(Button::START), "SPEAKER MODE"},
                   {ui::GamepadGlyph(Button::BACK), "END"}});
    ui::EndFrame();
}

// Shows what failed and its reason in a notice (closed with A), and ends the title.
int Fail(const char *what)
{
    std::string reason = SDL_GetError();
    SDL_Log("audio_effects: %s%s%s", what, reason.empty() ? "" : ": ", reason.c_str());
    ui::Dialog notice;
    notice.kind = ui::DialogKind::NOTICE;
    notice.title = what;
    notice.detail = reason;
    ui::Notify(notice);
    SDL_Quit();
    ui::Close();
    return 1;
}

}  // namespace

int main()
{
    // The screen and the pads are XODK UI's (the debug output says why when the screen cannot open); SDL plays the music.
    if (!ui::Open())
        return 1;
    if (!SDL_Init(SDL_INIT_AUDIO) || !MIX_Init())
        return Fail("SDL_Init");
    MIX_Mixer *mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (mixer == nullptr)
        return Fail("Audio device");
    // SDL's audio holds the APU; the title's own voices share it.
    if (apu::Acquire() != apu::Result::SUCCESS)
        return Fail("APU");

    static std::array<Sound, 4> sounds;
    MakeSounds(sounds);
    Settings settings;
    ApplyReverb(settings);

    std::string musicLine = "Music: playing, looped";
    MIX_Audio *music = MIX_LoadAudio(mixer, MUSIC_PATH, false);
    MIX_Track *track = music != nullptr ? MIX_CreateTrack(mixer) : nullptr;
    if (track == nullptr || !MIX_SetTrackAudio(track, music)) {
        musicLine = std::string("No music: ") + SDL_GetError();
    } else {
        MIX_SetTrackGain(track, settings.musicVolume);
        SDL_PropertiesID options = SDL_CreateProperties();
        SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, -1);
        if (!MIX_PlayTrack(track, options))
            musicLine = std::string("Music: ") + SDL_GetError();
        SDL_DestroyProperties(options);
    }

    ui::ListState list;
    bool running = true;
    while (running) {
        gamepad::ButtonEvent event;
        while (gamepad::NextButtonEvent(&event)) {
            if (!event.pressed)
                continue;
            Button button = event.button;
            // The D-pad or the left stick picks and changes; A, B, X and Y are the first four buttons, in the order of the
            // sounds.
            ui::Direction direction = ui::GetDirection(button);
            auto sound = static_cast<size_t>(button);
            if (sound < sounds.size() && sounds[sound].ready) {
                if (!event.repeat)
                    Play(sounds[sound], settings.send);
            } else if (direction == ui::Direction::UP || direction == ui::Direction::DOWN) {
                int rows = static_cast<int>(Row::COUNT);
                int row = static_cast<int>(settings.row) + (direction == ui::Direction::DOWN ? 1 : rows - 1);
                settings.row = static_cast<Row>(row % rows);
            } else if (direction == ui::Direction::LEFT || direction == ui::Direction::RIGHT) {
                settings.error.clear();
                Change(settings, direction == ui::Direction::RIGHT ? 1 : -1, track);
            } else if (button == Button::START) {
                auto mode = static_cast<apu::SpeakerMode>((static_cast<uint32_t>(apu::GetSpeakerMode()) + 1) % 3);
                Check(settings, "Speaker mode", apu::SetSpeakerMode(mode));
            } else if (button == Button::BACK) {
                running = false;
            }
        }
        Draw(sounds, settings, musicLine, list);
    }
    for (Sound &sound : sounds) {
        if (!sound.ready)
            continue;
        for (apu::Voice &voice : sound.voices)
            apu::DestroyVoice(voice);
    }
    if (settings.master.identifier != 0)
        static_cast<void>(apu::RemoveEffect(settings.master));
    static_cast<void>(apu::DisableReverb());
    apu::Release();
    MIX_DestroyMixer(mixer);
    MIX_Quit();
    SDL_Quit();
    ui::Close();
    return 0;
}
