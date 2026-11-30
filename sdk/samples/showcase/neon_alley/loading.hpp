// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The start-up's loading: set-up work
// that takes seconds runs on threads of its own while the GL thread keeps the splash moving. Only the GL thread (the
// one that made the GL context) touches the GL: a loading thread hands its GL calls over with RunOnGraphicsThread and
// waits while the GL thread runs them between two frames (ServiceGraphicsWork).

#pragma once

#include <atomic>
#include <functional>
#include <thread>

namespace neon_alley {

// Runs work on the GL thread: at once when called on it (or when no loading thread is running), otherwise queued for
// the GL thread's next ServiceGraphicsWork and waited for.
void RunOnGraphicsThread(const std::function<void()> &work);

// Runs the GL work the loading threads are waiting for (call on the GL thread between frames) and returns how many
// pieces it ran.
int ServiceGraphicsWork();

// How many pieces of GL work loading threads have handed over so far (the texture uploads: the loading's progress).
[[nodiscard]] int CountGraphicsWork();

// A piece of loading on a thread of its own, at low priority so the splash's frames come first.
struct LoadingTask {
    std::thread thread;
    std::atomic<bool> finished;
};

// Starts work on the task's thread; the caller is taken to be the GL thread.
void StartLoadingTask(LoadingTask &task, std::function<void()> work);
[[nodiscard]] bool IsLoadingTaskFinished(const LoadingTask &task);
// Waits for the task's thread to end (once it is finished, this returns at once).
void JoinLoadingTask(LoadingTask &task);

}  // namespace neon_alley
