// picolibc's configuration for XODK: the header picolibc's own build generates (from meson.build's conf_data and
// picolibc.h.in), written by hand for picolibc 1.8.12 because XODK builds picolibc with plain make
// (make/picolibc/picolibc.mk). Check it against third_party/picolibc/meson.build when the pin moves.
#pragma once

// Versions (picolibc 1.8.12, newlib 4.3.0).
#define __PICOLIBC__ 1
#define __PICOLIBC_MINOR__ 8
#define __PICOLIBC_PATCHLEVEL__ 12
#define __PICOLIBC_VERSION__ "1.8.12"
#define _PICOLIBC__ 1
#define _PICOLIBC_MINOR__ 8
#define _PICOLIBC_VERSION "1.8.12"
#define __NEWLIB__ 4
#define __NEWLIB_MINOR__ 3
#define __NEWLIB_PATCHLEVEL__ 0
#define __NEWLIB_VERSION__ "4.3.0"
#define _NEWLIB_VERSION "4.3.0"

// Compiler: clang 21 has __has_builtin; only this one is probed for by the build.
#define __HAVE_BUILTIN_COMPLEX 1
#define __HAVE_BITFIELDS_IN_PACKED_STRUCTS 1
#define __HAVE_COMPLEX 1

// Threads: titles are multithreaded. errno and the other per-thread state live in native TLS (the XBE's TLS
// directory), and picolibc takes its locks through the __retarget_lock_* functions in src/runtime/c.
#define __THREAD_LOCAL_STORAGE 1
#define __STDIO_LOCKING 1

// Standard I/O: picolibc's tiny stdio, with every format ported code expects.
#define __TINY_STDIO 1
#define __IO_DEFAULT 'd'
#define __IO_FLOAT_EXACT 1
#define __IO_C99_FORMATS 1
#define __IO_LONG_LONG 1
#define __IO_LONG_DOUBLE 1
#define __IO_POS_ARGS 1
#define __IO_WCHAR 1
#define __IO_PERCENT_B 1
#define __IO_PERCENT_N 1
#define __ATOMIC_UNGETC 1
#define __STDIO_EXIT_FLUSH 1
#define __HAVE_FCNTL 1
#define __FSTAT_BUFSIZ 1
// fread and fwrite copy whole runs through the buffer, and a request larger than the buffer goes straight to read()
// or write(); without it each byte is a getc or putc call through the buffered file (video playback's demultiplexer,
// which reads the file with fread, spent about 4 ms a 1280 x 720 picture on the 1.6 reading 26 KB, 2026-11-27).
#define __FAST_BUFIO 1

// Multibyte and wide characters: UTF-8 plus the ISO 8859 and Windows code pages (Win32's converters use them too).
#define __MB_CAPABLE 1
#define __MB_EXTENDED_CHARSETS_UCS 1
#define __MB_EXTENDED_CHARSETS_ISO 1
#define __MB_EXTENDED_CHARSETS_WINDOWS 1

// Math: the x87 FPU is there, so the current (not the obsolete soft-float tuned) code; math functions set errno, as
// ports from MSVC's runtime expect.
#define __OBSOLETE_MATH_FLOAT 0
#define __OBSOLETE_MATH_DOUBLE 0
#define __MATH_ERRNO 1
#define __IEEEFP_FUNCS 1

// Strings and the rest.
#define __FAST_STRCMP 1
#define __ASSERT_VERBOSE 1
#define __WIDE_ORIENT 1
#define _ATEXIT_DYNAMIC_ALLOC 1
#define __ELIX_LEVEL 4

// What XODK's C runtime adds to picolibc (src/runtime/c), so that picolibc's headers declare it.
#define _POSIX_TIMERS 200809L
#define _POSIX_MONOTONIC_CLOCK 200809L
