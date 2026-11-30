// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL_mixer's MIDI decoder, on TinySoundFont (third_party/TinySoundFont: tsf.h, MIT, the SoundFont synthesiser; tml.h,
// zlib, the MIDI file reader). SDL_mixer's decoders are a fixed table in third_party/SDL_mixer/src/SDL_mixer.c, each
// entry built when its define is set; XODK sets FluidSynth's (DECODER_MIDI_FLUIDSYNTH, src/engines/sdl3/sdl3_mixer.mk),
// does not build FluidSynth's decoder (FluidSynth is LGPL) and defines that entry's decoder, MIX_Decoder_FLUIDSYNTH,
// here, so SDL_mixer's source stays unchanged. The decoder calls itself "TINYSOUNDFONT".
//
// It plays Standard MIDI files (MThd) and RIFF MIDI files (RMID) with the SoundFont that SDL_mixer's FluidSynth
// properties name, as decoder_fluidsynth.c reads them: "SDL_mixer.decoder.fluidsynth.soundfont_iostream" (an
// SDL_IOStream, closed when MIX_PROP_AUDIO_LOAD_CLOSEIO_BOOLEAN is set), else "SDL_mixer.decoder.fluidsynth.soundfont_path",
// else D:\soundfont.sf2 (a soundfont.sf2 on the title's disc). The MIDI file and the SoundFont are read once per
// MIX_Audio and shared by its tracks; each track plays on its own copy of the synthesiser (tsf_copy), which shares the
// SoundFont's samples. A MIDI file loads without a SoundFont, so that the error names it: setting it on a track fails
// with SDL_GetError saying which SoundFont was missing or invalid.
//
// Output is stereo float at the mixer's sample rate (SDL_mixer passes it in), so SDL_mixer does not resample it. The
// duration is the MIDI file's length; seeking back replays the file's controller and program changes from the start
// without sounding its notes, which is also how SDL_mixer's loops come back to their start.

#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <new>
#include <span>

extern "C" {
#include "SDL_mixer_internal.h"
}

// TinySoundFont's functions are this file's own (static), so a title may link its own copy.
#define TML_NO_STDIO
#define TML_ERROR(message) SDL_SetError("MIDI file: %s", message)
#define TML_STATIC
#define TML_IMPLEMENTATION
#include <tml.h>
#define TSF_NO_STDIO
#define TSF_STATIC
#define TSF_IMPLEMENTATION
#include <tsf.h>

namespace {

// Where the SoundFont is read from when the title names none.
constexpr const char *DEFAULT_SOUNDFONT_PATH = "D:\\soundfont.sf2";

// The output: interleaved stereo float.
constexpr int CHANNELS = 2;
// The sample rate when SDL_mixer passes none.
constexpr int DEFAULT_SAMPLE_RATE = 44100;
// The synthesiser's gain: at 0 dB a General MIDI SoundFont's piano chords pass full scale (measured on the audio_midi
// sample's file, 2026-11-26), so the output is 6 dB lower.
constexpr float OUTPUT_GAIN_DB = -6.0f;

// Sample frames rendered by each call of the decoder, and between two looks at the MIDI file's events (1.3 ms at 48 kHz,
// TinySoundFont's own effect block).
constexpr int FRAMES_PER_DECODE = 512;
constexpr int FRAMES_PER_STEP = 64;

// General MIDI's drum channel (10, counted from 1) and the SoundFont bank that holds the drum kits.
constexpr int DRUM_CHANNEL = 9;
constexpr int DRUM_BANK = 128;

// What one MIX_Audio holds: the MIDI file's events, read by every track, and the SoundFont the tracks copy.
struct Song {
    tml_message *events = nullptr;
    tsf *soundFont = nullptr;              // null when there is none; soundFontProblem then says why
    std::array<char, 256> soundFontProblem{};
    std::mutex soundFontLock;              // tsf_copy and tsf_close count the SoundFont's users without a lock of their own
    int sampleRate = DEFAULT_SAMPLE_RATE;
    Uint64 durationFrames = 0;
};

// What one track holds: its synthesiser, the next event to play and where it is in the song.
struct Track {
    Song *song = nullptr;
    tsf *synthesizer = nullptr;
    const tml_message *nextEvent = nullptr;
    Uint64 frame = 0;
    std::array<float, FRAMES_PER_DECODE * CHANNELS> samples{};
};

// --- Recognising and reading MIDI files

// Whether the file starts as a Standard MIDI file or a RIFF MIDI file.
bool IsMIDIFile(std::span<const Uint8> start)
{
    if (start.size() >= 4 && SDL_memcmp(start.data(), "MThd", 4) == 0)
        return true;
    return start.size() >= 12 && SDL_memcmp(start.data(), "RIFF", 4) == 0 && SDL_memcmp(start.data() + 8, "RMID", 4) == 0;
}

// The Standard MIDI file in the file: all of it, or a RIFF MIDI file's "data" chunk; empty when there is none.
std::span<const Uint8> FindStandardMIDIFile(std::span<const Uint8> file)
{
    if (file.size() < 12 || SDL_memcmp(file.data(), "RIFF", 4) != 0)
        return file;
    size_t offset = 12;
    while (offset + 8 <= file.size()) {
        const Uint8 *chunk = file.data() + offset;
        const size_t chunkSize = static_cast<size_t>(chunk[4]) | static_cast<size_t>(chunk[5]) << 8 | static_cast<size_t>(chunk[6]) << 16 |
                                 static_cast<size_t>(chunk[7]) << 24;
        const size_t available = std::min(chunkSize, file.size() - offset - 8);
        if (SDL_memcmp(chunk, "data", 4) == 0)
            return file.subspan(offset + 8, available);
        // RIFF chunks are padded to an even size.
        offset += 8 + available + (available & 1);
    }
    return {};
}

// Reads the MIDI file's events from io (from its start); null, with SDL_GetError set, when it is not a valid file.
tml_message *ReadMIDIFile(SDL_IOStream *io)
{
    size_t size = 0;
    bool copied = false;
    void *file = MIX_SlurpConstIO(io, &size, &copied);
    if (file == nullptr)
        return nullptr;
    std::span<const Uint8> midi = FindStandardMIDIFile({static_cast<const Uint8 *>(file), size});
    SDL_ClearError();
    tml_message *events = midi.empty() ? nullptr : tml_load_memory(midi.data(), static_cast<int>(midi.size()));
    if (copied)
        SDL_free(file);
    if (events == nullptr && SDL_GetError()[0] == '\0')
        SDL_SetError("MIDI file: no events");
    return events;
}

// --- Loading the SoundFont

int ReadSoundFont(void *stream, void *destination, unsigned int size)
{
    return static_cast<int>(SDL_ReadIO(static_cast<SDL_IOStream *>(stream), destination, size));
}

int SkipSoundFont(void *stream, unsigned int count)
{
    return SDL_SeekIO(static_cast<SDL_IOStream *>(stream), count, SDL_IO_SEEK_CUR) >= 0 ? 1 : 0;
}

// Loads the SoundFont the load's properties name (or the default one) into song; on failure leaves song.soundFont null
// and says why in song.soundFontProblem.
void LoadSoundFont(SDL_PropertiesID properties, Song &song)
{
    auto *stream = static_cast<SDL_IOStream *>(SDL_GetPointerProperty(properties, MIX_PROP_DECODER_FLUIDSYNTH_SOUNDFONT_IOSTREAM_POINTER, nullptr));
    bool closeStream = false;
    const char *source = "the SoundFont stream";
    if (stream != nullptr) {
        closeStream = SDL_GetBooleanProperty(properties, MIX_PROP_AUDIO_LOAD_CLOSEIO_BOOLEAN, false);
    } else {
        source = SDL_GetStringProperty(properties, MIX_PROP_DECODER_FLUIDSYNTH_SOUNDFONT_PATH_STRING, DEFAULT_SOUNDFONT_PATH);
        stream = SDL_IOFromFile(source, "rb");
        closeStream = true;
    }
    if (stream == nullptr) {
        SDL_snprintf(song.soundFontProblem.data(), song.soundFontProblem.size(), "No SoundFont for MIDI: %s", SDL_GetError());
        return;
    }
    tsf_stream reader{stream, ReadSoundFont, SkipSoundFont};
    song.soundFont = tsf_load(&reader);
    if (closeStream)
        SDL_CloseIO(stream);
    if (song.soundFont == nullptr) {
        SDL_snprintf(song.soundFontProblem.data(), song.soundFontProblem.size(), "No SoundFont for MIDI: %s is not a valid SoundFont", source);
        return;
    }
    tsf_set_output(song.soundFont, TSF_STEREO_INTERLEAVED, song.sampleRate, OUTPUT_GAIN_DB);
}

// --- Playing

// The sample frame at which an event is due.
Uint64 FrameOf(const tml_message &event, int sampleRate)
{
    return static_cast<Uint64>(event.time) * static_cast<Uint64>(sampleRate) / 1000;
}

// Hands one event to the synthesiser; with sounding false (while seeking) notes are not started, but every other
// event, the ends of notes included, still is applied.
void PlayEvent(tsf *synthesizer, const tml_message &event, bool sounding)
{
    switch (event.type) {
    case TML_PROGRAM_CHANGE:
        tsf_channel_set_presetnumber(synthesizer, event.channel, event.program, event.channel == DRUM_CHANNEL);
        break;
    case TML_NOTE_ON:
        if (event.velocity == 0)
            tsf_channel_note_off(synthesizer, event.channel, event.key);
        else if (sounding)
            tsf_channel_note_on(synthesizer, event.channel, event.key, event.velocity / 127.0f);
        break;
    case TML_NOTE_OFF:
        tsf_channel_note_off(synthesizer, event.channel, event.key);
        break;
    case TML_PITCH_BEND:
        tsf_channel_set_pitchwheel(synthesizer, event.channel, event.pitch_bend);
        break;
    case TML_CONTROL_CHANGE:
        tsf_channel_midi_control(synthesizer, event.channel, event.control, event.control_value);
        break;
    default:
        break;
    }
}

// Plays every event of the track that is due by frame.
void PlayEventsUntil(Track &track, Uint64 frame, bool sounding)
{
    while (track.nextEvent != nullptr && FrameOf(*track.nextEvent, track.song->sampleRate) <= frame) {
        PlayEvent(track.synthesizer, *track.nextEvent, sounding);
        track.nextEvent = track.nextEvent->next;
    }
}

// Puts the track back at the song's start, every note and channel setting cleared.
void Rewind(Track &track)
{
    tsf_reset(track.synthesizer);
    tsf_channel_set_bank_preset(track.synthesizer, DRUM_CHANNEL, DRUM_BANK, 0);
    track.nextEvent = track.song->events;
    track.frame = 0;
}

// --- SDL_mixer's decoder interface

bool SDLCALL InitializeDecoder()
{
    // TinySoundFont needs nothing set up: everything is per audio and per track.
    return true;
}

bool SDLCALL InitializeAudio(SDL_IOStream *io, SDL_AudioSpec *spec, SDL_PropertiesID properties, Sint64 *durationFrames, void **audioData)
{
    std::array<Uint8, 12> start{};
    const size_t startSize = SDL_ReadIO(io, start.data(), start.size());
    if (!IsMIDIFile({start.data(), startSize}))
        return SDL_SetError("Not a MIDI file");
    if (SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) < 0)
        return false;
    tml_message *events = ReadMIDIFile(io);
    if (events == nullptr)
        return false;
    auto *song = new (std::nothrow) Song{};
    if (song == nullptr) {
        tml_free(events);
        return SDL_OutOfMemory();
    }
    song->events = events;
    if (spec->freq > 0)
        song->sampleRate = spec->freq;
    unsigned int lengthMilliseconds = 0;
    tml_get_info(events, nullptr, nullptr, nullptr, nullptr, &lengthMilliseconds);
    song->durationFrames = static_cast<Uint64>(lengthMilliseconds) * static_cast<Uint64>(song->sampleRate) / 1000;
    LoadSoundFont(properties, *song);

    spec->format = SDL_AUDIO_F32;
    spec->channels = CHANNELS;
    spec->freq = song->sampleRate;
    *durationFrames = static_cast<Sint64>(song->durationFrames);
    *audioData = song;
    return true;
}

bool SDLCALL InitializeTrack(void *audioData, SDL_IOStream *, const SDL_AudioSpec *, SDL_PropertiesID, void **trackData)
{
    auto *song = static_cast<Song *>(audioData);
    if (song->soundFont == nullptr)
        return SDL_SetError("%s", song->soundFontProblem.data());
    auto *track = new (std::nothrow) Track{};
    if (track == nullptr)
        return SDL_OutOfMemory();
    {
        std::scoped_lock lock(song->soundFontLock);
        track->synthesizer = tsf_copy(song->soundFont);
    }
    if (track->synthesizer == nullptr) {
        delete track;
        return SDL_OutOfMemory();
    }
    track->song = song;
    Rewind(*track);
    *trackData = track;
    return true;
}

bool SDLCALL Decode(void *trackData, SDL_AudioStream *stream)
{
    auto *track = static_cast<Track *>(trackData);
    if (track->frame >= track->song->durationFrames)
        return false;
    const int frames = static_cast<int>(std::min<Uint64>(FRAMES_PER_DECODE, track->song->durationFrames - track->frame));
    for (int rendered = 0; rendered < frames; rendered += FRAMES_PER_STEP) {
        PlayEventsUntil(*track, track->frame + rendered, true);
        tsf_render_float(track->synthesizer, track->samples.data() + rendered * CHANNELS, std::min(FRAMES_PER_STEP, frames - rendered), 0);
    }
    track->frame += frames;
    return SDL_PutAudioStreamData(stream, track->samples.data(), frames * CHANNELS * static_cast<int>(sizeof(float)));
}

bool SDLCALL Seek(void *trackData, Uint64 frame)
{
    auto *track = static_cast<Track *>(trackData);
    if (frame > track->song->durationFrames)
        return SDL_SetError("Seek past the end of the MIDI file");
    if (frame < track->frame)
        Rewind(*track);
    PlayEventsUntil(*track, frame, false);
    track->frame = frame;
    return true;
}

void SDLCALL QuitTrack(void *trackData)
{
    auto *track = static_cast<Track *>(trackData);
    {
        std::scoped_lock lock(track->song->soundFontLock);
        tsf_close(track->synthesizer);
    }
    delete track;
}

void SDLCALL QuitAudio(void *audioData)
{
    auto *song = static_cast<Song *>(audioData);
    tml_free(song->events);
    tsf_close(song->soundFont);
    delete song;
}

void SDLCALL QuitDecoder()
{
    // Nothing was set up by InitializeDecoder.
}

}  // namespace

// The FluidSynth entry of SDL_mixer's decoder table (SDL_mixer_internal.h declares it).
extern "C" const MIX_Decoder MIX_Decoder_FLUIDSYNTH = {
    "TINYSOUNDFONT",
    InitializeDecoder,
    InitializeAudio,
    InitializeTrack,
    Decode,
    Seek,
    nullptr,  // jump_to_order: MIDI files have no orders
    QuitTrack,
    QuitAudio,
    QuitDecoder,
};
