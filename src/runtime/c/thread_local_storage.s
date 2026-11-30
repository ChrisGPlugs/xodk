// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The image's thread-local storage: the TLS directory, and the one native thread-local word XODK uses, which holds each
// thread's table of emulated thread-local variables (emulated_tls.cpp). And the zero word that ends the image's
// unwind tables (start_up.cpp registers them).
//
// The template of every thread's block lies between the start and end markers here (".tls" < ".tls$" < ".tls$ZZZ");
// the linker points the PE TLS directory at __tls_used, which the XBE builder carries over. CreateThread allocates each
// thread's block below its stack and fills it from the template; KTHREAD's TlsData points at it, and the block's
// first word refers to itself, so the template starts 4 bytes in.

// The image may use SafeSEH (a symbol with bit 0 set tells the linker so).
        .def    @feat.00
        .scl    3
        .type   0
        .endef
        .globl  @feat.00
        .set    @feat.00, 1

// The TLS slot index (start_up.cpp sets it, as the Xbox's TLS layout wants).
        .data
        .globl  __tls_index
        .p2align 2
__tls_index:
        .long   0

// The template: its start, the word for the thread's emulated-TLS table (null in a new thread), its end.
        .section .tls,"dw"
        .p2align 2
        .globl  __tls_start
__tls_start:
        .globl  _xodk_emulated_tls_table
_xodk_emulated_tls_table:
        .long   0

        .section .tls$ZZZ,"dw"
        .globl  __tls_end
__tls_end:
        .byte   0

// The TLS directory: the template's start and end, the index's address, no callbacks, no zero fill, no flags.
        .section .rdata$T,"dr"
        .globl  __tls_used
        .p2align 2
__tls_used:
        .long   __tls_start
        .long   __tls_end
        .long   __tls_index
        .long   0
        .long   0
        .long   0

// The end of the unwind tables: the linker puts .eh_frame$zzz after every object's .eh_frame, and libunwind stops at a
// zero length.
        .section .eh_frame$zzz,"dr"
        .globl  __xodk_eh_frame_end
__xodk_eh_frame_end:
        .long   0
