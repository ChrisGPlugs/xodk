// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Audio synth: a small polyphonic synthesizer on the APU's hardware voices (xodk::audio::apu), with no mixing on the CPU.
// Four single-cycle waveforms (saw, square, sine and noise) are made at start-up and loop in hardware; each note takes a
// voice of its own, tuned with SetPitch, shaped by the voice's hardware amplitude envelope (attack, decay, sustain,
// release: SetAmplitudeEnvelope) and sent dry, to the I3DL2 reverb or to an echo on a submix. A voice's envelope can
// only be changed while it is stopped, so a change applies to the next note; notes already sounding keep theirs.
//
// The screen draws the envelope, the waveform, the eight notes and the voices sounding, each at the point of its envelope
// it has reached by the clock, with XODK UI's widgets over SDL's frame (ui::OpenOverlay) for the settings and the
// buttons. When a released note's voice stops (the hardware ends it once its release has run out), the time it took is
// shown beside the release that was set.
//
// A, B, X, Y, white, black, the left and right triggers: a scale of eight notes. Left stick: attack (left and right)
// and decay (up and down). Right stick: sustain (left and right) and release (up and down). D-pad left and right: the
// waveform; up and down: the octave. START: dry, reverb or echo. BACK ends the title.

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <random>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace apu = xodk::audio::apu;
namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
// The voices' sample rate: a pitch of 1 plays the buffers at 48 kHz.
constexpr uint32_t VOICE_RATE = 48000;
// One period of each waveform, in samples: the voice plays a note at its frequency times this many samples a second.
constexpr uint32_t CYCLE_SAMPLES = 32;
// The noise buffer is longer than a period, so it does not sound as a pitched buzz.
constexpr uint32_t NOISE_SAMPLES = 16384;
// The envelope's time unit: 512 samples at 48 kHz.
constexpr float ENVELOPE_UNIT_MILLISECONDS = 512.0f * 1000.0f / 48000.0f;
constexpr float TAU = 2.0f * std::numbers::pi_v<float>;

// --- The waveforms

enum class Waveform : int {
    SAW,
    SQUARE,
    SINE,
    NOISE,
    COUNT,
};

constexpr std::array<const char *, 4> WAVEFORM_NAMES = {"Saw", "Square", "Sine", "Noise"};

// A waveform's samples (16-bit mono PCM) and the buffer the voices loop.
struct WaveTable {
    std::vector<int16_t> samples;
    apu::Buffer buffer;
};

// Fills the tables: one period of saw, square and sine, and white noise.
void MakeWaveTables(std::array<WaveTable, 4> &tables)
{
    constexpr float AMPLITUDE = 0.8f * 32767.0f;
    std::minstd_rand noise(7);
    for (int waveform = 0; waveform < static_cast<int>(Waveform::COUNT); waveform++) {
        WaveTable &table = tables[waveform];
        table.samples.resize(static_cast<Waveform>(waveform) == Waveform::NOISE ? NOISE_SAMPLES : CYCLE_SAMPLES);
        for (size_t index = 0; index < table.samples.size(); index++) {
            float phase = static_cast<float>(index) / static_cast<float>(CYCLE_SAMPLES);
            float value = 0.0f;
            switch (static_cast<Waveform>(waveform)) {
            case Waveform::SAW:
                value = 2.0f * phase - 1.0f;
                break;
            case Waveform::SQUARE:
                value = phase < 0.5f ? 0.7f : -0.7f;
                break;
            case Waveform::SINE:
                value = std::sin(TAU * phase);
                break;
            default:
                value = static_cast<float>(noise() % 2001) / 1000.0f - 1.0f;
                break;
            }
            table.samples[index] = static_cast<int16_t>(value * AMPLITUDE);
        }
        table.buffer = apu::Buffer{table.samples.data(), static_cast<uint32_t>(table.samples.size() * sizeof(int16_t))};
    }
}

// --- The settings

enum class EffectSend : int {
    DRY,
    REVERB,
    ECHO,
    COUNT,
};

constexpr std::array<const char *, 3> EFFECT_NAMES = {"Dry", "Reverb (large hall)", "Echo (submix 1)"};
constexpr float EFFECT_SEND_GAIN = 0.6f;

// The amplitude envelope the next note gets, in the hardware's units (attack, decay and release in 512-sample units,
// sustain 0-255), kept as floats so the sticks move them smoothly.
struct Settings {
    float attack = 4.0f;
    float decay = 40.0f;
    float sustain = 160.0f;
    float release = 60.0f;
    Waveform waveform = Waveform::SAW;
    int octave = 4;
    EffectSend effect = EffectSend::DRY;
    apu::Effect echo{};
    std::string error;  // the last call that failed, for the screen
};

constexpr float MAX_ATTACK = 300.0f;
constexpr float MAX_DECAY = 300.0f;
constexpr float MAX_RELEASE = 400.0f;
constexpr int LOWEST_OCTAVE = 2;
constexpr int HIGHEST_OCTAVE = 5;

apu::Envelope EnvelopeOf(const Settings &settings)
{
    apu::Envelope envelope{};
    envelope.attack = static_cast<uint32_t>(settings.attack + 0.5f);
    envelope.decay = static_cast<uint32_t>(settings.decay + 0.5f);
    envelope.sustainLevel = static_cast<uint32_t>(settings.sustain + 0.5f);
    envelope.release = static_cast<uint32_t>(settings.release + 0.5f);
    return envelope;
}

float Milliseconds(uint32_t units)
{
    return static_cast<float>(units) * ENVELOPE_UNIT_MILLISECONDS;
}

void Check(Settings &settings, const char *what, apu::Result result)
{
    if (result != apu::Result::SUCCESS)
        settings.error = std::string(what) + ": " + apu::DescribeResult(result);
}

// Turns the reverb on only while it is picked (it is the costliest DSP effect); the echo stays on its submix.
void ApplyEffect(Settings &settings)
{
    if (settings.effect == EffectSend::REVERB)
        Check(settings, "Reverb", apu::SetReverbPreset(apu::ReverbPreset::LARGE_HALL));
    else
        Check(settings, "Reverb off", apu::DisableReverb());
}

// Moves value by the stick's position (dead zone cut away), at speed units a second at full tilt, within 0 to maximum.
void Steer(float &value, int16_t stick, float speed, float seconds, float maximum)
{
    constexpr float DEAD_ZONE = 8000.0f;
    float position = static_cast<float>(stick);
    if (std::fabs(position) < DEAD_ZONE)
        return;
    float amount = (std::fabs(position) - DEAD_ZONE) / (32768.0f - DEAD_ZONE);
    value = std::clamp(value + std::copysign(amount * amount, position) * speed * seconds, 0.0f, maximum);
}

// --- The notes

// The eight notes: the buttons that play them and their semitones above the octave's C (a major scale).
struct Key {
    const char *button;
    const char *note;
    int semitone;
};

constexpr std::array<Key, 8> KEYS = {{{"A", "C", 0},
                                      {"B", "D", 2},
                                      {"X", "E", 4},
                                      {"Y", "F", 5},
                                      {"White", "G", 7},
                                      {"Black", "A", 9},
                                      {"LT", "B", 11},
                                      {"RT", "C", 12}}};

constexpr int VOICE_COUNT = 16;

// A hardware voice and the note it plays: when it started and was released (SDL_GetTicks), and the envelope it got.
struct SynthVoice {
    apu::Voice voice;
    bool created = false;
    int key = -1;  // the key holding it, -1 once released
    bool sounding = false;
    uint64_t startedAt = 0;
    uint64_t releasedAt = 0;
    apu::Envelope envelope{};
    bool overdueReported = false;
};

// The release last measured: what was set and how long the voice took to stop after it was released.
struct ReleaseMeasurement {
    bool measured = false;
    float setMilliseconds = 0.0f;
    uint64_t endedAfterMilliseconds = 0;
};

// The frequency of key in octave (A4 = 440 Hz).
float FrequencyOf(int key, int octave)
{
    int midiNote = 12 * (octave + 1) + KEYS[key].semitone;
    return 440.0f * std::exp2(static_cast<float>(midiNote - 69) / 12.0f);
}

// Starts key on a stopped voice with the current waveform, envelope and send.
void PlayNote(std::array<SynthVoice, VOICE_COUNT> &voices, const std::array<WaveTable, 4> &tables, Settings &settings, int key)
{
    for (SynthVoice &synthVoice : voices) {
        if (!synthVoice.created || synthVoice.sounding || apu::GetVoiceState(synthVoice.voice) != apu::VoiceState::STOPPED)
            continue;
        apu::Voice &voice = synthVoice.voice;
        synthVoice.envelope = EnvelopeOf(settings);
        Check(settings, "Buffer", apu::SubmitBuffer(voice, tables[static_cast<int>(settings.waveform)].buffer));
        Check(settings, "Looping", apu::SetLooping(voice, true));
        Check(settings, "Envelope", apu::SetAmplitudeEnvelope(voice, &synthVoice.envelope));
        float playbackRate = FrequencyOf(key, settings.octave) * static_cast<float>(CYCLE_SAMPLES);
        Check(settings, "Pitch", apu::SetPitch(voice, playbackRate / static_cast<float>(VOICE_RATE)));
        float reverb = settings.effect == EffectSend::REVERB ? EFFECT_SEND_GAIN : 0.0f;
        float echo = settings.effect == EffectSend::ECHO ? EFFECT_SEND_GAIN : 0.0f;
        Check(settings, "Reverb send", apu::SetVoiceSend(voice, apu::Send::REVERB, reverb));
        if (settings.echo.identifier != 0)
            Check(settings, "Echo send", apu::SetVoiceSend(voice, apu::Send::SUBMIX_1, echo));
        Check(settings, "Start", apu::StartVoice(voice));
        synthVoice.key = key;
        synthVoice.sounding = true;
        synthVoice.startedAt = SDL_GetTicks();
        synthVoice.overdueReported = false;
        SDL_Log("audio_synth: %s%d on voice %d: attack %d, decay %d, sustain %d, release %d", KEYS[key].note, settings.octave,
                static_cast<int>(&synthVoice - voices.data()), static_cast<int>(synthVoice.envelope.attack), static_cast<int>(synthVoice.envelope.decay),
                static_cast<int>(synthVoice.envelope.sustainLevel), static_cast<int>(synthVoice.envelope.release));
        return;
    }
    settings.error = "No free voice: release a note";
}

// Releases the voices key holds: their envelopes go to their release phase.
void ReleaseNote(std::array<SynthVoice, VOICE_COUNT> &voices, Settings &settings, int key)
{
    for (SynthVoice &synthVoice : voices) {
        if (synthVoice.key != key)
            continue;
        Check(settings, "Release", apu::ReleaseVoice(synthVoice.voice));
        synthVoice.key = -1;
        synthVoice.releasedAt = SDL_GetTicks();
    }
}

// Notes the voices that have stopped since the last frame, and measures how long their release took. A voice still
// sounding a second after its release should have ended is reported, and stopped.
void UpdateVoices(std::array<SynthVoice, VOICE_COUNT> &voices, Settings &settings, ReleaseMeasurement &measurement)
{
    uint64_t now = SDL_GetTicks();
    for (SynthVoice &synthVoice : voices) {
        if (!synthVoice.sounding || synthVoice.key >= 0)
            continue;
        float releaseMilliseconds = Milliseconds(synthVoice.envelope.release);
        if (apu::GetVoiceState(synthVoice.voice) == apu::VoiceState::STOPPED) {
            synthVoice.sounding = false;
            measurement = {true, releaseMilliseconds, now - synthVoice.releasedAt};
            SDL_Log("audio_synth: release set to %d ms, the voice stopped %d ms after its release", static_cast<int>(releaseMilliseconds),
                    static_cast<int>(measurement.endedAfterMilliseconds));
            continue;
        }
        if (!synthVoice.overdueReported && static_cast<float>(now - synthVoice.releasedAt) > releaseMilliseconds + 1000.0f) {
            synthVoice.overdueReported = true;
            settings.error = "A released voice did not stop: stopped by hand";
            SDL_Log("audio_synth: a voice was still playing %d ms after a release of %d ms", static_cast<int>(now - synthVoice.releasedAt),
                    static_cast<int>(releaseMilliseconds));
            Check(settings, "Stop", apu::StopVoice(synthVoice.voice));
        }
    }
}

// --- The screen

// The envelope's graph: its box, how long the sustain is drawn (it lasts as long as the note is held), and the points
// its curve is drawn with.
constexpr SDL_FRect ENVELOPE_BOX{40, 70, 380, 150};
constexpr SDL_FRect WAVEFORM_BOX{440, 70, 160, 150};
constexpr float KEYS_TOP = 232;
// The widgets' layout in logical units (640 x 480, as the window): the settings' panel under the keys, its rows, and
// the two rows of hints at the bottom.
constexpr float PANEL_TOP = 288;
constexpr float PANEL_HEIGHT = 124;
constexpr float READOUT_HEIGHT = 18;
constexpr float LABEL_WIDTH = 72;
constexpr float SLIDER_WIDTH = 120;
constexpr float HINTS_ROW_HEIGHT = 24;
constexpr float SUSTAIN_DRAWN_MILLISECONDS = 600.0f;
constexpr int CURVE_POINTS = 120;
// Decay and release fall at a steady rate in decibels, the time set covering about 60 dB (a level of 1/1000), and the
// decay ends at the sustain level: as heard in xemu 0.8.136 (2026-12-07).
const float FULL_FALL = std::log(1000.0f);

void Text(SDL_Renderer *renderer, float x, float y, const std::string &text, Uint8 red = 220, Uint8 green = 220, Uint8 blue = 230)
{
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderDebugText(renderer, x, y, text.c_str());
}

void Frame(SDL_Renderer *renderer, const SDL_FRect &box)
{
    SDL_SetRenderDrawColor(renderer, 26, 32, 56, 255);
    SDL_RenderFillRect(renderer, &box);
    SDL_SetRenderDrawColor(renderer, 70, 80, 120, 255);
    SDL_RenderRect(renderer, &box);
}

// How long the decay takes to reach the sustain level, in milliseconds.
float DecayLength(const apu::Envelope &envelope)
{
    float sustain = static_cast<float>(envelope.sustainLevel) / 255.0f;
    if (sustain <= 0.0f)
        return Milliseconds(envelope.decay);
    return Milliseconds(envelope.decay) * std::log(1.0f / sustain) / FULL_FALL;
}

// The envelope's level (0 to 1) at time milliseconds after the note started, released at releasedAt (negative: held).
float LevelAt(const apu::Envelope &envelope, float milliseconds, float releasedAt)
{
    float attack = Milliseconds(envelope.attack);
    float decay = Milliseconds(envelope.decay);
    float sustain = static_cast<float>(envelope.sustainLevel) / 255.0f;
    auto heldLevel = [&](float time) {
        if (time < attack)
            return time / attack;
        if (decay <= 0.0f)
            return sustain;
        return std::max(sustain, std::exp(-FULL_FALL * (time - attack) / decay));
    };
    if (releasedAt < 0.0f || milliseconds < releasedAt)
        return heldLevel(milliseconds);
    float release = Milliseconds(envelope.release);
    if (release <= 0.0f || milliseconds - releasedAt >= release)
        return 0.0f;
    return heldLevel(releasedAt) * std::exp(-FULL_FALL * (milliseconds - releasedAt) / release);
}

// The next note's envelope as a curve, and a dot for each voice sounding at the point of its envelope it has reached.
void DrawEnvelope(SDL_Renderer *renderer, const Settings &settings, const std::array<SynthVoice, VOICE_COUNT> &voices)
{
    Frame(renderer, ENVELOPE_BOX);
    apu::Envelope envelope = EnvelopeOf(settings);
    float attack = Milliseconds(envelope.attack);
    float decay = DecayLength(envelope);
    float release = Milliseconds(envelope.release);
    float releasedAt = attack + decay + SUSTAIN_DRAWN_MILLISECONDS;
    float total = std::max(releasedAt + release, 1000.0f);
    float left = ENVELOPE_BOX.x + 6;
    float width = ENVELOPE_BOX.w - 12;
    float bottom = ENVELOPE_BOX.y + ENVELOPE_BOX.h - 8;
    float height = ENVELOPE_BOX.h - 24;
    auto pointAt = [&](float milliseconds, float level) {
        return SDL_FPoint{left + width * milliseconds / total, bottom - height * level};
    };

    // The phases' boundaries, and their names.
    const float boundaries[] = {attack, attack + decay, releasedAt};
    SDL_SetRenderDrawColor(renderer, 50, 60, 95, 255);
    for (float boundary : boundaries) {
        SDL_FPoint top = pointAt(boundary, 1.0f);
        SDL_RenderLine(renderer, top.x, top.y, top.x, bottom);
    }
    Text(renderer, pointAt(attack / 2.0f, 1.0f).x - 4, ENVELOPE_BOX.y + 4, "A", 140, 150, 190);
    Text(renderer, pointAt(attack + decay / 2.0f, 1.0f).x - 4, ENVELOPE_BOX.y + 4, "D", 140, 150, 190);
    Text(renderer, pointAt(attack + decay + SUSTAIN_DRAWN_MILLISECONDS / 2.0f, 1.0f).x - 4, ENVELOPE_BOX.y + 4, "S", 140, 150, 190);
    Text(renderer, pointAt(releasedAt + release / 2.0f, 1.0f).x - 4, ENVELOPE_BOX.y + 4, "R", 140, 150, 190);

    std::array<SDL_FPoint, CURVE_POINTS + 1> curve{};
    for (int point = 0; point <= CURVE_POINTS; point++) {
        float milliseconds = total * static_cast<float>(point) / static_cast<float>(CURVE_POINTS);
        curve[point] = pointAt(milliseconds, LevelAt(envelope, milliseconds, releasedAt));
    }
    SDL_SetRenderDrawColor(renderer, 255, 200, 90, 255);
    SDL_RenderLines(renderer, curve.data(), static_cast<int>(curve.size()));

    // Each voice on its own envelope, by the clock; a held note waits at the sustain.
    uint64_t now = SDL_GetTicks();
    for (const SynthVoice &synthVoice : voices) {
        if (!synthVoice.sounding)
            continue;
        float started = static_cast<float>(now - synthVoice.startedAt);
        float level = 0.0f;
        float drawnAt = 0.0f;
        if (synthVoice.key >= 0) {
            level = LevelAt(synthVoice.envelope, started, -1.0f);
            drawnAt = std::min(started, Milliseconds(synthVoice.envelope.attack) + DecayLength(synthVoice.envelope) + SUSTAIN_DRAWN_MILLISECONDS);
        } else {
            float released = static_cast<float>(synthVoice.releasedAt - synthVoice.startedAt);
            level = LevelAt(synthVoice.envelope, started, released);
            drawnAt = releasedAt + (started - released);
        }
        SDL_FPoint point = pointAt(std::min(drawnAt, total), level);
        SDL_FRect dot{point.x - 3, point.y - 3, 7, 7};
        SDL_SetRenderDrawColor(renderer, 120, 220, 255, 255);
        SDL_RenderFillRect(renderer, &dot);
    }
}

// One period of the waveform the next note plays (the noise's first period).
void DrawWaveform(SDL_Renderer *renderer, const WaveTable &table)
{
    constexpr SDL_FRect BOX = WAVEFORM_BOX;
    Frame(renderer, BOX);
    std::array<SDL_FPoint, 2 * CYCLE_SAMPLES + 1> line{};
    for (uint32_t index = 0; index < line.size(); index++) {
        float sample = static_cast<float>(table.samples[index / 2 % CYCLE_SAMPLES]) / 32768.0f;
        float x = BOX.x + 8 + (BOX.w - 16) * static_cast<float>(index) / static_cast<float>(line.size() - 1);
        line[index] = SDL_FPoint{x, BOX.y + BOX.h / 2 - sample * (BOX.h / 2 - 12)};
    }
    SDL_SetRenderDrawColor(renderer, 50, 60, 95, 255);
    SDL_RenderLine(renderer, BOX.x + 4, BOX.y + BOX.h / 2, BOX.x + BOX.w - 4, BOX.y + BOX.h / 2);
    SDL_SetRenderDrawColor(renderer, 140, 255, 160, 255);
    SDL_RenderLines(renderer, line.data(), static_cast<int>(line.size()));
}

// The eight keys, lit while held.
void DrawKeys(SDL_Renderer *renderer, const Settings &settings, const std::array<bool, 8> &held)
{
    for (size_t key = 0; key < KEYS.size(); key++) {
        SDL_FRect box{40 + 71.0f * static_cast<float>(key), KEYS_TOP, 64, 44};
        SDL_SetRenderDrawColor(renderer, held[key] ? 255 : 60, held[key] ? 200 : 70, held[key] ? 90 : 110, 255);
        SDL_RenderFillRect(renderer, &box);
        Uint8 shade = held[key] ? 20 : 230;
        int octave = settings.octave + (KEYS[key].semitone >= 12 ? 1 : 0);
        Text(renderer, box.x + 6, box.y + 8, std::string(KEYS[key].note) + std::to_string(octave), shade, shade, shade);
        Text(renderer, box.x + 6, box.y + 26, KEYS[key].button, shade, shade, shade);
    }
}

// One envelope setting on a slider: its name, the slider (value of maximum) and the value as text; returns the y after it.
float DrawLevel(float x, float y, const std::string &name, float value, float maximum, const std::string &shown)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::DrawText(x, y + 2, name, theme.text);
    ui::DrawSlider(ui::Rect{x + LABEL_WIDTH, y, SLIDER_WIDTH, 12}, value / maximum);
    ui::DrawText(x + LABEL_WIDTH + SLIDER_WIDTH + 12, y + 2, shown, theme.text);
    return y + READOUT_HEIGHT;
}

// The SDL drawings (the envelope, the waveform, the keys), then XODK UI's widgets over them: the headings, the next
// note's settings in a panel, and the buttons.
void Draw(SDL_Renderer *renderer, const Settings &settings, const std::array<WaveTable, 4> &tables, const std::array<SynthVoice, VOICE_COUNT> &voices,
          const std::array<bool, 8> &held, const ReleaseMeasurement &measurement)
{
    SDL_SetRenderDrawColor(renderer, 14, 16, 30, 255);
    SDL_RenderClear(renderer);
    DrawEnvelope(renderer, settings, voices);
    DrawWaveform(renderer, tables[static_cast<int>(settings.waveform)]);
    DrawKeys(renderer, settings, held);
    // SDL's renderer holds its draws until it presents: they go first, under the widgets.
    SDL_FlushRenderer(renderer);

    const ui::Theme &theme = ui::GetTheme();
    ui::BeginFrame();
    ui::DrawText(ENVELOPE_BOX.x, 10, "XODK audio synth", theme.accentPale, 2);
    if (settings.error.empty())
        ui::DrawText(ENVELOPE_BOX.x, 34, "Hardware voices: amplitude envelope, pitch, effect sends", theme.dimText);
    else
        ui::DrawText(ENVELOPE_BOX.x, 34, settings.error, theme.error);
    ui::DrawSectionHeading(ENVELOPE_BOX.x, ENVELOPE_BOX.y - 18, ENVELOPE_BOX.w, "Amplitude envelope (next note)");
    ui::DrawSectionHeading(WAVEFORM_BOX.x, WAVEFORM_BOX.y - 18, WAVEFORM_BOX.w, "Waveform", {}, WAVEFORM_NAMES[static_cast<int>(settings.waveform)]);

    // The next note's envelope on sliders at the left; the octave, the effect and the voices at the right.
    ui::Panel panel = ui::DrawPanel(ui::Rect{ENVELOPE_BOX.x - 12, PANEL_TOP, WAVEFORM_BOX.x + WAVEFORM_BOX.w - ENVELOPE_BOX.x + 24, PANEL_HEIGHT}, 10);
    apu::Envelope envelope = EnvelopeOf(settings);
    auto milliseconds = [](uint32_t units) {
        return std::to_string(static_cast<int>(Milliseconds(units) + 0.5f)) + " ms";
    };
    float y = panel.y;
    y = DrawLevel(panel.x, y, "Attack", settings.attack, MAX_ATTACK, milliseconds(envelope.attack));
    y = DrawLevel(panel.x, y, "Decay", settings.decay, MAX_DECAY, milliseconds(envelope.decay));
    y = DrawLevel(panel.x, y, "Sustain", settings.sustain, 255.0f, std::to_string(envelope.sustainLevel * 100 / 255) + " %");
    y = DrawLevel(panel.x, y, "Release", settings.release, MAX_RELEASE, milliseconds(envelope.release));
    float right = panel.x + panel.width / 2 + 8;
    ui::DrawText(right, panel.y + 4, "Octave", theme.text);
    ui::DrawSelector(right + LABEL_WIDTH - 12, panel.y, std::to_string(settings.octave), settings.octave > LOWEST_OCTAVE, settings.octave < HIGHEST_OCTAVE);
    ui::DrawText(right, panel.y + READOUT_HEIGHT + 4, "Effect", theme.text);
    ui::DrawText(right + LABEL_WIDTH, panel.y + READOUT_HEIGHT + 4, EFFECT_NAMES[static_cast<int>(settings.effect)], theme.accentLight);
    int sounding = 0;
    for (const SynthVoice &synthVoice : voices)
        sounding += synthVoice.sounding ? 1 : 0;
    ui::DrawText(right, panel.y + 2 * READOUT_HEIGHT + 4, "Voices sounding: " + std::to_string(sounding) + " of " + std::to_string(VOICE_COUNT), theme.text);
    y += 4;
    ui::DrawText(panel.x, y, "Changes apply to the next note: a playing voice keeps its envelope.", theme.dimText);
    if (measurement.measured) {
        std::string release = "Last release: set to " + std::to_string(static_cast<int>(measurement.setMilliseconds + 0.5f)) + " ms, the voice stopped after "
                              + std::to_string(measurement.endedAfterMilliseconds) + " ms";
        ui::DrawText(panel.x, y + 16, release, theme.accentLight);
    }

    // The notes' buttons are on the keys; the rest in two rows of hints.
    ui::Rect screen = ui::GetScreenArea();
    ui::DrawHints(ENVELOPE_BOX.x, screen.h - 2 * HINTS_ROW_HEIGHT - 8,
                  {{ui::ArrowGlyph(ui::ButtonShape::LEFT_RIGHT), "WAVEFORM"},
                   {ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "OCTAVE"},
                   {ui::GamepadGlyph(Button::START), "EFFECT"},
                   {ui::GamepadGlyph(Button::BACK), "END"}});
    ui::DrawHints(ENVELOPE_BOX.x, screen.h - HINTS_ROW_HEIGHT - 8,
                  {{ui::PillGlyph("LEFT STICK"), "ATTACK, DECAY"}, {ui::PillGlyph("RIGHT STICK"), "SUSTAIN, RELEASE"}});
    ui::EndFrame();
    SDL_RenderPresent(renderer);
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("audio_synth: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Audio Synth", message.c_str(), nullptr) &&
        xodk::graphics::video::SetMode(WIDTH, HEIGHT, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ)) {
        xodk::debug::screen::Print("%s\n", message.c_str());
        SDL_Delay(10000);
    }
    SDL_Quit();
    return 1;
}

// The key a gamepad button plays, or -1.
int KeyOfButton(Uint8 button)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return 0;
    case SDL_GAMEPAD_BUTTON_EAST:
        return 1;
    case SDL_GAMEPAD_BUTTON_WEST:
        return 2;
    case SDL_GAMEPAD_BUTTON_NORTH:
        return 3;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return 4;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return 5;
    default:
        return -1;
    }
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        return Fail("SDL_Init");
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Audio Synth", WIDTH, HEIGHT, 0, &window, &renderer))
        return Fail("Window or renderer");
    SDL_SetRenderVSync(renderer, 1);
    // The headings, the settings and the buttons are XODK UI's widgets over SDL's frame.
    if (!ui::OpenOverlay())
        SDL_Log("audio_synth: the widgets did not open");
    if (apu::Initialize() != apu::Result::SUCCESS)
        return Fail("APU");

    static std::array<WaveTable, 4> tables;
    MakeWaveTables(tables);
    static std::array<SynthVoice, VOICE_COUNT> voices;
    for (SynthVoice &synthVoice : voices) {
        synthVoice.created = apu::CreateVoice(synthVoice.voice, {VOICE_RATE, 1, 2, apu::Codec::PCM, apu::VoiceType::STATIC_2D}) == apu::Result::SUCCESS;
        // Eight notes at full scale fit in the mix without clipping.
        if (synthVoice.created)
            static_cast<void>(apu::SetMasterGain(synthVoice.voice, 0.3f));
    }
    Settings settings;
    apu::EffectParameters echo = apu::DefaultEffectParameters(apu::EffectType::ECHO);
    echo.echo = apu::EchoParameters{50.0f, 45.0f, 320.0f, 480.0f, true};
    Check(settings, "Echo", apu::AddEffect(apu::EffectChain::SUBMIX_1, echo, &settings.echo));
    ApplyEffect(settings);
    SDL_Log("audio_synth: %d voices ready", static_cast<int>(std::count_if(voices.begin(), voices.end(), [](const SynthVoice &synthVoice) {
                return synthVoice.created;
            })));

    SDL_Gamepad *gamepad = nullptr;
    std::array<bool, 8> held{};
    ReleaseMeasurement measurement;
    uint64_t lastFrame = SDL_GetTicks();
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr) {
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
                int key = KeyOfButton(event.gbutton.button);
                if (key >= 0 && held[key]) {
                    held[key] = false;
                    ReleaseNote(voices, settings, key);
                }
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                Uint8 button = event.gbutton.button;
                int key = KeyOfButton(button);
                if (key >= 0 && !held[key]) {
                    settings.error.clear();
                    held[key] = true;
                    PlayNote(voices, tables, settings, key);
                } else if (button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
                    int count = static_cast<int>(Waveform::COUNT);
                    int step = button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? 1 : count - 1;
                    settings.waveform = static_cast<Waveform>((static_cast<int>(settings.waveform) + step) % count);
                } else if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
                    int step = button == SDL_GAMEPAD_BUTTON_DPAD_UP ? 1 : -1;
                    settings.octave = std::clamp(settings.octave + step, LOWEST_OCTAVE, HIGHEST_OCTAVE);
                } else if (button == SDL_GAMEPAD_BUTTON_START) {
                    settings.error.clear();
                    settings.effect = static_cast<EffectSend>((static_cast<int>(settings.effect) + 1) % static_cast<int>(EffectSend::COUNT));
                    ApplyEffect(settings);
                } else if (button == SDL_GAMEPAD_BUTTON_BACK) {
                    running = false;
                }
            }
        }

        uint64_t now = SDL_GetTicks();
        float seconds = static_cast<float>(now - lastFrame) / 1000.0f;
        lastFrame = now;
        if (gamepad != nullptr) {
            // The triggers play the last two keys, pressed past half way.
            const SDL_GamepadAxis triggers[] = {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
            for (int trigger = 0; trigger < 2; trigger++) {
                int key = 6 + trigger;
                bool pressed = SDL_GetGamepadAxis(gamepad, triggers[trigger]) > 16384;
                if (pressed && !held[key]) {
                    settings.error.clear();
                    held[key] = true;
                    PlayNote(voices, tables, settings, key);
                } else if (!pressed && held[key]) {
                    held[key] = false;
                    ReleaseNote(voices, settings, key);
                }
            }
            Steer(settings.attack, SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX), MAX_ATTACK / 2.0f, seconds, MAX_ATTACK);
            Steer(settings.decay, static_cast<int16_t>(-SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY) - 1), MAX_DECAY / 2.0f, seconds, MAX_DECAY);
            Steer(settings.sustain, SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTX), 255.0f / 2.0f, seconds, 255.0f);
            Steer(settings.release, static_cast<int16_t>(-SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTY) - 1), MAX_RELEASE / 2.0f, seconds,
                  MAX_RELEASE);
        }
        UpdateVoices(voices, settings, measurement);
        Draw(renderer, settings, tables, voices, held, measurement);
    }

    for (SynthVoice &synthVoice : voices) {
        if (synthVoice.created)
            apu::DestroyVoice(synthVoice.voice);
    }
    if (settings.echo.identifier != 0)
        static_cast<void>(apu::RemoveEffect(settings.echo));
    static_cast<void>(apu::DisableReverb());
    apu::Shutdown();
    ui::Close();
    SDL_Quit();
    return 0;
}
