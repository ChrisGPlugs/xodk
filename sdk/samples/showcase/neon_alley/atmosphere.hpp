// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's air: steam from
// the vents, a low mist lying over the street, both tinted by the lights they are in, and lightning: double or triple
// strobes at random intervals, each strike with its thunder (the crack on its first strobe); and the rain on the water:
// drops landing in the puddles (expanding rings and a crown of droplets), drips from the fire escapes and signs.

#pragma once

#include <array>
#include <random>

#include "scene.hpp"

namespace neon_alley {

// A puff of steam: where it is, its colour (the lights it is in) and how opaque it is now.
struct Puff {
    Vector3 position;
    Vector3 velocity;
    Vector3 color;
    float age;   // seconds; a puff at or past its life is not drawn
    float life;
    float size;  // half its width, metres
    float spin;  // its turn, radians
    float alpha;
};

// A drop landing in a puddle: a ring growing to size (metres across) and fading over life seconds, and its crown.
struct Impact {
    Vector3 position;
    float age;  // seconds; at or past its life the ring is gone
    float life;
    float size;
    bool drip;  // a drip's: bigger and slower
};

// A drip place's drop: its height while falling (0 when none falls) and the seconds until the next.
struct Drip {
    float height;
    float untilNext;
};

constexpr int RAIN_IMPACTS = 96;
constexpr int DRIP_PLACES_COUNT = 7;

constexpr int STEAM_PUFFS = 120;

// The ground mist: MIST_SHEETS sheets low over the street, each a grid of MIST_COLUMNS x MIST_ROWS cells across the
// alley, each corner in the light where it is and as opaque as the mist is there (fading at the alley's ends and by the
// walls, breathing slowly; the renderer fades it near the camera too).
constexpr int MIST_SHEETS = 2;
constexpr int MIST_COLUMNS = 4;
constexpr int MIST_ROWS = 14;
constexpr int MIST_CORNERS = (MIST_COLUMNS + 1) * (MIST_ROWS + 1);

struct MistCorner {
    Vector3 position;
    Vector3 color;
    float alpha;
};

using MistSheet = std::array<MistCorner, MIST_CORNERS>;

// Lightning: a strike is two or three flashes (strobes), then an afterglow.
struct Lightning {
    float nextStrike;   // animation seconds
    int flashesLeft;
    float phaseLeft;    // seconds left of the current flash or gap
    bool flashOn;
    float flashLevel;   // the current flash's brightness
    float afterglow;
    float strength;     // the strike's, 0 to 1: how loud its thunder is
    int strobes;        // the strike's strobes so far
    int newStrobe;      // the strobe that began in the last update (1 the first), or 0
};

struct Atmosphere {
    std::array<Puff, STEAM_PUFFS> steam;
    std::array<float, STEAM_VENT_COUNT> sinceEmission;
    int nextPuff;
    std::array<MistSheet, MIST_SHEETS> mist;
    std::array<Impact, RAIN_IMPACTS> impacts;
    int nextImpact;
    float sinceImpact;
    std::array<Drip, DRIP_PLACES_COUNT> drips;
    Lightning lightning;
    float flash;  // how bright the lightning is now, 0 to 1
    std::minstd_rand random;
};

// What lights the air besides the signs and the lightning: the lamp, and the finale sign (its brightness 0 to 1).
struct AirLights {
    Vector3 lampBulb;
    float finaleBrightness;
    Vector3 cameraPosition;  // where the drops land: around and ahead of the camera
    Vector3 cameraForward;
    float rain;              // how hard it rains, 0 to 1
};

// Where the drips fall from (x, z, and their height above the street).
[[nodiscard]] Vector3 DripPlace(int place);

// What happened in an update: a strobe began (1 the strike's first, which starts its thunder; 0 none), and the strike's
// strength.
struct AirEvents {
    int strobe;
    float strength;
};

void StartAtmosphere(Atmosphere &atmosphere);

// Moves the steam, mist and lightning on to animation time now (seconds after the last update).
[[nodiscard]] AirEvents UpdateAtmosphere(Atmosphere &atmosphere, float seconds, float now, const AirLights &lights);

// Starts a strike now (D-pad right), unless one is flashing.
void StrikeLightning(Atmosphere &atmosphere, float now);

}  // namespace neon_alley
