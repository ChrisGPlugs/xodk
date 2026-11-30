// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The start-up splash: "NEON ALLEY" in
// magenta and cyan neon tubes over "Built with XODK" in toxic green, on a wet brick wall that the neon lights, seen
// from a low camera across a wet paved street in perspective that catches the light and ripples under the rain. The
// tubes strike one by one with a stutter, two of them buzz and drop out, and the picture glitches now and then (a torn
// band, a colour split, broken blocks) under scanlines. A segmented meter and a status line follow the loading. When the alley is ready the letters flicker out
// and the card fades away over the alley's first frames. The tubes' clunk, pops, crackles and hum are the finale sign's
// sounds (sound.hpp). Everything is made in a few tens of milliseconds from the font built into the XBE and drawn with
// the fixed-function GL, so it shows before the alley's set-up begins.

#pragma once

#include <GL/gl.h>
#include <array>
#include <cstdint>
#include <random>

#include "hud.hpp"

namespace neon_alley {

// The title's letters are one tube each; "Built with XODK" is one more.
constexpr int SPLASH_TITLE_LETTERS = 10;     // "NEON ALLEY", the space included
constexpr int SPLASH_SUBTITLE_LETTERS = 15;  // "Built with XODK"
constexpr int SPLASH_TUBES = SPLASH_TITLE_LETTERS + 1;
constexpr int SPLASH_CELLS = 24;
constexpr int SPLASH_RAIN = 220;
constexpr int SPLASH_RIPPLES = 40;
constexpr int SPLASH_BLOCKS = 6;
// The wall's light is worked out at the points of a grid this many cells across and down.
constexpr int SPLASH_LIGHT_COLUMNS = 16;
constexpr int SPLASH_LIGHT_ROWS = 8;
constexpr int SPLASH_LIGHT_POINTS = (SPLASH_LIGHT_COLUMNS + 1) * (SPLASH_LIGHT_ROWS + 1);

// A glyph's place in the tube atlas: its tube in the upper half, its hot core at the same place in the lower half, its
// glow at the same texture coordinates in the glow texture. Texels, with the glow's margin around the glyph.
struct SplashCell {
    uint32_t character;
    bool subtitle;
    int x;
    int y;
    int width;
    int height;
    int margin;   // the glow's room around the glyph on each side
    int advance;  // how far the pen moves after the glyph
};

// A letter on the card: its cell (-1 for a space), where its cell's top left corner is (screen pixels) and its tube.
struct SplashLetter {
    int cell;
    float x;
    float y;
    int tube;
};

// A neon tube: when it strikes, how it stutters first, how bright it is now, and its faults.
struct SplashTube {
    float strikeAt;        // seconds after the ignition it starts to stutter
    float stutterSeconds;  // how long it stutters before it strikes
    bool struck;
    bool bad;              // buzzes and drops out now and then
    float level;           // its brightness, 0 (dark) to 1.5 (right after striking)
    float overshoot;       // the bright settle after striking, fading from 0.5
    float nextFault;       // seconds until a bad tube's next dropout
    float faultLeft;       // seconds left of a dropout
    float flickerLeft;     // seconds until a stutter switches on or off
    bool flickerOn;
    float flickerLevel;    // how bright it is while a stutter has it on
    float dieAt;           // seconds into the fade it goes out
    bool dead;
};

struct SplashDrop {
    float x;
    float y;
    float speed;  // pixels a second down
    float lands;  // the height (pixels) it hits the street at
    float depth;  // 0 far to 1 near: its length, brightness and splash
};

struct SplashRipple {
    float x;
    float y;
    float age;   // seconds; at or past its life it is gone
    float life;
    float size;  // its widest radius, pixels
};

// A broken block of the picture while it glitches.
struct SplashBlock {
    float x;
    float y;
    float width;
    float height;
    int tube;  // whose colour it has
};

struct Splash {
    int screenWidth;
    int screenHeight;
    // The textures: the tubes and cores, their glow, the bricks, the asphalt and a soft round spot and a ring.
    GLuint tubeAtlas;
    GLuint glowTexture;
    GLuint brickTexture;
    GLuint asphaltTexture;
    GLuint spotTexture;
    GLuint ringTexture;
    GLuint scanlineTexture;
    int atlasWidth;
    int atlasHeight;
    std::array<SplashCell, SPLASH_CELLS> cells;
    int cellCount;
    std::array<SplashLetter, SPLASH_TITLE_LETTERS + SPLASH_SUBTITLE_LETTERS> letters;
    float letterScale;  // screen pixels per atlas texel
    float kerb;         // the height (pixels) the wall meets the street, at its kerb
    float eyeLevel;     // the street's horizon (pixels): the camera stands low, a little above the street
    float titleTop;
    float titleBottom;
    std::array<SplashTube, SPLASH_TUBES> tubes;
    // The neon's light on the wall's grid points: how much of each tube's reaches each point (fixed), and the light
    // there now (the tubes' colours and levels).
    std::array<std::array<float, SPLASH_TUBES>, SPLASH_LIGHT_POINTS> lightReach;
    std::array<Vector3, SPLASH_LIGHT_POINTS> wallLight;
    std::array<SplashDrop, SPLASH_RAIN> rain;
    std::array<SplashRipple, SPLASH_RIPPLES> ripples;
    int nextRipple;
    // The glitches: the torn band (its top, height and shift), the colour split and the broken blocks, each with the
    // seconds it has left, and the seconds until the next.
    float tearLeft;
    float tearTop;
    float tearHeight;
    float tearShift;
    float splitLeft;
    float splitShift;
    float blocksLeft;
    std::array<SplashBlock, SPLASH_BLOCKS> blocks;
    float nextGlitch;
    float seconds;          // since it was made
    float ignitionSeconds;  // since the ignition, or below 0 before it
    float fadeSeconds;      // since the fade began, or below 0 before it
    float progress;         // the meter, following the loading smoothly
    const char *status;
    std::minstd_rand random;
};

// Makes the splash's textures for a screen of width x height pixels (GL thread); false if the font did not load.
[[nodiscard]] bool CreateSplash(Splash &splash, int screenWidth, int screenHeight);
void DestroySplash(Splash &splash);

// The transformer's clunk now and the tubes striking over the next two seconds (call once the sound has started).
void IgniteSplash(Splash &splash);

// Moves the splash on by seconds with the loading at progress (0 to 1) doing status (shown as it is, kept alive by the
// caller), and plays the tubes' sounds.
void UpdateSplash(Splash &splash, float seconds, float progress, const char *status);

// Glitches the picture now: a frame the loading is about to hold up then reads as part of the glitch.
void GlitchSplash(Splash &splash);

// Whether every tube has struck: the card has been seen and can go.
[[nodiscard]] bool IsSplashLit(const Splash &splash);

// Starts the fade: the letters flicker out and the card fades away over the next 1.4 seconds.
void StartSplashFade(Splash &splash);
[[nodiscard]] bool IsSplashGone(const Splash &splash);

// Draws the splash over the frame in screen pixels (opaque until the fade), the status line in the HUD's font.
void DrawSplash(const Splash &splash, const Hud &hud);

}  // namespace neon_alley
