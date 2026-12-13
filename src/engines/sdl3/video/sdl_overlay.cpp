// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Drawing over the screen for the message box, the on-screen keyboard and toasts: the buffer the display scans out as an SDL
// surface, the frame overlay SDL's renderer draws into each frame it presents, text in SDL's built-in debug font (the
// one SDL_RenderDebugText draws), and the gamepads read through xodk::input's XID driver, so both work with SDL's
// renderer, with the window's surface, and before SDL starts.

#include "video/sdl_video.h"

extern "C" {
#include <../src/render/SDL_render_debug_font.h>
}

#include <array>
#include <xodk/graphics/gpu.hpp>
#include <xodk/graphics/video.hpp>
#include <xodk/input/usb.hpp>
#include <xodk/input/xid.hpp>

namespace xodk::graphics::sdl {

// --- The screen

SDL_PixelFormat FormatOfDepth(int bitsPerPixel)
{
    switch (bitsPerPixel) {
    case 15:
        return SDL_PIXELFORMAT_XRGB1555;
    case 16:
        return SDL_PIXELFORMAT_RGB565;
    default:
        return SDL_PIXELFORMAT_XRGB8888;
    }
}

int DepthOfFormat(SDL_PixelFormat format)
{
    switch (format) {
    case SDL_PIXELFORMAT_XRGB1555:
        return 15;
    case SDL_PIXELFORMAT_RGB565:
        return 16;
    default:
        return 32;
    }
}

bool IsGpuShowingFrames()
{
    return gpu::GetFrontBuffer() != nullptr;
}

SDL_Surface *WrapScreen()
{
    video::VideoMode mode = video::GetMode();
    if (mode.width == 0)
        return nullptr;
    SDL_PixelFormat format = FormatOfDepth(mode.bitsPerPixel);
    uint32_t *frontBuffer = gpu::GetFrontBuffer();
    if (frontBuffer != nullptr) {
        return SDL_CreateSurfaceFrom(static_cast<int>(gpu::GetFramebufferWidth()), static_cast<int>(gpu::GetFramebufferHeight()), format, frontBuffer,
                                     static_cast<int>(gpu::GetFramebufferPitch()));
    }
    uint8_t *framebuffer = video::GetFramebuffer();
    if (framebuffer == nullptr)
        return nullptr;
    return SDL_CreateSurfaceFrom(mode.width, mode.height, format, framebuffer, mode.width * SDL_BYTESPERPIXEL(format));
}

void FlushScreen()
{
    video::FlushFramebuffer();
}

void SettleScreen()
{
    // Two frames may be queued; each flips at its own vertical blank, and a blank without a flip means none is left.
    constexpr int MAXIMUM_QUEUED_FLIPS = 3;
    if (!IsGpuShowingFrames())
        return;
    gpu::WaitForIdle();
    for (int flip = 0; flip < MAXIMUM_QUEUED_FLIPS; flip++) {
        const uint32_t *shown = gpu::GetFrontBuffer();
        gpu::WaitForVerticalBlank();
        if (gpu::GetFrontBuffer() == shown)
            break;
    }
}

// --- Drawing into each frame SDL's renderer presents

namespace {

std::array<FrameOverlaySource, FRAME_OVERLAY_LAYERS> frameOverlaySources{};
int renderersDrawingFrameOverlay = 0;

}  // namespace

void SetFrameOverlaySource(FrameOverlayLayer layer, FrameOverlaySource source)
{
    frameOverlaySources[static_cast<size_t>(layer)] = source;
}

bool GetFrameOverlay(int layer, int screenWidth, int screenHeight, FrameOverlay *overlay)
{
    if (layer < 0 || layer >= FRAME_OVERLAY_LAYERS)
        return false;
    FrameOverlaySource source = frameOverlaySources[static_cast<size_t>(layer)];
    if (source == nullptr)
        return false;
    return source(screenWidth, screenHeight, overlay) && overlay->image != nullptr;
}

void SetRendererDrawsFrameOverlay(bool draws)
{
    renderersDrawingFrameOverlay += draws ? 1 : -1;
    if (renderersDrawingFrameOverlay < 0)
        renderersDrawingFrameOverlay = 0;
}

bool RendererDrawsFrameOverlay()
{
    return renderersDrawingFrameOverlay > 0;
}

// --- Text

namespace {

// The font's glyphs: 8 bytes each, a row per byte with its leftmost pixel in bit 0, for the characters 33-126 and
// 161-255; the last one stands for every other character.
constexpr Uint32 FIRST_GLYPH = 33;
constexpr Uint32 FIRST_UPPER_GLYPH = 161;
constexpr Uint32 UPPER_GLYPH_OFFSET = 67;

// The glyph of character, or null for a blank one.
const Uint8 *GlyphOf(Uint32 character)
{
    if (character < FIRST_GLYPH || (character >= 127 && character < FIRST_UPPER_GLYPH))
        return nullptr;
    Uint32 index;
    if (character < 127)
        index = character - FIRST_GLYPH;
    else
        index = character - UPPER_GLYPH_OFFSET;
    if (index >= SDL_DEBUG_FONT_NUM_GLYPHS)
        index = SDL_DEBUG_FONT_NUM_GLYPHS - 1;
    return &SDL_RenderDebugTextFontData[index * GLYPH_SIZE];
}

}  // namespace

// The characters of UTF-8 text (malformed bytes and characters past Latin-1 as '?', which the debug font draws).
template <typename Visit>
void ForEachCharacter(std::string_view text, Visit visit)
{
    const char *cursor = text.data();
    size_t left = text.size();
    while (left > 0) {
        Uint32 character = SDL_StepUTF8(&cursor, &left);
        visit(character <= 0xFF ? character : static_cast<Uint32>('?'));
    }
}

int TextWidth(std::string_view text, int scale)
{
    int characters = 0;
    ForEachCharacter(text, [&characters](Uint32) {
        characters++;
    });
    return characters * GLYPH_SIZE * scale;
}

void DrawText(SDL_Surface *surface, int x, int y, std::string_view text, int scale, Uint32 color)
{
    ForEachCharacter(text, [&](Uint32 character) {
        const Uint8 *glyph = GlyphOf(character);
        if (glyph != nullptr) {
            for (int row = 0; row < GLYPH_SIZE; row++) {
                for (int column = 0; column < GLYPH_SIZE; column++) {
                    if ((glyph[row] & (1 << column)) == 0)
                        continue;
                    SDL_Rect dot{x + column * scale, y + row * scale, scale, scale};
                    SDL_FillSurfaceRect(surface, &dot, color);
                }
            }
        }
        x += GLYPH_SIZE * scale;
    });
}

void DrawFrame(SDL_Surface *surface, const SDL_Rect &rectangle, Uint32 fill, Uint32 border, int borderWidth)
{
    SDL_FillSurfaceRect(surface, &rectangle, border);
    SDL_Rect inside{rectangle.x + borderWidth, rectangle.y + borderWidth, rectangle.w - 2 * borderWidth, rectangle.h - 2 * borderWidth};
    SDL_FillSurfaceRect(surface, &inside, fill);
}

// --- The gamepads

namespace {

// An analog button or trigger counts as held from this far down (0 to 255), a stick from this far out.
constexpr uint8_t ANALOG_HELD = 48;
constexpr int STICK_HELD = 16000;

// How often the hubs are walked for pads that come and go while a pad reader waits.
constexpr Uint64 HUB_POLL_INTERVAL_MS = input::usb::DEFAULT_HUB_POLL_INTERVAL_MS;

// A held direction repeats after this long, then this often.
constexpr Uint64 REPEAT_DELAY_MS = 400;
constexpr Uint64 REPEAT_INTERVAL_MS = 120;

// The buttons a pad held in its last report.
struct HeldPad {
    uint32_t uniqueId;
    uint32_t held;
};

// The pads' held buttons, by unique id; when the hubs were last walked; whether the USB host was started here.
HeldPad heldPads[input::xid::MAX_DEVICES];
Uint64 lastHubPoll = 0;
bool padsStarted = false;

uint32_t ButtonsOf(const input::xid::GamepadReport &report)
{
    uint32_t held = 0;
    if ((report.buttons & input::xid::GAMEPAD_DPAD_UP) != 0 || report.leftStickY > STICK_HELD)
        held |= PAD_UP;
    if ((report.buttons & input::xid::GAMEPAD_DPAD_DOWN) != 0 || report.leftStickY < -STICK_HELD)
        held |= PAD_DOWN;
    if ((report.buttons & input::xid::GAMEPAD_DPAD_LEFT) != 0 || report.leftStickX < -STICK_HELD)
        held |= PAD_LEFT;
    if ((report.buttons & input::xid::GAMEPAD_DPAD_RIGHT) != 0 || report.leftStickX > STICK_HELD)
        held |= PAD_RIGHT;
    if (report.a >= ANALOG_HELD)
        held |= PAD_A;
    if (report.b >= ANALOG_HELD)
        held |= PAD_B;
    if (report.x >= ANALOG_HELD)
        held |= PAD_X;
    if (report.y >= ANALOG_HELD)
        held |= PAD_Y;
    if ((report.buttons & input::xid::GAMEPAD_START) != 0)
        held |= PAD_START;
    if ((report.buttons & input::xid::GAMEPAD_BACK) != 0)
        held |= PAD_BACK;
    if (report.leftTrigger >= ANALOG_HELD)
        held |= PAD_LEFT_TRIGGER;
    if (report.rightTrigger >= ANALOG_HELD)
        held |= PAD_RIGHT_TRIGGER;
    if (report.black >= ANALOG_HELD)
        held |= PAD_BLACK;
    if (report.white >= ANALOG_HELD)
        held |= PAD_WHITE;
    if ((report.buttons & input::xid::GAMEPAD_LEFT_THUMB) != 0)
        held |= PAD_LEFT_THUMB;
    if ((report.buttons & input::xid::GAMEPAD_RIGHT_THUMB) != 0)
        held |= PAD_RIGHT_THUMB;
    return held;
}

// Whether a game controller's report is its input report: report 0, of 20 bytes.
bool IsGamepadReport(size_t length, const input::xid::GamepadReport &report)
{
    return length >= sizeof(report) && report.reportId == 0 && report.length == sizeof(report);
}

// Walks the hubs now and then, for pads that come and go while a pad reader waits.
void PollHubsNowAndThen()
{
    Uint64 now = SDL_GetTicks();
    if (now - lastHubPoll >= HUB_POLL_INTERVAL_MS) {
        input::usb::PollHubs();
        lastHubPoll = now;
    }
}

// The entry for the pad with uniqueId, taking a free one (or the first) for a new pad.
HeldPad &HeldPadOf(uint32_t uniqueId)
{
    for (HeldPad &pad : heldPads) {
        if (pad.uniqueId == uniqueId)
            return pad;
    }
    for (HeldPad &pad : heldPads) {
        if (input::xid::FindDevice(pad.uniqueId) == nullptr) {
            pad = HeldPad{uniqueId, 0};
            return pad;
        }
    }
    heldPads[0] = HeldPad{uniqueId, 0};
    return heldPads[0];
}

}  // namespace

void StartPads()
{
    if (padsStarted)
        return;
    input::usb::Start();
    input::xid::RegisterDriver();
    padsStarted = true;
}

void ForgetHeldButtons()
{
    for (HeldPad &pad : heldPads)
        pad.held = 0;
}

uint32_t ReadPads()
{
    StartPads();
    PollHubsNowAndThen();
    uint32_t held = 0;
    for (input::xid::Device *device = input::xid::FirstDevice(); device != nullptr; device = input::xid::NextDevice(device)) {
        if (input::xid::GetClass(device) != input::xid::DeviceClass::GAME_CONTROLLER)
            continue;
        HeldPad &pad = HeldPadOf(input::xid::GetUniqueId(device));
        input::xid::GamepadReport report;
        size_t length = input::xid::TakeReport(device, &report, sizeof(report));
        if (IsGamepadReport(length, report))
            pad.held = ButtonsOf(report);
        held |= pad.held;
    }
    return held;
}

uint32_t PeekPads()
{
    StartPads();
    // SDL's joystick driver walks the hubs itself while it runs.
    if (!SDL_WasInit(SDL_INIT_JOYSTICK))
        PollHubsNowAndThen();
    uint32_t held = 0;
    for (input::xid::Device *device = input::xid::FirstDevice(); device != nullptr; device = input::xid::NextDevice(device)) {
        if (input::xid::GetClass(device) != input::xid::DeviceClass::GAME_CONTROLLER)
            continue;
        HeldPad &pad = HeldPadOf(input::xid::GetUniqueId(device));
        input::xid::GamepadReport report;
        size_t length = input::xid::PeekReport(device, &report, sizeof(report));
        pad.held = IsGamepadReport(length, report) ? ButtonsOf(report) : 0;
        held |= pad.held;
    }
    return held;
}

uint32_t PadPresses::Update(uint32_t held, Uint64 nowMilliseconds)
{
    uint32_t pressed = held & ~previous;
    uint32_t directions = held & PAD_DIRECTIONS;
    if ((pressed & PAD_DIRECTIONS) != 0) {
        nextRepeat = nowMilliseconds + REPEAT_DELAY_MS;
    } else if (directions != 0 && directions == (previous & PAD_DIRECTIONS) && nowMilliseconds >= nextRepeat) {
        pressed |= directions;
        nextRepeat = nowMilliseconds + REPEAT_INTERVAL_MS;
    }
    previous = held;
    return pressed;
}

void PadPresses::Ignore(uint32_t held)
{
    previous = held;
}

}  // namespace xodk::graphics::sdl
