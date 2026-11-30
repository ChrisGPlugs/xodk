// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The status screen every on-console test shows while it runs, so a run that takes minutes never looks hung: the test's
// name, the group of checks running ("> sdl_audio: surround routing 3/5 - Running (2 s)"), the counts of passed and
// failed checks, the last lines of the test's log, and at the end a large PASSED or FAILED that stays up. A test prints
// its check lines through Report, which writes them to the debug output exactly as printf would, so the serial log stays
// as it was, and counts and shows them. The screen is drawn with xodk::debug::screen by a thread of its own a few times a
// second, so the checks run at their usual speed. A test that draws with the GPU shows the debug screen in place of its
// frames while the checks run (Display::OVER_GPU; the checks read their pixels from the GPU's buffers, which do not
// change), and after Finish copies the status onto the frames it keeps drawing (DrawOverFrame, RenderOverFrame).

#pragma once

#include <cstdint>

struct SDL_Renderer;

namespace tests::status {

// What a line of the log says about a check.
enum class Verdict : uint8_t {
    PASS,
    FAIL,
    DEVIATION,  // a known xemu difference: counted apart, not a failure
    SKIP,
    INFO,       // not a check: shown, not counted
};

// Where the status shows while the checks run.
enum class Display : uint8_t {
    DEBUG_SCREEN,  // on the debug screen, while it is on the display (a test that leaves the display to the GPU at times)
    OVER_GPU,      // on the debug screen, put on the display in place of the GPU's frames until Finish
    SDL_RENDERER,  // nowhere until Finish, then over the frames the test presents (RenderOverFrame): SDL's renderer and
                   // windows own the display and the video mode throughout, and some checks read the screen back
};

// Starts the status screen for the test testName, which runs groupCount groups of checks (0 when it does not say).
// Sets the 640 x 480 video mode when no mode is set yet (except for Display::SDL_RENDERER), since the debug screen draws
// into the mode's framebuffer. Lines reported before Start are counted too.
void Start(const char *testName, int groupCount, Display display = Display::DEBUG_SCREEN);

// The next group of checks starts: the screen shows its name (printf-style) and its number of the groups.
void Begin(const char *format, ...) __attribute__((format(printf, 1, 2)));

// A finer step inside the group (a test case of a suite), shown on the line below the group.
void SetDetail(const char *format, ...) __attribute__((format(printf, 1, 2)));

// Prints a line to the debug output exactly as printf(format, ...) does, counts it as verdict and shows it in the log
// (without the "testName: " it starts with).
void Report(Verdict verdict, const char *format, ...) __attribute__((format(printf, 2, 3)));

// Counts and shows a line that is already in the debug output (one SDL's test harness logged), without printing it.
void Count(Verdict verdict, const char *line);

// Another part of the test draws on the screen (SDL's own video tests): the status stops drawing until Resume, which
// turns the video output on (stopping the GPU turns it off), blanks the screen and draws it all again at once (and
// does nothing while the status is not paused).
void Pause();
void Resume();

// The test is done: the screen shows PASSED (green) when no check failed, otherwise FAILED with the count (red), and
// keeps it up. A Report after Finish is still counted and shown. With Display::OVER_GPU the GPU's frames go back on the
// display (while the GPU runs).
void Finish();

// For a test that keeps drawing frames with the GPU after Finish: waits for the GPU to finish the frame and copies the
// status's top rows (the name, the counts and the verdict) over the back buffer. Call it before swapping the frame.
// Does nothing before Finish.
void DrawOverFrame();

// The same for a test that keeps presenting frames with SDL's renderer: draws the status's name, counts and verdict at
// the top of the frame with SDL_RenderDebugText. Call it before SDL_RenderPresent. Does nothing before Finish.
void RenderOverFrame(SDL_Renderer *renderer);

}  // namespace tests::status
