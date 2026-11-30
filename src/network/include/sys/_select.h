// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// fd_set and select(), for <sys/select.h>, <sys/time.h> and <winsock2.h> alike (it takes the place of picolibc's
// sys/_select.h). One fd_set serves POSIX and Winsock code: it is a list of descriptors, laid out as Winsock's (fd_count,
// fd_array), so Winsock code that walks fd_array works, and the FD_ macros work as POSIX says. FD_SETSIZE is how many
// descriptors one set holds (64 unless the title defines it larger before including any header); any descriptor
// number fits. select() waits on sockets; files and the console are always ready. Valid C17 and C++20.
#pragma once
#ifndef _SYS__SELECT_H
#define _SYS__SELECT_H

#include <sys/_types.h>
#include <sys/_timeval.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef FD_SETSIZE
#define FD_SETSIZE 64
#endif
#define _SYS_TYPES_FD_SET

typedef struct fd_set {
    unsigned int fd_count;
    unsigned int fd_array[FD_SETSIZE];
} fd_set;

static inline void __xodk_fd_clear(int descriptor, fd_set *set)
{
    for (unsigned int index = 0; index < set->fd_count; index++) {
        if (set->fd_array[index] == (unsigned int)descriptor) {
            set->fd_array[index] = set->fd_array[set->fd_count - 1];
            set->fd_count--;
            return;
        }
    }
}

static inline int __xodk_fd_is_set(int descriptor, const fd_set *set)
{
    for (unsigned int index = 0; index < set->fd_count; index++) {
        if (set->fd_array[index] == (unsigned int)descriptor)
            return 1;
    }
    return 0;
}

// Adds descriptor unless it is there or the set is full.
static inline void __xodk_fd_set(int descriptor, fd_set *set)
{
    if (__xodk_fd_is_set(descriptor, set) || set->fd_count >= FD_SETSIZE)
        return;
    set->fd_array[set->fd_count] = (unsigned int)descriptor;
    set->fd_count++;
}

#define FD_ZERO(set) ((void)((set)->fd_count = 0))
#define FD_SET(descriptor, set) __xodk_fd_set((int)(descriptor), (set))
#define FD_CLR(descriptor, set) __xodk_fd_clear((int)(descriptor), (set))
#define FD_ISSET(descriptor, set) __xodk_fd_is_set((int)(descriptor), (set))
#define FD_COPY(from, to) ((void)(*(to) = *(from)))

// Waits until a descriptor in readSet can be read (a listening socket can accept), one in writeSet can be written (a
// connecting socket has connected, or failed: SO_ERROR says which), or one in exceptSet has a failed connect (as
// Winsock reports it); each set is left holding the ready ones. timeout null waits as long as it takes, zero polls.
// count is ignored (Winsock's way), so it may be anything. Returns how many are ready, 0 on time-out, -1 with errno.
int select(int count, fd_set *readSet, fd_set *writeSet, fd_set *exceptSet, struct timeval *timeout);

#ifdef __cplusplus
}
#endif

#endif
