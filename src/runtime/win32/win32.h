// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the Win32 subset's files share: setting the last error from a kernel status, kernel handles closed by scope,
// opening a path, resolving a path to a full one, and the thread start and end hooks of fiber-local storage.

#pragma once

#include "runtime/kernel/kernel.h"
#include <windows.h>

namespace xodk::runtime::win32 {

// Records status as the thread's last error, as the Win32 error code it maps to.
inline void SetLastErrorFromStatus(NTSTATUS status)
{
    SetLastError(RtlNtStatusToDosError(status));
}

// A kernel handle, closed when it goes out of scope unless Close or Release took it.
class ScopedHandle {
public:
    ScopedHandle() = default;
    ScopedHandle(const ScopedHandle &) = delete;
    ScopedHandle &operator=(const ScopedHandle &) = delete;

    ~ScopedHandle()
    {
        if (handle != nullptr)
            NtClose(handle);
    }

    // Where a kernel call that opens something stores the handle.
    [[nodiscard]] HANDLE *Receive()
    {
        return &handle;
    }

    [[nodiscard]] HANDLE Get() const
    {
        return handle;
    }

    // Closes the handle now, for its status: closing a written file flushes it, which can fail.
    [[nodiscard]] NTSTATUS Close()
    {
        HANDLE closing = handle;
        handle = nullptr;
        return NtClose(closing);
    }

    // Hands the handle to the caller, who closes it.
    [[nodiscard]] HANDLE Release()
    {
        HANDLE released = handle;
        handle = nullptr;
        return released;
    }

private:
    HANDLE handle = nullptr;
};

// Opens path (a drive path, looked up in \??, or a kernel path), names not case-sensitive, with NtOpenFile's access,
// sharing and options.
[[nodiscard]] inline NTSTATUS OpenPath(const char *path, ACCESS_MASK access, ULONG sharing, ULONG options, ScopedHandle &handle)
{
    ANSI_STRING name;
    RtlInitAnsiString(&name, path);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, ObDosDevicesDirectory(), nullptr);
    IO_STATUS_BLOCK ioStatus;
    return NtOpenFile(handle.Receive(), access, &attributes, &ioStatus, sharing, options);
}

// Makes path a full path into result (MAX_PATH bytes) as Win32 resolves one (src/runtime/win32/paths.cpp): on the
// current directory, '\' separators, without "." and "..". False with the last error set: ERROR_PATH_NOT_FOUND for an
// empty path, ERROR_FILENAME_EXCED_RANGE when the result does not fit.
[[nodiscard]] bool ResolvePath(const char *path, char *result);

// The same for a wide path, which is converted to UTF-8 first: ERROR_INVALID_NAME when it is not UTF-16 (an unpaired
// surrogate).
[[nodiscard]] bool ConvertWidePath(LPCWSTR path, char *fullPath);

// Adds the calling thread to the threads whose fiber-local values FlsFree destroys. Called when a thread starts.
void RegisterFiberStorageThread();

// Destroys the calling thread's fiber-local values and forgets the thread. Called when a thread ends.
void UnregisterFiberStorageThread();

}  // namespace xodk::runtime::win32
