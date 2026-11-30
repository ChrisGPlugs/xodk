// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL_mixer's MIDI decoder on TinySoundFont (src/engines/sdl3/mixer/sdl_mixer_soundfont.cpp): it is listed as
// TINYSOUNDFONT; the audio_midi sample's MIDI file plays for 2 s with the sample's SoundFont and makes sound; the same
// file wrapped as a RIFF MIDI file loads too; seeking and SDL_mixer's loops work; and a missing or invalid SoundFont
// fails with an error that names it. Each check prints PASS or FAIL to the debug output ("sdl_midi: PASS ..."), and the
// status screen (tests/common/test_status.hpp) shows the progress.

#include <SDL3/SDL.h>
#include <SDL3/SDL_mixer.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <xodk.hpp>
#include <string>
#include <vector>

#include "test_status.hpp"

namespace status = tests::status;

namespace {

int failures = 0;

void Report(const char *verdict, const std::string &check, const std::string &detail)
{
    status::Verdict shown = status::Verdict::INFO;
    if (std::strcmp(verdict, "PASS") == 0)
        shown = status::Verdict::PASS;
    else if (std::strcmp(verdict, "FAIL") == 0)
        shown = status::Verdict::FAIL;
    else if (std::strcmp(verdict, "SKIP") == 0)
        shown = status::Verdict::SKIP;
    status::Report(shown, "sdl_midi: %s %s %s\n", verdict, check.c_str(), detail.c_str());
}

void Check(bool passed, const std::string &check, const std::string &detail)
{
    if (!passed)
        failures++;
    Report(passed ? "PASS" : "FAIL", check, detail);
}

constexpr unsigned char MIDI_FILE[] = {
#embed "../../sdk/samples/audio/audio_midi/assets/midi.mid"
};
constexpr unsigned char SOUNDFONT_FILE[] = {
#embed "../../sdk/samples/audio/audio_midi/assets/TimGM6mb.sf2"
};

// SDL_mixer's SoundFont properties (its FluidSynth decoder's names, which XODK's decoder reads).
constexpr const char *SOUNDFONT_STREAM_PROPERTY = "SDL_mixer.decoder.fluidsynth.soundfont_iostream";
constexpr const char *SOUNDFONT_PATH_PROPERTY = "SDL_mixer.decoder.fluidsynth.soundfont_path";

constexpr const char *DECODER_NAME = "TINYSOUNDFONT";

// How the SoundFont is given to a load.
enum class SoundFontSource : uint8_t { EMBEDDED, NONE, MISSING_PATH, NOT_A_SOUNDFONT };

// Loads midi with the SoundFont from source; null, with SDL_GetError set, when the load fails.
MIX_Audio *LoadMIDI(MIX_Mixer *mixer, const std::vector<unsigned char> &midi, SoundFontSource source)
{
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, MIX_PROP_AUDIO_LOAD_IOSTREAM_POINTER, SDL_IOFromConstMem(midi.data(), midi.size()));
    SDL_SetBooleanProperty(properties, MIX_PROP_AUDIO_LOAD_CLOSEIO_BOOLEAN, true);
    SDL_SetPointerProperty(properties, MIX_PROP_AUDIO_LOAD_PREFERRED_MIXER_POINTER, mixer);
    if (source == SoundFontSource::EMBEDDED)
        SDL_SetPointerProperty(properties, SOUNDFONT_STREAM_PROPERTY, SDL_IOFromConstMem(SOUNDFONT_FILE, sizeof(SOUNDFONT_FILE)));
    else if (source == SoundFontSource::NOT_A_SOUNDFONT)
        SDL_SetPointerProperty(properties, SOUNDFONT_STREAM_PROPERTY, SDL_IOFromConstMem(MIDI_FILE, sizeof(MIDI_FILE)));
    else if (source == SoundFontSource::MISSING_PATH)
        SDL_SetStringProperty(properties, SOUNDFONT_PATH_PROPERTY, "D:\\missing.sf2");
    MIX_Audio *audio = MIX_LoadAudioWithProperties(properties);
    SDL_DestroyProperties(properties);
    return audio;
}

std::vector<unsigned char> StandardMIDIFile()
{
    return {MIDI_FILE, MIDI_FILE + sizeof(MIDI_FILE)};
}

// The MIDI file wrapped as a RIFF MIDI file: "RIFF", size, "RMID", then a "data" chunk holding the Standard MIDI file.
std::vector<unsigned char> RIFFMIDIFile()
{
    auto littleEndian = [](std::vector<unsigned char> &bytes, uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<unsigned char>(value >> shift));
    };
    std::vector<unsigned char> file = {'R', 'I', 'F', 'F'};
    littleEndian(file, static_cast<uint32_t>(4 + 8 + sizeof(MIDI_FILE)));
    file.insert(file.end(), {'R', 'M', 'I', 'D', 'd', 'a', 't', 'a'});
    littleEndian(file, static_cast<uint32_t>(sizeof(MIDI_FILE)));
    file.insert(file.end(), MIDI_FILE, MIDI_FILE + sizeof(MIDI_FILE));
    return file;
}

// --- The decoder's name

void TestDecoderListed()
{
    bool listed = false;
    bool timidity = false;
    std::string decoders;
    for (int index = 0; index < MIX_GetNumAudioDecoders(); index++) {
        std::string name = MIX_GetAudioDecoder(index);
        decoders += name + " ";
        listed = listed || name == DECODER_NAME;
        timidity = timidity || name == "TIMIDITY";
    }
    Check(listed && !timidity, "decoder listed", decoders);
}

// --- Playing

// The loudest sample the track has mixed, in 1/32768ths, and the frames it mixed; written on SDL_mixer's thread.
std::atomic<int> loudestSample{0};
std::atomic<int> mixedFrames{0};

void SDLCALL MeasureTrack(void *, MIX_Track *, const SDL_AudioSpec *spec, float *pcm, int samples)
{
    int loudest = loudestSample.load();
    for (int index = 0; index < samples; index++)
        loudest = std::max(loudest, static_cast<int>(std::fabs(pcm[index]) * 32768.0f));
    loudestSample.store(loudest);
    mixedFrames.fetch_add(samples / spec->channels);
}

// Plays the file for 2 s with the embedded SoundFont, from 3 s in (its first note; the seek replays what comes before
// it): PASS when it loads with TinySoundFont, plays, moves on by about 2 s and makes sound.
constexpr Sint64 START_MS = 3000;

void TestPlay(MIX_Mixer *mixer, const char *name, const std::vector<unsigned char> &midi)
{
    std::string check = std::format("play {}", name);
    MIX_Audio *audio = LoadMIDI(mixer, midi, SoundFontSource::EMBEDDED);
    if (audio == nullptr) {
        Check(false, check, std::format("load: {}", SDL_GetError()));
        return;
    }
    std::string decoder = SDL_GetStringProperty(MIX_GetAudioProperties(audio), MIX_PROP_AUDIO_DECODER_STRING, "?");
    MIX_Track *track = MIX_CreateTrack(mixer);
    loudestSample.store(0);
    mixedFrames.store(0);
    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetNumberProperty(options, MIX_PROP_PLAY_START_MILLISECOND_NUMBER, START_MS);
    bool started = track != nullptr && MIX_SetTrackAudio(track, audio) && MIX_SetTrackCookedCallback(track, MeasureTrack, nullptr) &&
                   MIX_PlayTrack(track, options);
    SDL_DestroyProperties(options);
    std::string error = started ? "" : SDL_GetError();
    SDL_Delay(2000);
    Sint64 positionMs = started ? MIX_TrackFramesToMS(track, MIX_GetTrackPlaybackPosition(track)) : -1;
    Sint64 durationMs = started ? MIX_TrackFramesToMS(track, MIX_GetAudioDuration(audio)) : -1;
    bool passed = decoder == DECODER_NAME && started && positionMs >= START_MS + 1500 && durationMs > START_MS + 2000 && loudestSample.load() > 300;
    Check(passed, check, std::format("decoder {}, at {} ms of {} ms after 2 s, {} frames mixed, peak {}/32768 {}", decoder, positionMs,
                                     durationMs, mixedFrames.load(), loudestSample.load(), error));
    MIX_DestroyTrack(track);
    MIX_DestroyAudio(audio);
}

// Seeks a looping track to just before its end: PASS when the seek lands there and the loop then brings it back to
// its start (it is within its first 1.5 s a second later).
void TestSeekAndLoop(MIX_Mixer *mixer)
{
    MIX_Audio *audio = LoadMIDI(mixer, StandardMIDIFile(), SoundFontSource::EMBEDDED);
    MIX_Track *track = audio != nullptr ? MIX_CreateTrack(mixer) : nullptr;
    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, 1);
    bool started = track != nullptr && MIX_SetTrackAudio(track, audio) && MIX_PlayTrack(track, options);
    SDL_DestroyProperties(options);
    Sint64 duration = started ? MIX_GetAudioDuration(audio) : 0;
    bool sought = started && MIX_SetTrackPlaybackPosition(track, duration - MIX_TrackMSToFrames(track, 500));
    Sint64 afterSeekMs = sought ? MIX_TrackFramesToMS(track, MIX_GetTrackPlaybackPosition(track)) : -1;
    std::string error = sought ? "" : SDL_GetError();
    SDL_Delay(1000);
    Sint64 afterLoopMs = sought ? MIX_TrackFramesToMS(track, MIX_GetTrackPlaybackPosition(track)) : -1;
    Sint64 durationMs = started ? MIX_TrackFramesToMS(track, duration) : -1;
    bool playing = started && MIX_TrackPlaying(track);
    Check(sought && afterSeekMs >= durationMs - 600 && playing && afterLoopMs >= 0 && afterLoopMs < 1500, "seek and loop",
          std::format("at {} ms of {} ms after the seek, {} ms a second later, playing {} {}", afterSeekMs, durationMs, afterLoopMs, playing, error));
    MIX_DestroyTrack(track);
    MIX_DestroyAudio(audio);
}

// --- Without a SoundFont

// Loads the file with a bad SoundFont: PASS when the file loads but setting it on a track fails with an error that
// contains expected.
void TestNoSoundFont(MIX_Mixer *mixer, const char *name, SoundFontSource source, const char *expected)
{
    std::string check = std::format("no SoundFont: {}", name);
    MIX_Audio *audio = LoadMIDI(mixer, StandardMIDIFile(), source);
    if (audio == nullptr) {
        Check(false, check, std::format("load: {}", SDL_GetError()));
        return;
    }
    MIX_Track *track = MIX_CreateTrack(mixer);
    SDL_ClearError();
    bool set = track != nullptr && MIX_SetTrackAudio(track, audio);
    std::string error = SDL_GetError();
    Check(!set && error.find(expected) != std::string::npos, check, std::format("set on a track: {}, error \"{}\"", set, error));
    MIX_DestroyTrack(track);
    MIX_DestroyAudio(audio);
}

// --- Rendering speed and levels

// Decodes the file's first 8 s as fast as it can at 48 kHz stereo, through SDL_mixer's decoder interface, and measures
// the 5 s from its first note (3 s): PASS when the decoder renders faster than real time (it has to keep up on SDL_mixer's
// thread) and the output is sound without clipping. The levels are comparable with TinySoundFont on a PC.
void TestRenderSpeed()
{
    constexpr int SAMPLE_RATE = 48000;
    constexpr int FIRST_NOTE_FRAME = 3 * SAMPLE_RATE;
    constexpr int TOTAL_FRAMES = 8 * SAMPLE_RATE;
    // (The decoder closes the MIDI stream itself; the SoundFont's is closed here, once the decoder has read it.)
    SDL_IOStream *soundFont = SDL_IOFromConstMem(SOUNDFONT_FILE, sizeof(SOUNDFONT_FILE));
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, SOUNDFONT_STREAM_PROPERTY, soundFont);
    MIX_AudioDecoder *decoder = MIX_CreateAudioDecoder_IO(SDL_IOFromConstMem(MIDI_FILE, sizeof(MIDI_FILE)), true, properties);
    SDL_DestroyProperties(properties);
    SDL_CloseIO(soundFont);
    if (decoder == nullptr) {
        Check(false, "render speed", SDL_GetError());
        return;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, SAMPLE_RATE};
    std::vector<float> samples(static_cast<size_t>(TOTAL_FRAMES) * 2);
    const Uint64 start = SDL_GetPerformanceCounter();
    int bytes = 0;
    const int wanted = static_cast<int>(samples.size() * sizeof(float));
    while (bytes < wanted) {
        int decoded = MIX_DecodeAudio(decoder, reinterpret_cast<Uint8 *>(samples.data()) + bytes, std::min(wanted - bytes, 4096), &spec);
        if (decoded <= 0)
            break;
        bytes += decoded;
    }
    const double seconds = static_cast<double>(SDL_GetPerformanceCounter() - start) / static_cast<double>(SDL_GetPerformanceFrequency());
    MIX_DestroyAudioDecoder(decoder);

    float peak = 0.0f;
    double squares = 0.0;
    int clipped = 0;
    int silentRun = 0;
    int longestSilence = 0;
    const int frames = bytes / static_cast<int>(2 * sizeof(float));
    for (int frame = FIRST_NOTE_FRAME; frame < frames; frame++) {
        float loudest = std::max(std::fabs(samples[frame * 2]), std::fabs(samples[frame * 2 + 1]));
        peak = std::max(peak, loudest);
        squares += samples[frame * 2] * samples[frame * 2] + samples[frame * 2 + 1] * samples[frame * 2 + 1];
        clipped += loudest > 1.0f ? 1 : 0;
        silentRun = loudest < 0.0001f ? silentRun + 1 : 0;
        longestSilence = std::max(longestSilence, silentRun);
    }
    const int measured = std::max(frames - FIRST_NOTE_FRAME, 1);
    const double rms = std::sqrt(squares / (2.0 * measured));
    const double realTime = static_cast<double>(frames) / SAMPLE_RATE / seconds;
    Check(frames == TOTAL_FRAMES && realTime > 1.0 && clipped == 0 && rms > 0.01, "render speed",
          std::format("{} frames in {:.2f} s ({:.2f} x real time), from 3 s: peak {:.3f}, RMS {:.4f}, {} clipped, longest silence {} frames",
                      frames, seconds, realTime, peak, rms, clipped, longestSilence));
}

void TestMixer()
{
    if (!MIX_Init()) {
        Check(false, "mixer init", SDL_GetError());
        return;
    }
    status::Begin("decoder listed");
    TestDecoderListed();
    status::Begin("render speed");
    TestRenderSpeed();
    MIX_Mixer *mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (mixer == nullptr) {
        Check(false, "mixer open device", SDL_GetError());
        MIX_Quit();
        return;
    }
    status::Begin("MIDI file");
    TestPlay(mixer, "MIDI file", StandardMIDIFile());
    status::Begin("RIFF MIDI file");
    TestPlay(mixer, "RIFF MIDI file", RIFFMIDIFile());
    status::Begin("seek and loop");
    TestSeekAndLoop(mixer);
    status::Begin("without a SoundFont");
    TestNoSoundFont(mixer, "default path", SoundFontSource::NONE, "D:\\soundfont.sf2");
    TestNoSoundFont(mixer, "missing path", SoundFontSource::MISSING_PATH, "D:\\missing.sf2");
    TestNoSoundFont(mixer, "invalid stream", SoundFontSource::NOT_A_SOUNDFONT, "not a valid SoundFont");
    MIX_DestroyMixer(mixer);
    MIX_Quit();
}

}  // namespace

int main()
{
    std::printf("sdl_midi: starting\n");
    status::Start("sdl_midi", 6);
    if (!SDL_Init(SDL_INIT_AUDIO)) {
        Check(false, "SDL init", SDL_GetError());
    } else {
        TestMixer();
        SDL_Quit();
    }
    std::printf("sdl_midi: done, %d failed\n", failures);
    status::Finish();
    while (true)
        SDL_Delay(1000);
}
