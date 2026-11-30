// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// C11 threads (<threads.h>), which picolibc leaves to the platform. XODK implements them on its Win32 subset
// (src/runtime/c/threads.cpp): mutexes are critical sections, condition variables are Win32 condition
// variables, call_once is InitOnceExecuteOnce and thread-specific storage uses TLS slots with destructors.
#pragma once

#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(__cplusplus) && __STDC_VERSION__ >= 201112L && __STDC_VERSION__ < 202311L
#define thread_local _Thread_local
#endif

#define ONCE_FLAG_INIT {0}
#define TSS_DTOR_ITERATIONS 4

// A thread: the control block the C runtime keeps for it (its handle, its result, whether it is detached).
typedef struct xodk_thread *thrd_t;

// The types hold XODK's Win32 objects without naming them, so this header needs no Win32 one: a mutex holds a critical
// section (28 bytes), a condition variable has a Win32 condition variable's layout, a once flag an INIT_ONCE's and a key is
// a TLS slot. src/runtime/c/threads.cpp checks each size and layout.
typedef struct {
    struct {
        void *words[7];
    } section;
    int type;
} mtx_t;

typedef struct {
    long lock;
    void *firstWaiter;
    void *lastWaiter;
} cnd_t;

typedef struct {
    void *pointer;
} once_flag;

typedef unsigned long tss_t;

typedef int (*thrd_start_t)(void *);
typedef void (*tss_dtor_t)(void *);

enum {
    mtx_plain = 0,
    mtx_recursive = 1,
    mtx_timed = 2,
};

enum {
    thrd_success = 0,
    thrd_nomem = 1,
    thrd_timedout = 2,
    thrd_busy = 3,
    thrd_error = 4,
};

// Once
void call_once(once_flag *flag, void (*function)(void));

// Condition variables
int cnd_broadcast(cnd_t *condition);
void cnd_destroy(cnd_t *condition);
int cnd_init(cnd_t *condition);
int cnd_signal(cnd_t *condition);
int cnd_timedwait(cnd_t *__restrict condition, mtx_t *__restrict mutex, const struct timespec *__restrict deadline);
int cnd_wait(cnd_t *condition, mtx_t *mutex);

// Mutexes
void mtx_destroy(mtx_t *mutex);
int mtx_init(mtx_t *mutex, int type);
int mtx_lock(mtx_t *mutex);
int mtx_timedlock(mtx_t *__restrict mutex, const struct timespec *__restrict deadline);
int mtx_trylock(mtx_t *mutex);
int mtx_unlock(mtx_t *mutex);

// Threads
int thrd_create(thrd_t *thread, thrd_start_t function, void *argument);
thrd_t thrd_current(void);
int thrd_detach(thrd_t thread);
int thrd_equal(thrd_t first, thrd_t second);
_Noreturn void thrd_exit(int result);
int thrd_join(thrd_t thread, int *result);
int thrd_sleep(const struct timespec *duration, struct timespec *remaining);
void thrd_yield(void);

// Thread-specific storage
int tss_create(tss_t *key, tss_dtor_t destructor);
void tss_delete(tss_t key);
void *tss_get(tss_t key);
int tss_set(tss_t key, void *value);

#ifdef __cplusplus
}
#endif
