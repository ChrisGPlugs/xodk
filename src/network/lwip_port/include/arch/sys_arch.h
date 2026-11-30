// SPDX-License-Identifier: BSD-3-Clause
// SPDX-FileCopyrightText: 2001-2004 Swedish Institute of Computer Science
// SPDX-FileCopyrightText: 2015 Matt Borgerson
// SPDX-FileCopyrightText: 2026 XODK contributors

// lwIP's operating system types on the console (implemented in src/network/lwip_port/sys_arch.cpp). Valid C: lwIP includes it.
#ifndef LWIP_ARCH_SYS_ARCH_H
#define LWIP_ARCH_SYS_ARCH_H

void *xodk_lwip_malloc(size_t size);
void *xodk_lwip_calloc(size_t nmemb, size_t size);
void xodk_lwip_free(void *ptr);

#define SYS_MBOX_NULL NULL
#define SYS_SEM_NULL  NULL

#if LWIP_DEBUG
extern unsigned char debug_flags;
#endif

typedef unsigned char sys_prot_t;

/**
 * The provided semaphores are KSEMAPHORE, but we don't want to pollute the
 * namespace by including the kernel header, so we define an equivalent and
 * check the size for correctness with a static_assert in sys_arch.c
 */
typedef struct {
    struct {
        struct {
            unsigned char Type;
            unsigned char Absolute;
            unsigned char Size;
            unsigned char Inserted;
            long SignalState;
            struct {
                void *Flink;
                void *Blink;
            } WaitListHead;
        } Header;
        long LIMIT;
    } sem;
    int valid;
} sys_sem_t;

/* let sys.h use binary semaphores for mutexes */
#define LWIP_COMPAT_MUTEX 1

#define SYS_MBOX_SIZE 128

typedef struct {
    volatile int first, last;
    void * volatile msgs[SYS_MBOX_SIZE];
    sys_sem_t read_sem;
    sys_sem_t write_sem;
    int valid;
} sys_mbox_t;

typedef void * sys_thread_t;

#endif /* LWIP_ARCH_SYS_ARCH_H */

