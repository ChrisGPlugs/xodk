cpu_hot_function
================

![screenshot](screenshot.png)

**Problem:** a 96 x 96 water grid is displaced on the CPU every frame. Each of its 9 216 vertices calls `sinf` and
`cosf` three times, about 27 600 libm calls per frame. The title holds 60 fps, but the displacement takes most of the
CPU budget.

**Covers:** spans, CPU sampling, the call tree, source-line attribution of inlined code, the span-duration
histogram, disassembly with per-instruction samples, sampled run lanes, and zoom-following tables.

## 1. Run

`make run` in this folder. Frame statistics are at the top left; the fix (**Sine table**) is in the panel at the bottom
right.

## 2. Capture

VS Code: right-click the console in the XODK Consoles view, **Profile**, 5 seconds, select **CPU samples**. Command
line:

```sh
bin/xodk profile capture HOST --seconds 5 --symbols build/bin/main.exe --samples --out before.xprof
```

## 3. Diagnose

![Flame graph and call tree of the main thread](profile.png)

*1.4 console: `UpdateWaves` costs 5.4 ms/frame inclusive, 2.9 ms in `sinf` and 1.4 ms in `cosf`.*

- **Spans (per frame):** `waves` has the highest self time, 6.3 ms/frame. That identifies the subsystem, not the code.
- **Flame graph:** below `main` and `UpdateWaves`, most of the width is `sinf` and `cosf`, which bottom out in libm's
  `reduce_fast` and `sinf_poly`.
- **Call tree:** `UpdateWaves` 5.36 ms inclusive; `sinf` 2.93 ms, `cosf` 1.35 ms, with self time close to inclusive time.
  The cost is in the trigonometric functions themselves, not in anything they call.

## 4. Root cause

- **Call tree, top line:** 86% of `UpdateWaves`'s samples are at `main.cpp:98`.
- **CPU: title source lines (inclusive):** `UpdateWaves (main.cpp:98)`, 4.6 ms/frame, 58% of the main thread. Line 98
  computes the vertex height as the sum of three `std::sin`/`std::cos` terms.
- **CPU: hottest source lines (self):** `reduce_fast (sincosf.h:135)`, 18%: libm's argument reduction, called from
  line 98.

`UpdateWaves` is inlined into `main`; the profiler resolves inlined frames and line numbers from the DWARF data in
`main.exe`. Clicking a line in any table opens it in the editor.

## 5. Fix

**Sine table** replaces the libm calls with lookups into a 1 024-entry table built at start-up (`TableSine`,
`TableCosine`). In a real title the options are a lookup table, a polynomial approximation, or moving the displacement
into a vertex program.

## 6. Verify

Capture again with the same options as `after.xprof`, then **Compare with…** in the view (or
`bin/xodk profile compare before.xprof after.xprof`). 1.4 console:

| Metric | Before | After |
|---|---|---|
| `waves` span, self (ms/frame) | 6.40 | 1.19 |
| `sinf` / `cosf` self time (% of samples) | 37 / 18 | 0 / 0 |
| swap wait, i.e. frame headroom (ms/frame) | 7.4 | 12.6 |

## 7. New in the updated view

- **Span durations:** select `waves` to see the distribution of its durations with p50, p99 and max; clicking a bucket
  zooms the timeline to that span. A wide cluster near the average points at a steady cost rather than a few outliers.
- **Disassembly:** in the tables, click `UpdateWaves` or `sinf` under **Disassemble a function**. It disassembles the
  function from `main.exe` with `llvm-objdump`, with CPU samples per instruction and per source line beside it (and
  counter deltas with `--counters`). **only instructions with samples** filters the table; at 1 ms sampling the figures
  are statistical.
- **Tables follow zoom:** tick the box in the header after zooming to a frame (N) to summarize the visible range in the
  tables instead of the whole capture.
- **Run lanes:** with the kernel's switch hook and `oxos_gdb` 1.2.3, the exact per-thread run lanes and each span's
  running / not running split appear in the view. On an older kernel, capture with `--sample-idle` (sampler mode `all`)
  for 1 ms sampled run lanes as the fallback.
- **Live view:** **Profile Live** follows the running title without stopping it and can pause into a capture.

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
