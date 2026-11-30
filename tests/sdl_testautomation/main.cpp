// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's conformance tests on the console: SDL's own testautomation program, its suites and SDL_test library built by
// `make sdl_tests` (src/engines/sdl3/sdl3_test.mk), run with its arguments baked in, since the console has no command
// line. SDL's harness logs each test and each suite's result to the debug output; the last line here says whether every
// suite passed. The status screen (tests/common/test_status.hpp) follows the harness's log: the suite and test case
// running, the tests passed and failed, and the verdict. The tests write files by relative paths, so they run in a
// folder on E: (the title's own folder, D:, is the read-only disc).

#include <SDL3/SDL.h>
#include <SDL3/SDL_test.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <xodk.hpp>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

#include "test_status.hpp"

// testautomation.c's main, renamed by its build.
extern "C" int SDL_testautomation_main(int argumentCount, char **arguments);

// The video suite (testautomation_video.c), whose cases this test may switch off.
extern "C" SDLTest_TestSuiteReference videoTestSuite;

// SDL's tests recurse and keep large buffers on the stack: main gets 1 MB.
extern "C" const unsigned long xodk_main_thread_stack_size = 1024 * 1024;

namespace status = tests::status;

namespace {

// The arguments: no terminal colours in the log, and a fixed seed, so a run can be repeated exactly.
char programName[] = "testautomation";
char noColor[] = "--no-color";
char seedOption[] = "--seed";
char seed[] = "XODK0000";
char *arguments[] = {programName, noColor, seedOption, seed, nullptr};

// Cases written for desktop windows that XODK does not have by design: SDL windows are full screen only, so a window
// keeps the display's size and position whatever size or place it is given. The harness counts them as skipped.
constexpr std::array<std::string_view, 2> FULL_SCREEN_ONLY_CASES = {"video_getSetWindowSize", "video_setWindowCenteredOnDisplay"};

// Copies of the video suite's cases, those above switched off, and the list the suite then points at.
std::vector<SDLTest_TestCaseReference> videoCases;
std::vector<const SDLTest_TestCaseReference *> videoCaseList;

// Points the video suite at copies of its cases with the full-screen-only ones switched off.
void SkipFullScreenOnlyCases()
{
    for (const SDLTest_TestCaseReference **entry = videoTestSuite.testCases; *entry != nullptr; entry++)
        videoCases.push_back(**entry);
    for (SDLTest_TestCaseReference &testCase : videoCases) {
        for (std::string_view name : FULL_SCREEN_ONLY_CASES) {
            if (testCase.name != nullptr && name == testCase.name) {
                testCase.enabled = TEST_DISABLED;
                std::printf("sdl_testautomation: skipping %s (SDL windows are full screen only)\n", testCase.name);
            }
        }
        videoCaseList.push_back(&testCase);
    }
    videoCaseList.push_back(nullptr);
    videoTestSuite.testCases = videoCaseList.data();
}

// --- The status screen

// The suites testautomation.c runs, and those whose test cases draw with SDL's renderer or change the video mode: the
// status screen stops drawing during each of their cases (the framebuffer it draws into may be replaced) and is drawn
// again after it.
constexpr int SUITE_COUNT = 26;
constexpr std::array<std::string_view, 2> SCREEN_SUITES = {"Render", "Video"};

// Whether the suite running is one of SCREEN_SUITES.
bool inScreenSuite = false;

// SDL's log output before this test's: every message still goes there, so the debug output stays as it was.
SDL_LogOutputFunction forwardedOutput = nullptr;
void *forwardedUserData = nullptr;

// The name in quotes after marker in message ("===== Test Suite 3: 'Events' started"), or empty.
std::string_view QuotedNameAfter(std::string_view message, std::string_view marker)
{
    size_t at = message.find(marker);
    if (at == std::string_view::npos)
        return {};
    size_t start = message.find('\'', at);
    size_t end = start == std::string_view::npos ? start : message.find('\'', start + 1);
    if (end == std::string_view::npos)
        return {};
    return message.substr(start + 1, end - start - 1);
}

// Follows the harness's log: a suite starting is the next group, a test case its detail, each test's result a line.
void FollowHarness(std::string_view message)
{
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == ' '))
        message.remove_suffix(1);
    std::string_view suite = QuotedNameAfter(message, "===== Test Suite ");
    if (!suite.empty() && message.ends_with("' started")) {
        inScreenSuite = std::find(SCREEN_SUITES.begin(), SCREEN_SUITES.end(), suite) != SCREEN_SUITES.end();
        status::Begin("%.*s", static_cast<int>(suite.size()), suite.data());
        return;
    }
    std::string_view testCase = QuotedNameAfter(message, "----- Test Case ");
    if (!testCase.empty()) {
        if (inScreenSuite)
            status::Pause();
        status::SetDetail("%.*s", static_cast<int>(testCase.size()), testCase.data());
        return;
    }
    size_t result = message.find(">>> ");
    if (result == std::string_view::npos)
        return;
    std::string line(message.substr(result + 4));
    if (!line.starts_with("Test '")) {
        inScreenSuite = false;
        status::Count(status::Verdict::INFO, line.c_str());
        status::Resume();
        return;
    }
    std::string_view outcome = std::string_view(line).substr(line.find("': ") + 3);
    status::Verdict verdict = status::Verdict::FAIL;
    if (outcome.starts_with("Passed"))
        verdict = status::Verdict::PASS;
    else if (outcome.starts_with("Skipped (Disabled)") || outcome.starts_with("Skipped (Programmatically)"))
        verdict = status::Verdict::SKIP;
    status::Count(verdict, line.c_str());
    status::Resume();
}

void SDLCALL ShowAndForward(void *, int category, SDL_LogPriority priority, const char *message)
{
    forwardedOutput(forwardedUserData, category, priority, message);
    FollowHarness(message);
}

}  // namespace

int main()
{
    std::printf("sdl_testautomation: starting\n");
    const char *folder = "E:\\XODK\\testautomation";
    if (!xodk::console::storage::MountDrive('E', "\\Device\\Harddisk0\\Partition1\\") || !SDL_CreateDirectory("E:\\XODK") || !SDL_CreateDirectory(folder)
        || chdir(folder) != 0)
        std::printf("sdl_testautomation: no folder on E: to run in; the tests that write files fail\n");
    SkipFullScreenOnlyCases();
    status::Start("sdl_testautomation", SUITE_COUNT);
    SDL_GetLogOutputFunction(&forwardedOutput, &forwardedUserData);
    SDL_SetLogOutputFunction(ShowAndForward, nullptr);
    int result = SDL_testautomation_main(4, arguments);
    std::printf("sdl_testautomation: finished, %s (result %d)\n", result == 0 ? "ALL PASSED" : "FAILURES", result);
    status::Resume();
    status::Finish();
    // The title stays on, so the dashboard does not start it again.
    while (true)
        SDL_Delay(1000);
}
