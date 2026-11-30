// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's synthesiser and music (sound.hpp). The effects are mixed in floats on SDL's audio thread, from:
// - grains: short sounds of a tone (a phasor turned each sample, so no sine per sample) and low-passed noise, with a
//   decay and a place between the ears. The rain is grains, all of them dull, none ringing: drop ticks (noise
//   low-passed at 0.8-2 kHz, a few milliseconds, many a second as the rain level says), softer and lower splashes on
//   the puddles, and drips from a gutter, a fire escape and an AC unit (a low "tok"), over a bed of noise filtered to
//   200 Hz - 1.8 kHz that breathes slowly, different in each ear;
// - the sign: 60 Hz, 120 Hz and 180 Hz plus a clipped 120 Hz buzz following its brightness; crackles are bursts of
//   sparse high-passed clicks; a pop is a click and a 180 Hz thump, the clunk a 55 Hz thump. They come from where the
//   sign is (SetSignPlace);
// - thunder: a bright crack (on the strike's first strobe, smaller ones on later strobes) with up to four aftershocks in
//   its first 0.3 s, and a rumble of noise low-passed below
//   about 200 Hz with a 250-600 Hz roll on top (which a television's speakers can play), rising in a fifth of a second,
//   swelling and fading over several seconds.
// The music is SDL_mixer's: one track streamed from the file and looped, its gain ducked under thunder.

#include "sound.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_mixer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <xodk.hpp>
#include <string>

namespace neon_alley {

namespace {

constexpr int SAMPLE_RATE = 48000;
constexpr float SAMPLE_SECONDS = 1.0f / SAMPLE_RATE;
constexpr float TWO_PI = 2.0f * std::numbers::pi_v<float>;

// The voices' levels in the mix (full scale 1).
constexpr float BED_LEVEL = 0.1f;
constexpr float DROP_LEVEL = 0.22f;
constexpr float SPLASH_LEVEL = 0.15f;
constexpr float DRIP_LEVEL = 0.25f;
constexpr float HUM_LEVEL = 0.05f;
constexpr float CRACKLE_LEVEL = 0.22f;
constexpr float POP_LEVEL = 0.3f;
constexpr float CLUNK_LEVEL = 0.45f;
constexpr float CRACK_LEVEL = 0.45f;
constexpr float RUMBLE_LEVEL = 0.75f;

// Drops and splashes a second at full rain.
constexpr float DROPS_PER_SECOND = 160.0f;
constexpr float SPLASHES_PER_SECOND = 16.0f;

// --- Building blocks

// The coefficient of a one-pole low-pass filter at cutoff Hz.
float LowPassCoefficient(float cutoff)
{
    return 1.0f - std::exp(-TWO_PI * cutoff * SAMPLE_SECONDS);
}

// How much a level keeps each sample to fall to 1/1000 in seconds.
float DecayPerSample(float seconds)
{
    return std::exp(std::log(0.001f) / (seconds * SAMPLE_RATE));
}

struct LowPass {
    float coefficient;
    float state;

    float Run(float input)
    {
        state += coefficient * (input - state);
        return state;
    }
};

// A fast random source for the audio thread (xorshift32).
struct Random {
    uint32_t state;

    uint32_t Next()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    // -1 to 1.
    float Noise()
    {
        return static_cast<float>(static_cast<int32_t>(Next())) / 2147483648.0f;
    }

    // 0 to 1.
    float Unit()
    {
        return static_cast<float>(Next() >> 8) / 16777216.0f;
    }

    float Between(float a, float b)
    {
        return a + (b - a) * Unit();
    }
};

// A short tone: a phasor (real, imaginary) turned by (cosine, sine) each sample, a level that decays, a share of
// noise, and its gain in each ear.
struct Grain {
    float real;
    float imaginary;
    float cosine;
    float sine;
    float level;
    float decay;
    float noise;      // the share of noise, 0 (a tone) to 1 (noise alone)
    float smoothing;  // the noise's one-pole low-pass coefficient
    float smoothed;   // its state
    float left;
    float right;
};

constexpr int GRAINS = 40;

// A burst of the sign's sound: a level that decays, and a thump's phase and frequency or a crackle's click density.
struct Burst {
    float level;
    float decay;
    float phase;
    float frequency;
    float density;
};

constexpr int BURSTS = 12;

// A place drips fall from: its side in the stereo field, its pitch, its mean interval, and when it drips next.
struct DripSource {
    float pan;
    float frequency;
    float period;
    float untilNext;
};

// --- The synthesiser's state (the stream's lock guards it)

struct Synthesiser {
    Random random{0x2001u};
    float effectsVolume = 0.9f;
    float rainLevel = 0.7f;

    // The rain's bed: per ear, a low-pass for its top and one for its bottom, and its slow breathing.
    std::array<LowPass, 2> bedTop{{{LowPassCoefficient(1800.0f), 0.0f}, {LowPassCoefficient(1800.0f), 0.0f}}};
    std::array<LowPass, 2> bedBottom{{{LowPassCoefficient(200.0f), 0.0f}, {LowPassCoefficient(200.0f), 0.0f}}};
    float bedPhase = 0.0f;

    std::array<Grain, GRAINS> grains{};
    std::array<DripSource, 3> drips{{{-0.7f, 420.0f, 1.3f, 0.4f}, {0.6f, 560.0f, 0.9f, 0.7f}, {0.2f, 480.0f, 1.7f, 1.1f}}};

    float humPhase = 0.0f;
    float humLevel = 0.0f;
    float humTarget = 0.0f;
    std::array<Burst, BURSTS> crackles{};
    std::array<Burst, BURSTS> thumps{};
    LowPass crackleHighPass{LowPassCoefficient(1500.0f), 0.0f};
    // Where the sign is heard: its loudness and side (SetSignPlace), and the ears' gains in use, which follow them.
    float signLoudness = 0.0f;
    float signPan = 0.0f;
    float signLeft = 0.0f;
    float signRight = 0.0f;

    // Thunder: the crack's level, decay and strength, the aftershocks still to come (samples until each), the rumble.
    float crackLevel = 0.0f;
    float crackDecay = 1.0f;
    float crackStrength = 0.0f;
    std::array<int, 4> aftershocks{};
    LowPass crackFilter{LowPassCoefficient(5000.0f), 0.0f};
    float rumbleLevel = 0.0f;
    float rumbleTarget = 0.0f;
    float rumbleDecay = 1.0f;
    float rumbleSwell = 1.0f;
    float swellTarget = 1.0f;
    LowPass rumbleFirst{LowPassCoefficient(220.0f), 0.0f};
    LowPass rumbleSecond{LowPassCoefficient(160.0f), 0.0f};
    LowPass rollTop{LowPassCoefficient(600.0f), 0.0f};
    LowPass rollBottom{LowPassCoefficient(250.0f), 0.0f};

    // The thunder's latency: when PlayThunder asked (SDL ticks in nanoseconds, 0 when nothing is waiting), and the
    // offset measured when the mixer first ran after it (-1 when taken).
    Uint64 thunderAsked = 0;
    int thunderOffset = -1;
    // The output's loudness since TakeEffectsLevels: the sum of squares, the samples and the peak.
    double sumOfSquares = 0.0;
    int levelSamples = 0;
    float peak = 0.0f;

    int mixes = 0;
};

Synthesiser synthesiser;
// One device buffer's length in nanoseconds (the audio the device holds ahead of what is mixed now).
Uint64 deviceBufferNanoseconds = 0;
// The device's buffer, small so that a sound asked for on a frame is heard on it.
constexpr const char *DEVICE_SAMPLE_FRAMES = "512";
// The effects' stream, and the music's mixer, file and track; null without them.
SDL_AudioStream *stream = nullptr;
MIX_Mixer *musicMixer = nullptr;
MIX_Audio *musicAudio = nullptr;
MIX_Track *musicTrack = nullptr;
// Why the music did not start; empty when it plays.
std::string musicError;
// The music's volume (the option) and how far it is ducked under thunder now (0 to 1).
float musicVolume = 0.45f;
float musicDuck = 0.0f;

// --- Grains

// Starts a grain in the quietest slot: frequency Hz, falling to 1/1000 in seconds, noise its share of noise, pan -1
// (left) to 1 (right); the noise is low-passed at cutoff Hz.
void StartGrain(Synthesiser &mix, float frequency, float seconds, float level, float noise, float cutoff, float pan)
{
    auto quietest = std::min_element(mix.grains.begin(), mix.grains.end(), [](const Grain &a, const Grain &b) {
        return a.level < b.level;
    });
    float angle = TWO_PI * frequency * SAMPLE_SECONDS;
    *quietest = Grain{0.0f, 1.0f, std::cos(angle), std::sin(angle), level, DecayPerSample(seconds), noise, LowPassCoefficient(cutoff), 0.0f,
                      std::sqrt(0.5f * (1.0f - pan)), std::sqrt(0.5f * (1.0f + pan))};
}

// A drip: a short, low "tok", half tone and half dull noise.
void StartDrip(Synthesiser &mix, const DripSource &source)
{
    float frequency = source.frequency * mix.random.Between(0.9f, 1.1f);
    StartGrain(mix, frequency, 0.045f, DRIP_LEVEL, 0.5f, 900.0f, source.pan);
}

// Starts the rain's grains due this sample.
void SpawnRain(Synthesiser &mix)
{
    if (mix.random.Unit() < mix.rainLevel * DROPS_PER_SECOND * SAMPLE_SECONDS) {
        float level = DROP_LEVEL * mix.random.Between(0.3f, 1.0f);
        StartGrain(mix, 0.0f, mix.random.Between(0.003f, 0.008f), level, 1.0f, mix.random.Between(800.0f, 2000.0f), mix.random.Noise());
    }
    if (mix.random.Unit() < mix.rainLevel * SPLASHES_PER_SECOND * SAMPLE_SECONDS) {
        float frequency = mix.random.Between(200.0f, 600.0f);
        float level = SPLASH_LEVEL * mix.random.Between(0.4f, 1.0f);
        StartGrain(mix, frequency, mix.random.Between(0.03f, 0.06f), level, 0.6f, 1200.0f, mix.random.Noise() * 0.8f);
    }
    for (DripSource &source : mix.drips) {
        source.untilNext -= SAMPLE_SECONDS;
        if (source.untilNext > 0.0f)
            continue;
        StartDrip(mix, source);
        source.untilNext = source.period * mix.random.Between(0.7f, 1.4f);
    }
}

// The grains' sum this sample, added to each ear.
void MixGrains(Synthesiser &mix, float &left, float &right)
{
    for (Grain &grain : mix.grains) {
        if (grain.level < 0.0005f)
            continue;
        float real = grain.real * grain.cosine - grain.imaginary * grain.sine;
        grain.imaginary = grain.real * grain.sine + grain.imaginary * grain.cosine;
        grain.real = real;
        grain.smoothed += grain.smoothing * (mix.random.Noise() - grain.smoothed);
        float sample = grain.level * (grain.imaginary * (1.0f - grain.noise) + grain.smoothed * 2.5f * grain.noise);
        left += sample * grain.left;
        right += sample * grain.right;
        grain.level *= grain.decay;
    }
}

// Starts a burst in the quietest slot of bursts.
void StartBurst(std::array<Burst, BURSTS> &bursts, const Burst &burst)
{
    auto quietest = std::min_element(bursts.begin(), bursts.end(), [](const Burst &a, const Burst &b) {
        return a.level < b.level;
    });
    *quietest = burst;
}

// --- Mixing

// The rain's bed this sample, added to each ear: band-passed noise breathing slowly.
void MixBed(Synthesiser &mix, float &left, float &right)
{
    mix.bedPhase = std::fmod(mix.bedPhase + TWO_PI * 0.13f * SAMPLE_SECONDS, TWO_PI);
    float breath = BED_LEVEL * mix.rainLevel * (0.8f + 0.2f * std::sin(mix.bedPhase));
    float ears[2];
    for (size_t ear = 0; ear < 2; ear++) {
        float top = mix.bedTop[ear].Run(mix.random.Noise());
        ears[ear] = (top - mix.bedBottom[ear].Run(top)) * breath * 3.0f;
    }
    left += ears[0];
    right += ears[1];
}

// The sign's hum, crackles and thumps this sample (before its place is applied).
float MixSign(Synthesiser &mix)
{
    mix.humLevel += (mix.humTarget - mix.humLevel) * 0.0008f;
    mix.humPhase = std::fmod(mix.humPhase + TWO_PI * 60.0f * SAMPLE_SECONDS, TWO_PI);
    float hum = std::sin(mix.humPhase) + 0.6f * std::sin(2.0f * mix.humPhase) + 0.3f * std::sin(3.0f * mix.humPhase);
    hum += 0.25f * std::clamp(3.0f * std::sin(2.0f * mix.humPhase), -1.0f, 1.0f);
    float sign = hum * HUM_LEVEL * mix.humLevel;
    float crackle = 0.0f;
    for (Burst &burst : mix.crackles) {
        if (burst.level < 0.001f)
            continue;
        if (mix.random.Unit() < burst.density)
            crackle += burst.level * mix.random.Noise() * 4.0f;
        burst.level *= burst.decay;
    }
    crackle -= mix.crackleHighPass.Run(crackle);
    sign += crackle * CRACKLE_LEVEL;
    for (Burst &burst : mix.thumps) {
        if (burst.level < 0.001f)
            continue;
        burst.phase = std::fmod(burst.phase + TWO_PI * burst.frequency * SAMPLE_SECONDS, TWO_PI);
        sign += burst.level * std::sin(burst.phase);
        burst.level *= burst.decay;
    }
    return sign;
}

// Thunder this sample.
float MixThunder(Synthesiser &mix)
{
    for (int &aftershock : mix.aftershocks) {
        if (aftershock <= 0)
            continue;
        if (--aftershock == 0)
            mix.crackLevel = std::max(mix.crackLevel, mix.crackStrength * mix.random.Between(0.4f, 0.8f));
    }
    float crack = mix.crackFilter.Run(mix.random.Noise()) * mix.crackLevel * CRACK_LEVEL * 2.0f;
    mix.crackLevel *= mix.crackDecay;

    mix.rumbleLevel += (mix.rumbleTarget - mix.rumbleLevel) * 0.0001f;
    mix.rumbleTarget *= mix.rumbleDecay;
    if (mix.random.Unit() < 1.5f * SAMPLE_SECONDS)
        mix.swellTarget = mix.random.Between(0.4f, 1.3f);
    mix.rumbleSwell += (mix.swellTarget - mix.rumbleSwell) * 0.00005f;
    float noise = mix.random.Noise();
    float low = mix.rumbleSecond.Run(mix.rumbleFirst.Run(noise)) * 9.0f;
    float rollTop = mix.rollTop.Run(noise);
    float roll = (rollTop - mix.rollBottom.Run(rollTop)) * 1.2f;
    return crack + (low + roll) * mix.rumbleLevel * mix.rumbleSwell * RUMBLE_LEVEL;
}

// The mix's limiter: unchanged up to KNEE, then bent smoothly towards a ceiling of 0.9, so loud thunder never clips.
constexpr float KNEE = 0.6f;
constexpr float CEILING = 0.9f;

float SoftClip(float sample)
{
    float magnitude = std::fabs(sample);
    if (magnitude <= KNEE)
        return sample;
    float over = (magnitude - KNEE) / (CEILING - KNEE);
    float bent = KNEE + (CEILING - KNEE) * std::tanh(over);
    return sample < 0.0f ? -bent : bent;
}

// SDL's stream callback: mixes the bytes SDL asks for (the stream is locked while it runs).
void SDLCALL Mix(void *, SDL_AudioStream *audioStream, int additionalBytes, int)
{
    constexpr int CHUNK_FRAMES = 512;
    std::array<float, CHUNK_FRAMES * 2> samples;
    Synthesiser &mix = synthesiser;
    if (mix.thunderAsked != 0) {
        mix.thunderOffset = static_cast<int>((SDL_GetTicksNS() - mix.thunderAsked + deviceBufferNanoseconds) / 1000000);
        mix.thunderAsked = 0;
    }
    // Equal-power panning of the sign, eased towards where it is now.
    float leftTarget = mix.signLoudness * std::sqrt(0.5f * (1.0f - mix.signPan));
    float rightTarget = mix.signLoudness * std::sqrt(0.5f * (1.0f + mix.signPan));
    mix.signLeft += (leftTarget - mix.signLeft) * 0.3f;
    mix.signRight += (rightTarget - mix.signRight) * 0.3f;
    int frames = additionalBytes / static_cast<int>(2 * sizeof(float));
    while (frames > 0) {
        int count = std::min(frames, CHUNK_FRAMES);
        for (int frame = 0; frame < count; frame++) {
            float left = 0.0f;
            float right = 0.0f;
            SpawnRain(mix);
            MixGrains(mix, left, right);
            MixBed(mix, left, right);
            float sign = MixSign(mix);
            float thunder = MixThunder(mix);
            left = (left + sign * mix.signLeft + thunder) * mix.effectsVolume;
            right = (right + sign * mix.signRight + thunder) * mix.effectsVolume;
            left = SoftClip(left);
            right = SoftClip(right);
            samples[static_cast<size_t>(frame * 2)] = left;
            samples[static_cast<size_t>(frame * 2 + 1)] = right;
            mix.sumOfSquares += static_cast<double>(left * left + right * right);
            mix.peak = std::max({mix.peak, std::fabs(left), std::fabs(right)});
        }
        SDL_PutAudioStreamData(audioStream, samples.data(), count * static_cast<int>(2 * sizeof(float)));
        mix.levelSamples += count * 2;
        frames -= count;
    }
    mix.mixes++;
}

// Runs change on the synthesiser under the stream's lock (nothing without audio).
template <typename Change>
void WithSynthesiser(Change change)
{
    if (stream == nullptr)
        return;
    SDL_LockAudioStream(stream);
    change(synthesiser);
    SDL_UnlockAudioStream(stream);
}

// --- The music

void ApplyMusicGain()
{
    if (musicTrack != nullptr)
        MIX_SetTrackGain(musicTrack, musicVolume * (1.0f - 0.6f * musicDuck));
}

// Records why the music did not start (step, SDL's error) in musicError and prints it with what D: is; returns false.
bool FailMusic(const char *step)
{
    musicError = std::string(step) + ": " + SDL_GetError();
    std::printf("neon_alley: no music: %s (%s)\n", musicError.c_str(), xodk::console::storage::DescribeTitleDrive());
    return false;
}

// Loads the track (streamed from the file, not decoded ahead) and plays it looping; false, with the reason printed and
// kept in musicError. The effects play whether it starts or not.
bool StartMusic(const char *path)
{
    if (!MIX_Init())
        return FailMusic("SDL_mixer");
    musicMixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (musicMixer == nullptr)
        return FailMusic("the mixer");
    musicAudio = MIX_LoadAudio(musicMixer, path, false);
    std::printf("neon_alley: music file %s: %s\n", path, musicAudio != nullptr ? "opened" : SDL_GetError());
    if (musicAudio == nullptr)
        return FailMusic(path);
    musicTrack = MIX_CreateTrack(musicMixer);
    if (musicTrack == nullptr || !MIX_SetTrackAudio(musicTrack, musicAudio))
        return FailMusic("the track");
    ApplyMusicGain();
    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, -1);
    bool playing = MIX_PlayTrack(musicTrack, options);
    SDL_DestroyProperties(options);
    if (!playing)
        return FailMusic("playing");
    std::printf("neon_alley: music started at %lu ms\n", static_cast<unsigned long>(SDL_GetTicks()));
    return true;
}

}  // namespace

bool StartSound(const char *musicPath)
{
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::printf("neon_alley: no audio: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, DEVICE_SAMPLE_FRAMES);
    SDL_AudioSpec spec{SDL_AUDIO_F32, 2, SAMPLE_RATE};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Mix, nullptr);
    if (stream == nullptr) {
        std::printf("neon_alley: no audio stream: %s\n", SDL_GetError());
        return false;
    }
    SDL_AudioSpec deviceSpec{};
    int deviceFrames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &deviceSpec, &deviceFrames) && deviceSpec.freq > 0)
        deviceBufferNanoseconds = static_cast<Uint64>(deviceFrames) * SDL_NS_PER_SECOND / static_cast<Uint64>(deviceSpec.freq);
    std::printf("neon_alley: audio device buffer %d frames at %d Hz\n", deviceFrames, deviceSpec.freq);
    if (!SDL_ResumeAudioStreamDevice(stream))
        return false;
    std::printf("neon_alley: effects (rain, thunder, sign) started at %lu ms\n", static_cast<unsigned long>(SDL_GetTicks()));
    if (StartMusic(musicPath))
        std::printf("neon_alley: music %s\n", musicPath);
    return true;
}

const std::string &GetMusicError()
{
    return musicError;
}

void StopSound()
{
    if (musicTrack != nullptr)
        MIX_DestroyTrack(musicTrack);
    if (musicAudio != nullptr)
        MIX_DestroyAudio(musicAudio);
    if (musicMixer != nullptr)
        MIX_DestroyMixer(musicMixer);
    musicTrack = nullptr;
    musicAudio = nullptr;
    musicMixer = nullptr;
    MIX_Quit();
    if (stream != nullptr)
        SDL_DestroyAudioStream(stream);
    stream = nullptr;
}

void UpdateSound(float seconds)
{
    if (musicDuck <= 0.001f)
        return;
    musicDuck *= std::exp(-seconds / 2.5f);
    ApplyMusicGain();
}

void SetMusicVolume(float volume)
{
    musicVolume = std::clamp(volume, 0.0f, 1.0f);
    ApplyMusicGain();
}

void SetEffectsVolume(float volume)
{
    WithSynthesiser([volume](Synthesiser &mix) {
        mix.effectsVolume = std::clamp(volume, 0.0f, 1.0f);
    });
}

void SetRainLevel(float level)
{
    WithSynthesiser([level](Synthesiser &mix) {
        mix.rainLevel = std::clamp(level, 0.0f, 1.0f);
    });
}

void PlayThunder(float strength)
{
    WithSynthesiser([strength](Synthesiser &mix) {
        mix.thunderAsked = SDL_GetTicksNS();
        mix.crackStrength = strength * strength;
        mix.crackLevel = std::max(mix.crackLevel, mix.crackStrength);
        mix.crackDecay = DecayPerSample(0.3f + 0.3f * (1.0f - strength));
        for (int &aftershock : mix.aftershocks)
            aftershock = mix.random.Unit() < 0.7f ? static_cast<int>(mix.random.Between(0.04f, 0.3f) * SAMPLE_RATE) : 0;
        mix.rumbleTarget = std::max(mix.rumbleTarget, 0.5f + 0.5f * strength);
        mix.rumbleDecay = DecayPerSample(12.0f + 4.0f * (1.0f - strength));
        mix.rumbleSwell = 1.0f;
    });
    musicDuck = std::max(musicDuck, 0.4f + 0.6f * strength);
    ApplyMusicGain();
}

void PlayThunderCrack(float strength)
{
    WithSynthesiser([strength](Synthesiser &mix) {
        mix.crackLevel = std::max(mix.crackLevel, 0.6f * strength * strength);
    });
}

int TakeThunderOffset()
{
    int offset = -1;
    WithSynthesiser([&offset](Synthesiser &mix) {
        offset = mix.thunderOffset;
        mix.thunderOffset = -1;
    });
    return offset;
}

EffectsLevels TakeEffectsLevels()
{
    EffectsLevels levels{0.0f, 0.0f};
    WithSynthesiser([&levels](Synthesiser &mix) {
        if (mix.levelSamples > 0)
            levels.rms = static_cast<float>(std::sqrt(mix.sumOfSquares / mix.levelSamples));
        levels.peak = mix.peak;
        mix.sumOfSquares = 0.0;
        mix.levelSamples = 0;
        mix.peak = 0.0f;
    });
    return levels;
}

void PlayIgnitionClunk()
{
    WithSynthesiser([](Synthesiser &mix) {
        StartBurst(mix.thumps, Burst{CLUNK_LEVEL, DecayPerSample(0.35f), 0.0f, 55.0f, 0.0f});
        StartBurst(mix.crackles, Burst{1.0f, DecayPerSample(0.05f), 0.0f, 0.0f, 0.3f});
    });
}

void PlayCrackle(float strength)
{
    WithSynthesiser([strength](Synthesiser &mix) {
        float seconds = mix.random.Between(0.03f, 0.15f);
        StartBurst(mix.crackles, Burst{strength, DecayPerSample(seconds), 0.0f, 0.0f, 0.02f + 0.08f * strength});
    });
}

void PlayPop()
{
    WithSynthesiser([](Synthesiser &mix) {
        StartBurst(mix.thumps, Burst{POP_LEVEL, DecayPerSample(0.06f), 0.0f, 180.0f, 0.0f});
        StartBurst(mix.crackles, Burst{1.0f, DecayPerSample(0.02f), 0.0f, 0.0f, 0.5f});
    });
}

void SetSignHum(float level)
{
    WithSynthesiser([level](Synthesiser &mix) {
        mix.humTarget = std::clamp(level, 0.0f, 1.0f);
    });
}

void SetSignPlace(float loudness, float pan)
{
    WithSynthesiser([loudness, pan](Synthesiser &mix) {
        mix.signLoudness = std::clamp(loudness, 0.0f, 1.0f);
        mix.signPan = std::clamp(pan, -1.0f, 1.0f);
    });
}

int CountMixes()
{
    int mixes = 0;
    WithSynthesiser([&mixes](Synthesiser &mix) {
        mixes = mix.mixes;
    });
    return mixes;
}

}  // namespace neon_alley
