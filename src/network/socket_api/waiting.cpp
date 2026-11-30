// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Waiting on descriptors: poll() (<poll.h>), select() and pselect() (<sys/select.h>, the fd_set of sys/_select.h that
// Winsock code shares), on the stack's wait (stack.h). Files and the console are always ready, as POSIX says of
// regular files; sockets are waited on together. A failed connect is reported as POSIX reports it (writable, POLLERR)
// and as Winsock does (in select's exceptSet), so code of either family sees it.

#include <poll.h>

#include <cerrno>
#include <chrono>
#include <climits>
#include <new>
#include "network/socket_api/socket_api.h"
#include "network/socket_api/stack.h"
#include "runtime/c/descriptors.h"
#include <sys/select.h>
#include <sys/time.h>
#include <thread>

namespace xodk::network::socket_api {

namespace {

// A few descriptors are waited on with buffers on the stack; more take them from the heap.
constexpr size_t WAITS_ON_STACK = 16;

constexpr int MILLISECONDS_PER_SECOND = 1000;
constexpr int MICROSECONDS_PER_MILLISECOND = 1000;

// A buffer of count waits: on the stack when it is small.
template <typename Wait>
class WaitBuffer {
public:
    explicit WaitBuffer(size_t count) : waits(count <= WAITS_ON_STACK ? onStack : new (std::nothrow) Wait[count]) {}

    ~WaitBuffer()
    {
        if (waits != onStack)
            delete[] waits;
    }

    WaitBuffer(const WaitBuffer &) = delete;
    WaitBuffer &operator=(const WaitBuffer &) = delete;

    Wait *Get()
    {
        return waits;
    }

private:
    Wait onStack[WAITS_ON_STACK];
    Wait *waits;
};

// Milliseconds for a select timeout (null: -1, as long as it takes), rounded up.
int MillisecondsOf(const timeval *timeout)
{
    if (timeout == nullptr)
        return -1;
    long long milliseconds = static_cast<long long>(timeout->tv_sec) * MILLISECONDS_PER_SECOND +
                             (timeout->tv_usec + MICROSECONDS_PER_MILLISECOND - 1) / MICROSECONDS_PER_MILLISECOND;
    if (milliseconds < 0)
        return 0;
    return milliseconds > INT_MAX ? INT_MAX : static_cast<int>(milliseconds);
}

}  // namespace

// --- Descriptors

int WaitOnDescriptors(DescriptorWait *waits, size_t count, int timeout)
{
    WaitBuffer<StackWait> stackWaits(count);
    WaitBuffer<size_t> stackIndices(count);
    if (stackWaits.Get() == nullptr || stackIndices.Get() == nullptr) {
        errno = ENOMEM;
        return -1;
    }
    size_t socketCount = 0;
    int ready = 0;
    for (size_t index = 0; index < count; index++) {
        DescriptorWait &wait = waits[index];
        wait.readable = false;
        wait.writable = false;
        wait.failed = false;
        wait.invalid = false;
        if (!runtime::c::IsOpenDescriptor(wait.descriptor)) {
            wait.invalid = true;
            ready++;
            continue;
        }
        int stackSocket = runtime::c::NetworkSocketOf(wait.descriptor);
        if (stackSocket < 0) {
            wait.readable = wait.wantRead;
            wait.writable = wait.wantWrite;
            ready += wait.readable || wait.writable ? 1 : 0;
            continue;
        }
        stackWaits.Get()[socketCount] = StackWait{stackSocket, wait.wantRead, wait.wantWrite, false, false, false, false};
        stackIndices.Get()[socketCount] = index;
        socketCount++;
    }
    if (socketCount == 0) {
        // Nothing that can become ready: the timeout is waited out, as poll() with no descriptors does (a timeout of
        // -1 would wait for ever).
        if (ready == 0 && timeout > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(timeout));
        return ready;
    }
    int socketsReady = WaitOnStackSockets(stackWaits.Get(), socketCount, ready > 0 ? 0 : timeout);
    if (socketsReady < 0)
        return -1;
    for (size_t entry = 0; entry < socketCount; entry++) {
        const StackWait &stackWait = stackWaits.Get()[entry];
        DescriptorWait &wait = waits[stackIndices.Get()[entry]];
        wait.readable = stackWait.readable;
        wait.writable = stackWait.writable;
        wait.failed = stackWait.failed;
        wait.invalid = stackWait.invalid;
        ready += wait.readable || wait.writable || wait.failed || wait.invalid ? 1 : 0;
    }
    return ready;
}

}  // namespace xodk::network::socket_api

namespace socket_api = xodk::network::socket_api;

// --- poll

extern "C" int poll(struct pollfd *descriptors, nfds_t count, int timeout)
{
    socket_api::WaitBuffer<socket_api::DescriptorWait> waits(count);
    if (waits.Get() == nullptr) {
        errno = ENOMEM;
        return -1;
    }
    size_t waited = 0;
    for (nfds_t index = 0; index < count; index++) {
        descriptors[index].revents = 0;
        if (descriptors[index].fd < 0)
            continue;
        bool wantRead = (descriptors[index].events & (POLLIN | POLLRDNORM | POLLPRI | POLLRDBAND)) != 0;
        bool wantWrite = (descriptors[index].events & (POLLOUT | POLLWRNORM | POLLWRBAND)) != 0;
        waits.Get()[waited] = socket_api::DescriptorWait{descriptors[index].fd, wantRead, wantWrite, false, false, false, false};
        waited++;
    }
    if (socket_api::WaitOnDescriptors(waits.Get(), waited, timeout) < 0)
        return -1;
    int ready = 0;
    size_t entry = 0;
    for (nfds_t index = 0; index < count; index++) {
        if (descriptors[index].fd < 0)
            continue;
        const socket_api::DescriptorWait &wait = waits.Get()[entry];
        entry++;
        short events = descriptors[index].events;
        short revents = 0;
        if (wait.invalid)
            revents |= POLLNVAL;
        if (wait.readable)
            revents |= static_cast<short>(events & (POLLIN | POLLRDNORM));
        if (wait.writable)
            revents |= static_cast<short>(events & (POLLOUT | POLLWRNORM));
        if (wait.failed)
            revents |= POLLERR;
        descriptors[index].revents = revents;
        ready += revents != 0 ? 1 : 0;
    }
    return ready;
}

// --- select

namespace {

// Puts each descriptor of set (or null) in waits once, asking for reading or writing.
void AddToWaits(const fd_set *set, bool read, socket_api::DescriptorWait *waits, size_t *count)
{
    if (set == nullptr)
        return;
    for (unsigned int member = 0; member < set->fd_count; member++) {
        int descriptor = static_cast<int>(set->fd_array[member]);
        socket_api::DescriptorWait *wait = nullptr;
        for (size_t index = 0; index < *count && wait == nullptr; index++) {
            if (waits[index].descriptor == descriptor)
                wait = &waits[index];
        }
        if (wait == nullptr) {
            wait = &waits[*count];
            *wait = socket_api::DescriptorWait{descriptor, false, false, false, false, false, false};
            (*count)++;
        }
        if (read)
            wait->wantRead = true;
        else
            wait->wantWrite = true;
    }
}

const socket_api::DescriptorWait *WaitFor(const socket_api::DescriptorWait *waits, size_t count, int descriptor)
{
    for (size_t index = 0; index < count; index++) {
        if (waits[index].descriptor == descriptor)
            return &waits[index];
    }
    return nullptr;
}

// Leaves in set the descriptors that are ready for it; returns how many.
int KeepReady(fd_set *set, const socket_api::DescriptorWait *waits, size_t count, bool (*isReady)(const socket_api::DescriptorWait &))
{
    if (set == nullptr)
        return 0;
    unsigned int kept = 0;
    for (unsigned int member = 0; member < set->fd_count; member++) {
        const socket_api::DescriptorWait *wait = WaitFor(waits, count, static_cast<int>(set->fd_array[member]));
        if (wait != nullptr && isReady(*wait)) {
            set->fd_array[kept] = set->fd_array[member];
            kept++;
        }
    }
    set->fd_count = kept;
    return static_cast<int>(kept);
}

bool IsReadable(const socket_api::DescriptorWait &wait)
{
    return wait.readable;
}

bool IsWritable(const socket_api::DescriptorWait &wait)
{
    return wait.writable || wait.failed;
}

bool HasFailed(const socket_api::DescriptorWait &wait)
{
    return wait.failed;
}

}  // namespace

extern "C" int select(int, fd_set *readSet, fd_set *writeSet, fd_set *exceptSet, struct timeval *timeout)
{
    size_t capacity = (readSet != nullptr ? readSet->fd_count : 0) + (writeSet != nullptr ? writeSet->fd_count : 0) +
                      (exceptSet != nullptr ? exceptSet->fd_count : 0);
    socket_api::WaitBuffer<socket_api::DescriptorWait> waits(capacity);
    if (waits.Get() == nullptr) {
        errno = ENOMEM;
        return -1;
    }
    size_t count = 0;
    AddToWaits(readSet, true, waits.Get(), &count);
    AddToWaits(writeSet, false, waits.Get(), &count);
    // A descriptor only in exceptSet is waited on for a failed connect, which the stack reports with writing.
    AddToWaits(exceptSet, false, waits.Get(), &count);
    if (socket_api::WaitOnDescriptors(waits.Get(), count, socket_api::MillisecondsOf(timeout)) < 0)
        return -1;
    for (size_t index = 0; index < count; index++) {
        if (waits.Get()[index].invalid) {
            errno = EBADF;
            return -1;
        }
    }
    return KeepReady(readSet, waits.Get(), count, IsReadable) + KeepReady(writeSet, waits.Get(), count, IsWritable) +
           KeepReady(exceptSet, waits.Get(), count, HasFailed);
}

// The signal mask means nothing on the console, which has no signals.
extern "C" int pselect(int count, fd_set *readSet, fd_set *writeSet, fd_set *exceptSet, const struct timespec *timeout,
                       const sigset_t *)
{
    timeval converted{};
    if (timeout != nullptr) {
        converted.tv_sec = timeout->tv_sec;
        converted.tv_usec = static_cast<suseconds_t>((timeout->tv_nsec + 999) / 1000);
    }
    return select(count, readSet, writeSet, exceptSet, timeout != nullptr ? &converted : nullptr);
}
