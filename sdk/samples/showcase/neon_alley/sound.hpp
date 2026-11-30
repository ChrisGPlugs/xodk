// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's sound: the
// effects synthesised as they play (rain in layers, thunder, the finale sign's clunk, hum, crackles and pops) on one
// SDL3 audio stream, and the music, a recorded track from the disc streamed and looped by SDL_mixer. Both play through
// SDL3's audio on the APU. The synthesiser's callback mixes on SDL's audio thread; the calls below change what it mixes
// under the stream's lock.

#pragma once

#include <string>

namespace neon_alley {

// Opens the effects' stream and the music's mixer and starts the rain and the track (musicPath, an OGG Vorbis file).
// Returns false (and the reason printed) without audio; the title goes on silent, and without the music file it goes
// on with the effects alone.
[[nodiscard]] bool StartSound(const char *musicPath);
void StopSound();

// Why the music did not start (the file missing, or SDL_mixer's error), or empty when it plays or there is no audio.
[[nodiscard]] const std::string &GetMusicError();

// Moves the music's ducking on (call once a frame): it dips under thunder and comes back over a few seconds.
void UpdateSound(float seconds);

// The levels the options set, 0 to 1: the music, the effects, and how hard it rains (the drops' density and the bed).
void SetMusicVolume(float volume);
void SetEffectsVolume(float volume);
void SetRainLevel(float level);

// Thunder, started on the frame a strike's first strobe lights the screen: a crack and a long rumble with slow swells,
// strength 0 to 1. A later strobe of the same strike adds a smaller crack.
void PlayThunder(float strength);
void PlayThunderCrack(float strength);

// How late the last thunder started after PlayThunder asked for it, in milliseconds (the wait for the mixer plus one
// device buffer), once, or -1.
[[nodiscard]] int TakeThunderOffset();

// The effects' loudness since the last call: root mean square and peak (full scale 1).
struct EffectsLevels {
    float rms;
    float peak;
};

[[nodiscard]] EffectsLevels TakeEffectsLevels();

// The finale sign: the clunk of its transformer switching on, a crackle (an arc in a bad tube, strength 0 to 1) and the
// pop of a tube striking.
void PlayIgnitionClunk();
void PlayCrackle(float strength);
void PlayPop();

// The sign's 60 Hz hum, 0 (off) to 1 (every letter lit); it follows the level smoothly.
void SetSignHum(float level);

// Where the sign is heard from: loudness 0 to 1 (1 close by), pan -1 (left) to 1 (right).
void SetSignPlace(float loudness, float pan);

// The number of times the synthesiser has run, for the telemetry (0 without audio).
[[nodiscard]] int CountMixes();

}  // namespace neon_alley
