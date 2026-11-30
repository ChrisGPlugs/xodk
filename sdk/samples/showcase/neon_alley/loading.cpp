// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The loading threads and their hand-over of GL work to the GL thread (loading.hpp). A loading thread queues its work
// under a ticket and sleeps until the GL thread has run that ticket; the GL thread runs what is queued between frames.

#include "loading.hpp"

#include <SDL3/SDL.h>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace neon_alley {

namespace {

// The thread that made the GL context (the one that started the loading tasks); none before the first task.
std::atomic<std::thread::id> graphicsThread{};

// The queued GL work and its tickets, under handOverLock: each piece of work gets the next ticket, and the GL thread
// counts the tickets it has run.
std::mutex handOverLock;
std::condition_variable handOverChanged;
std::deque<const std::function<void()> *> queuedWork;
int ticketsIssued = 0;
int ticketsRun = 0;

}  // namespace

void RunOnGraphicsThread(const std::function<void()> &work)
{
    std::thread::id graphics = graphicsThread.load();
    if (graphics == std::thread::id{} || graphics == std::this_thread::get_id()) {
        work();
        return;
    }
    std::unique_lock lock(handOverLock);
    queuedWork.push_back(&work);
    int ticket = ++ticketsIssued;
    handOverChanged.wait(lock, [ticket] {
        return ticketsRun >= ticket;
    });
}

int ServiceGraphicsWork()
{
    std::unique_lock lock(handOverLock);
    int ran = 0;
    while (!queuedWork.empty()) {
        const std::function<void()> *work = queuedWork.front();
        queuedWork.pop_front();
        // The thread that queued it is asleep until its ticket has run, so the work it refers to stays alive.
        (*work)();
        ticketsRun++;
        ran++;
    }
    if (ran > 0)
        handOverChanged.notify_all();
    return ran;
}

int CountGraphicsWork()
{
    std::lock_guard lock(handOverLock);
    return ticketsRun;
}

void StartLoadingTask(LoadingTask &task, std::function<void()> work)
{
    graphicsThread.store(std::this_thread::get_id());
    task.finished.store(false);
    task.thread = std::thread([&task, work = std::move(work)] {
        // Below the GL thread, so a frame of the splash never waits for the loading.
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
        work();
        task.finished.store(true);
    });
}

bool IsLoadingTaskFinished(const LoadingTask &task)
{
    return task.finished.load();
}

void JoinLoadingTask(LoadingTask &task)
{
    if (task.thread.joinable())
        task.thread.join();
}

}  // namespace neon_alley
