// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Toasts: a short message ("Saved", "Controller disconnected") over the screen for a few seconds, which needs no answer
// and does not stop the title. A title shows one with SDL_SetHint("XODK_TOAST", "Saved"); "XODK_TOAST_DURATION" gives
// its time on screen in milliseconds (3 s by default). SDL 3.4 has no notification call, and XODK adds no SDL headers,
// so the hint is the way in, as XODK's other hints are. Each new value shows a toast, and the driver
// resets the hint once it took it, so the same text can be shown again.
//
// The toast is a one-line box near the top of the screen (the bottom while the on-screen keyboard is at the top), drawn
// as the keyboard is: by SDL's renderer with the GPU into each frame it presents (the frame overlay's toast layer), after
// each copy of the window's surface to the screen, and into the frame on screen at each event pump when the GPU shows
// frames without SDL's renderer. Once its time is up, it is left out of the next frame, or the window's surface is
// copied again.

#include "video/sdl_video.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <xodk/graphics/video.hpp>
#include <string_view>

namespace xodk::graphics::sdl {

namespace {

constexpr Uint64 DEFAULT_DURATION_MS = 3000;
constexpr size_t MAXIMUM_TEXT = 79;

// --- The look

// The box sits a fifteenth of the screen's height from its edge, inside the part every television shows.
constexpr int EDGE_FRACTION = 15;
constexpr int PADDING_X = 16;
constexpr int PADDING_Y = 10;
constexpr int BORDER_WIDTH = 2;
constexpr int TEXT_SCALE = 2;

// --- The toast's state

using ToastText = std::array<char, MAXIMUM_TEXT + 1>;

// A toast asked for and not yet taken: any thread may ask (SDL_SetHint runs the hint's callback on the caller's
// thread), the event pump or the renderer takes it.
struct PendingToast {
    SDL_SpinLock lock = 0;
    bool waiting = false;
    ToastText text{};
    // 0: the duration hint's, read when the toast is taken.
    Uint64 milliseconds = 0;
    bool fromHint = false;
};

struct Toast {
    bool shown = false;
    ToastText text{};
    Uint64 hideAt = 0;
    // The toast drawn in the screen's format, made again when it changes, and where it goes on screen.
    SDL_Surface *image = nullptr;
    bool imageCurrent = false;
    SDL_Point position{0, 0};
    // Changes each time the image is drawn again, for the renderer's copy of it.
    uint32_t generation = 0;
    // Where the processor drew it on screen last (empty: nowhere), to take it off again.
    SDL_Rect drawnArea{0, 0, 0, 0};
    bool following = false;
};

PendingToast pending;
Toast toast;

void CopyText(ToastText &destination, std::string_view text)
{
    size_t length = std::min(text.size(), MAXIMUM_TEXT);
    std::copy_n(text.data(), length, destination.data());
    destination[length] = '\0';
}

void Queue(std::string_view text, Uint64 milliseconds, bool fromHint)
{
    SDL_LockSpinlock(&pending.lock);
    CopyText(pending.text, text);
    pending.milliseconds = milliseconds;
    pending.fromHint = fromHint;
    pending.waiting = true;
    SDL_UnlockSpinlock(&pending.lock);
}

Uint64 DurationFromHint()
{
    const char *value = SDL_GetHint(TOAST_DURATION_HINT);
    if (value == nullptr || *value == '\0')
        return DEFAULT_DURATION_MS;
    return SDL_strtoull(value, nullptr, 10);
}

// Takes the toast asked for last, if any, in place of the one shown; true when it took one.
bool TakePending()
{
    SDL_LockSpinlock(&pending.lock);
    bool taken = pending.waiting;
    ToastText text = pending.text;
    Uint64 milliseconds = pending.milliseconds;
    bool fromHint = pending.fromHint;
    pending.waiting = false;
    SDL_UnlockSpinlock(&pending.lock);
    if (!taken)
        return false;
    if (fromHint) {
        milliseconds = DurationFromHint();
        // The same text set again is a change again, so it shows again.
        SDL_ResetHint(TOAST_HINT);
    }
    toast.text = text;
    toast.hideAt = SDL_GetTicks() + milliseconds;
    toast.shown = toast.text[0] != '\0' && milliseconds > 0;
    toast.imageCurrent = false;
    return true;
}

void SDLCALL ToastHintChanged(void *, const char *, const char *, const char *newValue)
{
    if (newValue != nullptr && *newValue != '\0')
        Queue(newValue, 0, true);
}

// Whether the toast shown has had its time; it is no longer shown then.
bool Expire()
{
    if (!toast.shown || SDL_GetTicks() < toast.hideAt)
        return false;
    toast.shown = false;
    return true;
}

// --- Drawing

// The scale that fits the text on a screen width wide (the text is cut where even scale 1 is too wide).
int ScaleFor(std::string_view text, int width)
{
    return TextWidth(text, TEXT_SCALE) + 2 * PADDING_X <= width ? TEXT_SCALE : 1;
}

void DrawImage(SDL_Surface *image, std::string_view text, int scale)
{
    SDL_Rect whole{0, 0, image->w, image->h};
    DrawFrame(image, whole, SDL_MapSurfaceRGB(image, 40, 40, 44), SDL_MapSurfaceRGB(image, 205, 202, 53), BORDER_WIDTH);
    DrawText(image, PADDING_X, (image->h - GLYPH_SIZE * scale) / 2, text, scale, SDL_MapSurfaceRGB(image, 240, 240, 240));
}

// Makes the toast's image (in format, for a screen of the size given) again when its text or the screen changed, and
// places it; false when there is no memory for it.
bool PrepareImage(int screenWidth, int screenHeight, SDL_PixelFormat format)
{
    int margin = screenHeight / EDGE_FRACTION;
    int maximumWidth = screenWidth - 2 * margin;
    std::string_view text(toast.text.data());
    int scale = ScaleFor(text, maximumWidth);
    size_t fitting = static_cast<size_t>(std::max(0, (maximumWidth - 2 * PADDING_X) / (GLYPH_SIZE * scale)));
    text = text.substr(0, std::min(text.size(), fitting));
    int width = TextWidth(text, scale) + 2 * PADDING_X;
    int height = GLYPH_SIZE * scale + 2 * PADDING_Y;
    if (toast.image != nullptr && (toast.image->format != format || toast.image->w != width || toast.image->h != height)) {
        SDL_DestroySurface(toast.image);
        toast.image = nullptr;
    }
    if (toast.image == nullptr) {
        toast.image = SDL_CreateSurface(width, height, format);
        if (toast.image == nullptr)
            return false;
        toast.imageCurrent = false;
    }
    if (!toast.imageCurrent) {
        DrawImage(toast.image, text, scale);
        toast.imageCurrent = true;
        toast.generation++;
    }
    int y = IsScreenKeyboardAtTop() ? screenHeight - margin - height : margin;
    toast.position = SDL_Point{(screenWidth - width) / 2, y};
    return true;
}

void DrawOn(SDL_Surface *screen)
{
    if (!PrepareImage(screen->w, screen->h, screen->format))
        return;
    SDL_Rect destination{toast.position.x, toast.position.y, toast.image->w, toast.image->h};
    SDL_BlitSurface(toast.image, nullptr, screen, &destination);
    toast.drawnArea = destination;
}

// The frame overlay's source: the toast, for SDL's renderer to draw into the frame it presents.
bool ToastOverFrame(int screenWidth, int screenHeight, FrameOverlay *overlay)
{
    TakePending();
    Expire();
    if (!toast.shown)
        return false;
    SDL_PixelFormat format = FormatOfDepth(video::GetMode().bitsPerPixel);
    if (!PrepareImage(screenWidth, screenHeight, format))
        return false;
    overlay->image = toast.image;
    overlay->position = toast.position;
    overlay->generation = toast.generation;
    return true;
}

// Draws the toast on the screen now, unless SDL's renderer draws it into each frame it presents.
void DrawOnScreen()
{
    if (RendererDrawsFrameOverlay())
        return;
    SDL_Surface *screen = WrapScreen();
    if (screen == nullptr)
        return;
    DrawOn(screen);
    FlushScreen();
    SDL_DestroySurface(screen);
}

// Takes what the processor drew of the toast off the screen: the window's surface is copied again (with what is shown
// over it now), a frame the GPU shows next covers it, and a screen without either is cleared there.
void EraseFromScreen()
{
    SDL_Rect area = toast.drawnArea;
    toast.drawnArea = SDL_Rect{0, 0, 0, 0};
    if (area.w == 0 || IsGpuShowingFrames() || RedrawWindowSurface())
        return;
    SDL_Surface *screen = WrapScreen();
    if (screen == nullptr)
        return;
    SDL_FillSurfaceRect(screen, &area, SDL_MapSurfaceRGB(screen, 0, 0, 0));
    FlushScreen();
    SDL_DestroySurface(screen);
}

}  // namespace

void ShowToast(const char *text, Uint64 milliseconds)
{
    Queue(text != nullptr ? text : "", milliseconds, false);
}

void StartToasts()
{
    if (toast.following)
        return;
    SetFrameOverlaySource(FrameOverlayLayer::TOAST, ToastOverFrame);
    // Runs the callback with the hint's value now, so a toast asked for before SDL_Init shows too.
    toast.following = SDL_AddHintCallback(TOAST_HINT, ToastHintChanged, nullptr);
}

void StopToasts()
{
    if (toast.following)
        SDL_RemoveHintCallback(TOAST_HINT, ToastHintChanged, nullptr);
    toast.following = false;
    SetFrameOverlaySource(FrameOverlayLayer::TOAST, nullptr);
    ResetToast();
}

void PumpToast()
{
    if (TakePending()) {
        // A toast that replaces another comes off with it, as the new one may be smaller.
        EraseFromScreen();
        if (toast.shown)
            DrawOnScreen();
        return;
    }
    if (Expire()) {
        EraseFromScreen();
        return;
    }
    // Each frame the GPU shows without SDL's renderer is drawn without the toast.
    if (toast.shown && IsGpuShowingFrames())
        DrawOnScreen();
}

void DrawToastOver(SDL_Surface *screen)
{
    if (toast.shown)
        DrawOn(screen);
}

void ResetToast()
{
    toast.shown = false;
    toast.drawnArea = SDL_Rect{0, 0, 0, 0};
    if (toast.image != nullptr) {
        SDL_DestroySurface(toast.image);
        toast.image = nullptr;
    }
}

}  // namespace xodk::graphics::sdl
