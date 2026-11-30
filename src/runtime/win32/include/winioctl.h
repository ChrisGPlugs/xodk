// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Control code numbers for DeviceIoControl (ioapiset.h), which supports none of them on the console. CTL_CODE and the
// device types are the kernel's.

#ifndef __WINIOCTL_H__
#define __WINIOCTL_H__

#include "runtime/kernel/kernel.h"

#define FSCTL_GET_REPARSE_POINT CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 42, METHOD_BUFFERED, FILE_ANY_ACCESS)

#endif
