// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Ryzee119
// SPDX-FileCopyrightText: 2026 XODK contributors

// Audio Spatial: white noise on a 3D voice placed around the listener with the APU's HRTF filters (headphones). The
// right stick pans it smoothly, the D-pad in 10-degree steps (left/right azimuth, up/down elevation); START ends the
// title. Each change goes to the other of two HRTF entries, so the voice switches between complete filters.

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <xodk.hpp>
#include <random>

using namespace xodk;
namespace apu = xodk::audio::apu;
namespace gpu = xodk::graphics::gpu;
using debug::screen::Print;

namespace {

constexpr uint32_t SAMPLE_RATE = 48000;
constexpr uint32_t NOISE_SAMPLES = 24000;
constexpr int16_t STICK_DEAD_ZONE = 6000;

// Where the sound is, and the HRTF entry the next change goes to.
struct Position {
    float azimuth = -90.0f;
    float elevation = 0.0f;
    uint32_t nextEntry = 0;
};

// Points the voice at position through the next HRTF entry.
void Place(apu::Voice &voice, Position &position)
{
    if (position.azimuth > 180.0f)
        position.azimuth -= 360.0f;
    if (position.azimuth < -180.0f)
        position.azimuth += 360.0f;
    position.elevation = std::clamp(position.elevation, -90.0f, 90.0f);
    if (apu::SetHrtfFilterFromAngles(position.nextEntry, position.azimuth, position.elevation) == apu::Result::SUCCESS)
        static_cast<void>(apu::SetHrtfTarget(voice, static_cast<uint16_t>(position.nextEntry)));
    position.nextEntry ^= 1;
}

// The gamepad's buttons last frame, for the D-pad's steps.
struct Buttons {
    bool left = false;
    bool right = false;
    bool up = false;
    bool down = false;
};

// Moves position by the gamepad's right stick and D-pad; returns whether it moved.
bool Steer(SDL_Gamepad *gamepad, Position &position, Buttons &previous)
{
    bool moved = false;
    int16_t stickX = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTX);
    int16_t stickY = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTY);
    if (std::abs(stickX) > STICK_DEAD_ZONE) {
        position.azimuth += static_cast<float>(stickX) / 32768.0f * 3.0f;
        moved = true;
    }
    // SDL's Y axis points down.
    if (std::abs(stickY) > STICK_DEAD_ZONE) {
        position.elevation -= static_cast<float>(stickY) / 32768.0f * 2.0f;
        moved = true;
    }
    Buttons now{SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT), SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT),
                SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP), SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)};
    struct Step {
        bool pressed;
        bool before;
        float *angle;
        float change;
    };
    for (const Step &step : {Step{now.left, previous.left, &position.azimuth, -10.0f}, Step{now.right, previous.right, &position.azimuth, 10.0f},
                             Step{now.up, previous.up, &position.elevation, 10.0f}, Step{now.down, previous.down, &position.elevation, -10.0f}}) {
        if (step.pressed && !step.before) {
            *step.angle += step.change;
            moved = true;
        }
    }
    previous = now;
    return moved;
}

void DrawFrame(const Position &position)
{
    gpu::WaitForVerticalBlank();
    gpu::RewindPushBuffer();
    gpu::TargetBackBuffer();
    gpu::ClearDepthStencil(0, 0, 640, 480);
    gpu::Fill(0, 0, 640, 480, 0);
    gpu::ClearOverlay();
    gpu::PrintOverlay("3D Audio HRTF Test (noise)\n\n");
    gpu::PrintOverlay("Right Stick: Pan sound smoothly\n");
    gpu::PrintOverlay("D-PAD      : Incremental steps (10 deg)\n");
    gpu::PrintOverlay("  Left/Right = Azimuth\n");
    gpu::PrintOverlay("  Up/Down    = Elevation\n");
    gpu::PrintOverlay("START        = Exit\n\n");
    gpu::PrintOverlay("Azimuth:   %d deg\n", static_cast<int>(position.azimuth));
    gpu::PrintOverlay("Elevation: %d deg\n", static_cast<int>(position.elevation));
    gpu::DrawOverlay();
    while (gpu::IsBusy()) {
        // Waits for the GPU to finish the frame.
    }
    while (!gpu::FinishFrame()) {
        // Both back buffers are still queued.
    }
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    if (gpu::Initialize() != gpu::InitializeResult::SUCCESS)
        return 1;
    gpu::ShowFrontBuffer();
    if (!SDL_Init(SDL_INIT_GAMEPAD))
        Print("SDL_Init failed: %s\n", SDL_GetError());
    apu::Result started = apu::Initialize();
    if (started != apu::Result::SUCCESS) {
        Print("APU: %s\n", apu::DescribeResult(started));
        return 1;
    }

    // A looping buffer of white noise, mono 16-bit, in contiguous memory the APU reads.
    auto *noise = static_cast<int16_t *>(runtime::memory::AllocateContiguous(NOISE_SAMPLES * sizeof(int16_t)));
    if (noise == nullptr) {
        Print("Out of memory for the noise\n");
        apu::Shutdown();
        return 1;
    }
    std::minstd_rand generator;
    std::uniform_int_distribution<int> sample(-32768, 32767);
    std::generate_n(noise, NOISE_SAMPLES, [&] {
        return static_cast<int16_t>(sample(generator));
    });
    apu::Voice voice;
    apu::Buffer buffer{noise, NOISE_SAMPLES * sizeof(int16_t)};
    bool ready = apu::CreateVoice(voice, {SAMPLE_RATE, 1, 2, apu::Codec::PCM, apu::VoiceType::STATIC_3D}) == apu::Result::SUCCESS
                 && apu::SetMasterGain(voice, 1.5f) == apu::Result::SUCCESS && apu::SetLooping(voice, true) == apu::Result::SUCCESS
                 && apu::SubmitBuffer(voice, buffer) == apu::Result::SUCCESS;
    if (!ready) {
        Print("The 3D voice could not be set up\n");
        apu::Shutdown();
        return 1;
    }
    Position position;
    Place(voice, position);
    if (apu::StartVoice(voice) != apu::Result::SUCCESS)
        Print("The voice did not start\n");

    SDL_Gamepad *gamepad = nullptr;
    Buttons previous;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr)
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            if (event.type == SDL_EVENT_GAMEPAD_REMOVED && gamepad != nullptr && event.gdevice.which == SDL_GetGamepadID(gamepad)) {
                SDL_CloseGamepad(gamepad);
                gamepad = nullptr;
            }
        }
        if (gamepad != nullptr) {
            if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START))
                running = false;
            if (Steer(gamepad, position, previous))
                Place(voice, position);
        }
        DrawFrame(position);
    }

    apu::DestroyVoice(voice);
    runtime::memory::FreeContiguous(noise);
    apu::Shutdown();
    if (gamepad != nullptr)
        SDL_CloseGamepad(gamepad);
    SDL_Quit();
    return 0;
}
