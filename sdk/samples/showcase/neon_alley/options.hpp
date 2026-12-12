// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The options: what they
// hold, saved in the title's save with xodk::console::saves and read back at start, and the menu START opens over the
// frame (the D-pad moves, A changes, left and right move a slider, B or START closes it and saves). The video mode and
// the render mode are chosen from a list A opens: every choice there is, the current one marked; the D-pad moves, A
// applies, B cancels. The menu is drawn with XODK UI's widgets over the OpenGL frame (ui::OpenOverlay), in the HUD's
// colours (MakeNeonTheme).

#pragma once

#include <cstdint>
#include <xodk.hpp>

#include "renderer.hpp"

namespace neon_alley {

enum class VideoChoice : uint8_t { STANDARD_480P, HIGH_720P, HIGH_1080I };
constexpr int VIDEO_CHOICES = 3;

[[nodiscard]] const char *DescribeVideoChoice(VideoChoice choice);

struct Settings {
    bool invertLook = true;  // the right stick pushed up looks down, as in a flight simulator
    VideoChoice video = VideoChoice::HIGH_720P;
    // 16-bit colour (R5G6B5, dithered) and a 16-bit depth buffer: half the framebuffer memory, and about a fifth faster
    // at 720p on the 1.6 (full beauty 16.95 ms against 21.34 ms in 32-bit)
    bool sixteenBitColor = true;
    BreakdownMode renderMode = BreakdownMode::WIREFRAME;  // not saved: every run starts at the wireframe
    float rain = 0.5f;
    float music = 0.45f;
    float effects = 0.9f;
    bool mist = true;   // the mist and steam step's thicker fog, ground mist and hazy light
    float fog = 0.4f;   // how much thicker that fog is, 0 to 1
    bool steam = true;
    bool lightning = true;
    bool shadows = true;
    float shadowStrength = 0.5f;
    bool reflection = true;
    bool halos = true;
    bool haloOcclusion = true;
    bool hud = false;
    bool shadowMapView = false;  // the lamp's shadow map drawn in a corner (a debugging view)
    bool msaaGaussian = false;   // 480p's 4 samples reduced through the 3x3 gaussian, not the sharp box (each pixel its own)
    bool gpuTiming = false;      // each pass's GPU time logged every second (the frame waits for the GPU after each pass)
};

// Reads the saved options into settings (what is not saved keeps its default); false when there are none.
[[nodiscard]] bool LoadSettings(Settings &settings);
// Writes them; false and the reason printed when they could not be saved.
[[nodiscard]] bool SaveSettings(const Settings &settings);

// What the menu asks the title to do after an input.
enum class MenuAction : uint8_t { NONE, CHANGED, VIDEO_CHANGED, BENCHMARK, CLOSED };

struct Menu {
    bool open;
    int selected;
    bool offered[VIDEO_CHOICES];  // the video modes the console offers
    bool listOpen;                // the selected item's list of choices is open
    int listChoice;               // the choice the list points at
    xodk::ui::ListState rows;     // the options' list: its scroll and sliding selection
    xodk::ui::ListState choices;  // the open list of choices'
};

// Moves the menu on for a pad button (SDL_GamepadButton) and changes settings; what the title must then do.
[[nodiscard]] MenuAction PressMenuButton(Menu &menu, Settings &settings, int button);
// Opens XODK UI over the window's OpenGL frame (ui::OpenOverlay) in the HUD's colours, its text in the HUD's Roboto
// (the built-in 8x16 when that does not load): after the window and its GL context, and closed (ui::Close) before they
// go. False when the widgets could not open (the debug output says why).
[[nodiscard]] bool OpenMenuWidgets();

// Draws the menu with XODK UI's widgets (between ui::BeginFrame and ui::EndFrame).
void DrawMenu(Menu &menu, const Settings &settings);

}  // namespace neon_alley
