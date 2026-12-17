# Spans

## What it tells you
Where the CPU time goes by named piece of the title: simulation, each render pass, audio, loading. A span costs
about 0.7 µs while recording and can carry a value such as bytes loaded or items handled.

## When to reach for it
You know the frame is CPU-bound, or the finding `span_dominates` names a span. Spans show which subsystem to open
with sampling or draw records.

## Capture
`bin/xodk profile capture HOST --for quick --out before.xprof`, then open it in VS Code. Add
`XODK_PROFILE_SCOPE("name")` around each subsystem; spans are always recorded.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/cpu_hot_function/profile_before.png)

- Healthy: no span's self time takes most of the frame; the largest matches work the title expects.
- A problem: one span's self time is 30% or more of the frame, or the finding `span_dominates` names it.
- Inclusive time includes nested spans; self time is the span's own work. Read self time first.
- Trap: a span's inclusive time above a truncated stack is undercounted; check the capture's trust line.

## Try it
[cpu_hot_function](../../../samples/perf_profiler/cpu_hot_function/README.md): one span owns the frame cost until
the title changes the work inside it.

## What to change
- Split large spans with nested scopes so the cost falls into a smaller name.
- Move loading spans out of the frame; reuse buffers between frames.
- For CPU recipes see [PERFORMANCE.md](../../../PERFORMANCE.md) sections 5 to 7.

## Needs and limits
Spans work on a console and in xemu, where their times are the host PC's. No sampler is needed for spans.

## For scripts and agents
`spans` maps a span name to `calls`, `milliseconds`, `selfMilliseconds`, `longest` and `value` (sum of attached
values). Divide by `frames.count` for milliseconds a frame. `waits` has the same fields for GPU waits.
`span_dominates` needs a self time of at least 1.0 ms a frame and at least 30% of the frame. Units: ms or the
title's value.
