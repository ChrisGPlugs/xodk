# Threads and waits

## What it tells you
What each thread does, how long it waits blocked, and how often it is preempted. It separates work that steals
the frame from work that waits for a lock or a sleep.

## When to reach for it
A worker thread is busy (`worker_thread_load`), threads wait on locks (`lock_contention`), a span loses time to
preemption (`preempted_span`), or the frame sleeps (`sleep_in_frame`).

## Capture
`bin/xodk profile capture HOST --for quick --out before.xprof` records blocking waits and the debugger's thread
table. In VS Code read the thread track, run lanes and waits table. The wait hook costs a stack copy per blocking
call; switch records add a small per-switch cost.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/audio_thread/profile_before.png)

- Healthy: the main thread fills the frame and other threads run when it waits, without long ready time.
- A problem: a worker holds 35% or more of samples, or locks block for 0.5 ms or more a frame.
- The thread table lists state, priority, switches and kernel milliseconds; `switches` gives CPU time by thread.
- Trap: a long swap wait with on-budget frames is headroom, not a blocked GPU.

## Try it
[audio_thread](../../../samples/perf_profiler/audio_thread/README.md): SDL's software mixer occupies a worker
thread until the title limits its mixing work.

## What to change
- Shrink critical sections or hand work to another thread through a queue.
- Move sleeping and blocking waits off the frame path; wait on the object that completes the work.
- Prioritise threads with `xodk::runtime::threads`; see [PERFORMANCE.md](../../../PERFORMANCE.md) section 7.

## Needs and limits
Thread tables need a current OXOS debugger; exact run lanes and switch records need kernel support for them.
`xodk doctor` shows what this console supports. Works in xemu for counts, not for timing.

## For scripts and agents
`blocks` has `count`, `milliseconds`, `longest`, `byKind`, `bySite`, `byObject`, `byThread`. `switches` has
`count`, `cpu`, `preemptions` and `ready`. `threadsTable` lists each thread's `name`, `state`, `priority`,
`switches`, `kernelMilliseconds`; `cpu.threads` maps thread labels to sample counts. Thresholds: worker share
0.35; lock contention 0.5 ms a frame; preemption 0.5 ms a frame; sleep 0.5 ms a frame. Units: milliseconds.
