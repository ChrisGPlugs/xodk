// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Ryzee119
// SPDX-FileCopyrightText: 2026 XODK contributors

// Audio MIDI: plays a MIDI file through SDL_mixer, whose MIDI decoder is TinySoundFont: it renders the file with the
// instruments of a SoundFont, which the title names when it loads the file (the SoundFont property below). The track
// loops; A pauses and resumes it, B starts it again, BACK ends the title.
//
// The SoundFont: TimGM6mb by Tim Brechbill (2004) and David Bolton (2010), GPL-2.0, as Debian's timgm6mb-soundfont
// 1.3-5 ships it (THIRD_PARTY.md).
// The MIDI file: Invention 10 (BWV 781), Michael Bednarek, public domain, via Wikimedia Commons
// (https://commons.wikimedia.org/wiki/File:Invention_10_(BWV_781).mid).

#include <SDL3/SDL.h>
#include <SDL3/SDL_mixer.h>
#include <xodk.hpp>

using namespace xodk;
using debug::screen::Print;

namespace {

// The files, from the disc's assets folder (XODK_DISC_FILES in the Makefile).
constexpr const char *MIDI_PATH = "D:\\assets\\midi.mid";
constexpr const char *SOUNDFONT_PATH = "D:\\assets\\TimGM6mb.sf2";
// The track's gain: the MIDI file's loudest note then reaches about two thirds of full scale.
constexpr float MIDI_GAIN = 1.6f;

// SDL_mixer's property for the SoundFont's path (its FluidSynth decoder's name, which XODK's TinySoundFont decoder
// reads); without it the decoder looks for D:\soundfont.sf2.
constexpr const char *SOUNDFONT_PATH_PROPERTY = "SDL_mixer.decoder.fluidsynth.soundfont_path";

// How often the playing position is shown.
constexpr Uint64 STATUS_INTERVAL_MS = 1000;

// Loads the MIDI file, naming its SoundFont; null, with SDL_GetError set, when the MIDI file cannot be read.
MIX_Audio *LoadMIDI(MIX_Mixer *mixer)
{
    SDL_IOStream *file = SDL_IOFromFile(MIDI_PATH, "rb");
    if (file == nullptr)
        return nullptr;
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, MIX_PROP_AUDIO_LOAD_IOSTREAM_POINTER, file);
    SDL_SetBooleanProperty(properties, MIX_PROP_AUDIO_LOAD_CLOSEIO_BOOLEAN, true);
    SDL_SetPointerProperty(properties, MIX_PROP_AUDIO_LOAD_PREFERRED_MIXER_POINTER, mixer);
    SDL_SetStringProperty(properties, SOUNDFONT_PATH_PROPERTY, SOUNDFONT_PATH);
    MIX_Audio *audio = MIX_LoadAudioWithProperties(properties);
    SDL_DestroyProperties(properties);
    return audio;
}

// Plays the track from its start, looping for ever.
bool PlayLooping(MIX_Track *track)
{
    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, -1);
    bool played = MIX_PlayTrack(track, options);
    SDL_DestroyProperties(options);
    return played;
}

// Handles one gamepad button; false when the title should end.
bool OnButton(MIX_Track *track, Uint8 button)
{
    if (button == SDL_GAMEPAD_BUTTON_SOUTH) {
        if (MIX_TrackPaused(track))
            MIX_ResumeTrack(track);
        else
            MIX_PauseTrack(track);
    } else if (button == SDL_GAMEPAD_BUTTON_EAST) {
        MIX_SetTrackPlaybackPosition(track, 0);
    } else if (button == SDL_GAMEPAD_BUTTON_BACK) {
        return false;
    }
    return true;
}

// Plays the track until BACK is pressed, showing where it is once a second.
void Run(MIX_Track *track, Sint64 durationMs)
{
    SDL_Gamepad *gamepad = nullptr;
    Uint64 nextStatus = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr)
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                running = running && OnButton(track, event.gbutton.button);
        }
        if (SDL_GetTicks() >= nextStatus) {
            nextStatus = SDL_GetTicks() + STATUS_INTERVAL_MS;
            Sint64 positionMs = MIX_TrackFramesToMS(track, MIX_GetTrackPlaybackPosition(track));
            Print("%s %lld.%llds of %lld.%llds\n", MIX_TrackPaused(track) ? "Paused " : "Playing", positionMs / 1000, positionMs % 1000 / 100,
                  durationMs / 1000, durationMs % 1000 / 100);
        }
        SDL_Delay(10);
    }
    if (gamepad != nullptr)
        SDL_CloseGamepad(gamepad);
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    if (!SDL_Init(SDL_INIT_AUDIO | SDL_INIT_GAMEPAD) || !MIX_Init()) {
        Print("SDL: %s\n", SDL_GetError());
        return 1;
    }
    MIX_Mixer *mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    MIX_Audio *audio = mixer != nullptr ? LoadMIDI(mixer) : nullptr;
    MIX_Track *track = audio != nullptr ? MIX_CreateTrack(mixer) : nullptr;
    // A MIDI file loads without its SoundFont; setting it on a track fails then, and SDL_GetError names the SoundFont.
    // The decoder leaves headroom so busy MIDI files do not clip; this one peaks near 40% of full scale, so it plays
    // about 4 dB louder.
    if (track != nullptr)
        MIX_SetTrackGain(track, MIDI_GAIN);
    if (track == nullptr || !MIX_SetTrackAudio(track, audio) || !PlayLooping(track)) {
        Print("MIDI: %s\n", SDL_GetError());
    } else {
        Print("Playing %s with %s\nA: pause or resume, B: start again, BACK: end\n\n", MIDI_PATH, SOUNDFONT_PATH);
        Run(track, MIX_TrackFramesToMS(track, MIX_GetAudioDuration(audio)));
    }
    MIX_DestroyTrack(track);
    MIX_DestroyAudio(audio);
    MIX_DestroyMixer(mixer);
    MIX_Quit();
    SDL_Quit();
    return 0;
}
