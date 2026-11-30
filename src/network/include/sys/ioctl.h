// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <sys/ioctl.h>: picolibc's ioctl(), with the socket requests FIONBIO (an int: non-zero sets the socket non-blocking)
// and FIONREAD (an int: gets how many bytes can be read at once), with the values sys/_socket_definitions.h gives them.
// Files and the console have no requests (ENOTTY).
#pragma once

#include_next <sys/ioctl.h>

#ifndef FIONBIO
#define FIONREAD 0x4004667F
#define FIONBIO 0x8004667E
#endif
