// SPDX-License-Identifier: BSD-3-Clause
// SPDX-FileCopyrightText: 2001-2004 Swedish Institute of Computer Science
// SPDX-FileCopyrightText: 2015 Matt Borgerson
// SPDX-FileCopyrightText: 2026 XODK contributors

// lwIP's compiler and platform definitions for the console. Valid C: lwIP includes it.
#ifndef LWIP_ARCH_CC_H
#define LWIP_ARCH_CC_H

/* Include some files for defining library routines */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <xodk/debug/screen.h>
#include <windows.h>

//#define MEM_ALIGNMENT 4

/* Define platform endianness */
#define BYTE_ORDER LITTLE_ENDIAN

/* lwIP's generic types (u8_t ... mem_ptr_t) come from <stdint.h> through lwip/arch.h. */

/* Define (sn)printf formatters for these lwIP types */
#define X8_F  "02x"
#define U16_F "hu"
#define S16_F "hd"
#define X16_F "hx"
#define U32_F "u"
#define S32_F "d"
#define X32_F "x"

/* If only we could use C99 and get %zu */
#define SZT_F "u"

/* Compiler hints for packing structures */
#define PACK_STRUCT_FIELD(x) x
#define PACK_STRUCT_STRUCT __attribute__((packed))
#define PACK_STRUCT_BEGIN
#define PACK_STRUCT_END

/* Plaform specific diagnostic output */
#define LWIP_PLATFORM_DIAG(x)	do {xodk_debug_screen_print x;} while(0)

#define LWIP_PLATFORM_ASSERT(x) do {assert(x);} while(0)

#define LWIP_RAND() ((u32_t)GetTickCount()) /* Not really random... */

struct sio_status_s;
typedef struct sio_status_s sio_status_t;
#define sio_fd_t sio_status_t*
#define __sio_fd_t_defined

#endif /* LWIP_ARCH_CC_H */
