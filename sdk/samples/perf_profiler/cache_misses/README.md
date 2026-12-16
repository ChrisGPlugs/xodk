cache_misses
============

![screenshot](screenshot.png)

**Problem:** the same work over two data layouts, 8 192 values and their tags read four times a frame. Each record of
the scattered layout sits in a 64-byte slot (512 KB for 64 KB of useful data), so every value comes from a cache line
of its own; the packed layout keeps values and tags in two contiguous arrays (64 KB) that stay in the L2. The frame
holds 60 fps either way, so frame time alone does not show the cost; the hardware counters do.

**Covers:** Pentium III hardware counters (`--counters cache`), per-span counter deltas (`XODK_PROFILE_COUNTER_SCOPE`),
per-function counter attribution from CPU samples, the counters' frame row and table columns, and the limits of
statistical counter attribution.

## 1. Run

`make run` in this folder. Frame statistics are at the top left; the fix (**Packed layout**) is in the panel at the
bottom right. The left panel draws each scattered record as one dot in its 64-byte slot; the right draws the packed
arrays as a 128 x 64 grid of cells.

## 2. Capture

Counters need a console with working performance counters and `oxos_gdb` 1.3.2 or later (in xemu `OXOS-FEATURES?`
reports `pmc=0` and `--counters` refuses). VS Code: right-click the console in the XODK Consoles view, **Profile**,
5 seconds, select **CPU samples**; the command line adds the counter pair:

```sh
bin/xodk profile capture HOST --seconds 5 --symbols build/bin/main.exe --counters cache --samples --out before.xprof
```

`--counters cache` counts `DCU_LINES_IN` (lines brought into the L1 data cache) and `L2_LINES_IN` (lines brought into
the L2). `bin/xodk profile counters` lists every event and preset.

## 3. Diagnose

1.4 console, before the fix:

- **JSON report `cpu.counters`:** `spans.layout.total` is `[33335, 33865]` a frame: 33 335 L1 data line fills and
  33 865 L2 line fills inside the `layout` span, almost all of the frame's `DCU_LINES_IN` average of 61 200 and
  `L2_LINES_IN` average of 54 424. `functions` puts 30% of self samples on `ComputeLayout`; the rest is the draw and
  colour update.
- **Spans table:** the `DCU_LINES_IN` and `L2_LINES_IN` columns put both counts on `layout` (2.73 ms/frame self).
- **Timeline:** the `frame counters` row draws both counts per frame; the spikes are frames where the colour update
  evicted more lines.
- **CPU: functions by `DCU_LINES_IN` (self):** `ComputeLayout` first, at `main.cpp:103`, the scattered read.
- **Counters are global and statistical:** a sample's delta is what the whole processor counted between the two 1 ms
  ticks around it, attributed to the sampled function; a span's `SCOPE_COUNTERS` delta includes any other thread that
  ran during the span (interval timing preemptions are exact only with thread switch records).

## 4. Root cause

`ScatteredRecord` (`main.cpp:48`) is 8 bytes of data padded to 64 bytes so each record starts on a line of its own.
The loop at `main.cpp:101-103` reads one record per iteration: four passes over 8 192 records touch 32 768 lines a
frame, and the 512 KB working set does not fit in the L2, so nearly every line is also an L2 miss.

## 5. Fix

**Packed layout** stores the same values and tags in two flat arrays (`main.cpp:92-94`): four passes touch 2 048 lines
for the data (eight records a line), and the 64 KB working set stays in the L2.

## 6. Verify

Capture again with the same options as `after.xprof`, then **Compare with…** in the view (or
`bin/xodk profile compare before.xprof after.xprof`). 1.4 console:

| Metric | Before | After |
|---|---|---|
| `layout` span, self (ms/frame) | 2.73 | 1.10 |
| `layout` span, `DCU_LINES_IN` per frame | 33 335 | 8 462 |
| `layout` span, `L2_LINES_IN` per frame | 33 865 | 2 602 |
| all frames, average `DCU_LINES_IN` | 61 200 | 36 600 |
| all frames, average `L2_LINES_IN` | 54 424 | 22 848 |
| frame time, average (ms) | 16.63 | 16.66 |

The frame time does not change (both layouts hold 60 fps); the fix cuts the cache misses and the span's self time,
leaving CPU headroom for other work.

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
