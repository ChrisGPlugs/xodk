// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Audio effects: the APU's DSP effects on a title's sound. Music streams through SDL_mixer (OGG Vorbis from the disc);
// four sound effects, synthesised at start-up, play on the APU's own voices and send to the I3DL2 reverb. Pick a reverb
// environment, an effect on the whole mix (the master chain) and the effects' reverb send, and hear the difference; the
// screen shows the DSP's load (its cycles a frame against its budget) and the speaker mode.
//
// A, B, X and Y play the effects; the D-pad up and down picks a row, left and right changes it; START changes the
// speaker mode (stereo, mono, surround; the console's setting at start-up); BACK ends the title.
//
// The music: "Cyberpunk Moonlight Sonata" by Joth (CC0, https://opengameart.org/content/cyberpunk-moonlight-sonata).

#include <SDL3/SDL.h>
#include <SDL3/SDL_mixer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <random>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace apu = xodk::audio::apu;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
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
        (void)apu::SubmitBuffer(voice, sound.buffer);
        (void)apu::SetVoiceSend(voice, apu::Send::REVERB, send);
        (void)apu::StartVoice(voice);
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

void Text(SDL_Renderer *renderer, float x, float y, const std::string &text, Uint8 red = 220, Uint8 green = 220, Uint8 blue = 230)
{
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderDebugText(renderer, x, y, text.c_str());
}

void Bar(SDL_Renderer *renderer, float y, float amount, Uint8 red, Uint8 green, Uint8 blue)
{
    SDL_FRect back{260, y - 2, 320, 12};
    SDL_SetRenderDrawColor(renderer, 50, 55, 80, 255);
    SDL_RenderFillRect(renderer, &back);
    SDL_FRect filled{260, y - 2, 320 * std::clamp(amount, 0.0f, 1.0f), 12};
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderFillRect(renderer, &filled);
}

void Draw(SDL_Renderer *renderer, const std::array<Sound, 4> &sounds, const Settings &settings, const std::string &musicLine)
{
    SDL_SetRenderDrawColor(renderer, 16, 20, 36, 255);
    SDL_RenderClear(renderer);
    SDL_SetRenderScale(renderer, 2.0f, 2.0f);
    Text(renderer, 20, 14, "XODK audio effects", 255, 255, 255);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);

    const char *buttons[] = {"A", "B", "X", "Y"};
    for (size_t index = 0; index < sounds.size(); index++) {
        std::string line = std::string(buttons[index]) + " " + sounds[index].name + (sounds[index].ready ? "" : " (failed)");
        Text(renderer, 40 + 140.0f * static_cast<float>(index), 70, line, 150, 200, 255);
    }

    // The rows.
    std::string reverb = settings.reverb == 0 ? "Off" : apu::DescribeReverbPreset(static_cast<apu::ReverbPreset>(settings.reverb - 1));
    std::string master = settings.masterEffect == 0 ? "None" : apu::DescribeEffectType(static_cast<apu::EffectType>(settings.masterEffect - 1));
    const std::string labels[] = {"Reverb", "Effects' send", "Effect on the mix", "Music volume"};
    const std::string values[] = {reverb, std::to_string(static_cast<int>(settings.send * 100.0f + 0.5f)) + " %", master,
                                  std::to_string(static_cast<int>(settings.musicVolume * 100.0f + 0.5f)) + " %"};
    for (int row = 0; row < static_cast<int>(Row::COUNT); row++) {
        float y = 110.0f + 22.0f * static_cast<float>(row);
        bool picked = static_cast<int>(settings.row) == row;
        if (picked) {
            SDL_FRect highlight{30, y - 5, 580, 18};
            SDL_SetRenderDrawColor(renderer, 40, 60, 110, 255);
            SDL_RenderFillRect(renderer, &highlight);
        }
        Text(renderer, 40, y, labels[row], picked ? 255 : 200, picked ? 220 : 200, picked ? 120 : 210);
        Text(renderer, 260, y, std::string("< ") + values[row] + " >");
    }

    // The DSP.
    apu::EffectStatistics statistics{};
    (void)apu::GetEffectStatistics(&statistics);
    Text(renderer, 40, 220, "GP DSP", 255, 255, 255);
    if (!statistics.running) {
        Text(renderer, 40, 240, "The DSP program does not run: no effects", 255, 120, 120);
    } else {
        float load = static_cast<float>(statistics.estimatedCycles) / static_cast<float>(statistics.cycleBudget);
        Text(renderer, 40, 242, "Cycles a frame");
        Bar(renderer, 242, load, load < 0.8f ? 90 : 255, load < 0.8f ? 200 : 140, load < 0.8f ? 255 : 80);
        std::string cycles = std::to_string(statistics.estimatedCycles) + " of " + std::to_string(statistics.cycleBudget);
        Text(renderer, 40, 260, cycles + " (" + std::to_string(static_cast<int>(load * 100.0f)) + " %)", 170, 180, 200);
        Text(renderer, 40, 280, "Frames " + std::to_string(statistics.framesProcessed) + ", skipped " + std::to_string(statistics.framesSkipped), 170, 180,
             200);
        Text(renderer, 40, 298, "Idle before the last frame: " + std::to_string(statistics.idleCycles) + " cycles", 170, 180, 200);
    }
    Text(renderer, 40, 326, std::string("Speakers: ") + apu::DescribeSpeakerMode(apu::GetSpeakerMode()) + " (console: "
                                 + apu::DescribeSpeakerMode(apu::GetConsoleSpeakerMode()) + ")");
    Text(renderer, 40, 346, musicLine);
    if (!settings.error.empty())
        Text(renderer, 40, 366, settings.error, 255, 120, 120);

    Text(renderer, 40, 410, "A B X Y: sounds   D-pad: pick and change", 150, 160, 190);
    Text(renderer, 40, 426, "START: speaker mode   BACK: end", 150, 160, 190);
    SDL_RenderPresent(renderer);
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("audio_effects: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Audio Effects", message.c_str(), nullptr) &&
        xodk::graphics::video::SetMode(WIDTH, HEIGHT, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ)) {
        xodk::debug::screen::Print("%s\n", message.c_str());
        SDL_Delay(10000);
    }
    SDL_Quit();
    return 1;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO) || !MIX_Init())
        return Fail("SDL_Init");
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Audio Effects", WIDTH, HEIGHT, 0, &window, &renderer))
        return Fail("Window or renderer");
    SDL_SetRenderVSync(renderer, 1);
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

    SDL_Gamepad *gamepad = nullptr;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr)
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                continue;
            Uint8 button = event.gbutton.button;
            if (button <= SDL_GAMEPAD_BUTTON_NORTH && sounds[button].ready) {
                Play(sounds[button], settings.send);
            } else if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
                int rows = static_cast<int>(Row::COUNT);
                int row = static_cast<int>(settings.row) + (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 1 : rows - 1);
                settings.row = static_cast<Row>(row % rows);
            } else if (button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
                settings.error.clear();
                Change(settings, button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? 1 : -1, track);
            } else if (button == SDL_GAMEPAD_BUTTON_START) {
                auto mode = static_cast<apu::SpeakerMode>((static_cast<uint32_t>(apu::GetSpeakerMode()) + 1) % 3);
                Check(settings, "Speaker mode", apu::SetSpeakerMode(mode));
            } else if (button == SDL_GAMEPAD_BUTTON_BACK) {
                running = false;
            }
        }
        Draw(renderer, sounds, settings, musicLine);
    }
    for (Sound &sound : sounds) {
        if (!sound.ready)
            continue;
        for (apu::Voice &voice : sound.voices)
            apu::DestroyVoice(voice);
    }
    if (settings.master.identifier != 0)
        (void)apu::RemoveEffect(settings.master);
    (void)apu::DisableReverb();
    apu::Release();
    MIX_DestroyMixer(mixer);
    MIX_Quit();
    SDL_Quit();
    return 0;
}
