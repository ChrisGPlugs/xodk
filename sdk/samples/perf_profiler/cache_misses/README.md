cache_misses
============

![screenshot](screenshot.png)

**Problem:** the same work over two data layouts, 8 192 values and their tags read four times a frame. Each record of
the scattered layout sits in a 64-byte slot (512 KB for 64 KB of useful data), so every value comes from a cache line
of its own; the packed layout keeps values and tags in two contiguous arrays (64 KB) that stay in the L2. The frame
holds 60 fps either way, so frame time alone does not show the cost; the hardware counters do.

**Covers:** Pentium III hardware counters (`--counters cache`), per-span counter deltas (`XODK_PROFILE_COUNTER_SCOPE`),
per-function counter attribution from CPU samples, the counters' frame row and table columns, counter comparisons in
**Compare with…**, the **Disassemble a function** panel with counter deltas, and the limits of statistical counter
attribution. The updated VS Code view is shown throughout: run lanes, the frame counters row, counter columns, the
memory map legend and pie chart, the span-duration histogram, the log row, differential flame colouring and the disassembly panel.

## 1. Run

`make run` in this folder. Frame statistics are at the top left; the fix (**Packed layout**) is in the panel at the
bottom right. The left panel draws each scattered record as one dot in its 64-byte slot; the right draws the packed
arrays as a 128 x 64 grid of cells.

## 2. Capture

Counters need a console with working performance counters and `oxos_gdb` 1.2.3 or later (in xemu `OXOS-FEATURES?`
reports `pmc=0` and `--counters` refuses). VS Code: right-click the console in the XODK Consoles view, **Profile**,
5 seconds, select **CPU samples**; the command line adds the counter pair:

```sh
bin/xodk profile capture HOST --seconds 5 --symbols build/bin/main.exe --counters cache --samples --out before.xprof
```

`--counters cache` counts `DCU_LINES_IN` (lines brought into the L1 data cache) and `L2_LINES_IN` (lines brought into
the L2). `bin/xodk profile counters` lists every event and preset. With `oxos_gdb` 1.2.3 and the kernel's switch hook,
the same capture also records thread switches: the view's exact run lanes and per-span running/not running split.

## 3. Diagnose

![Timeline with run lanes, frame counters, memory map, frame-time histogram and span durations](profile.png)

*1.4 console: 5.0 s capture (302 frames) of the scattered layout. The timeline shows the main thread's `layout`, `draw
grids` and `ui` spans; the run lanes below it show the exact intervals each thread ran (main, the idle thread and the
other title thread from the switch records); the `frame counters` row draws `DCU_LINES_IN` and `L2_LINES_IN` for every
frame; and the span-duration histogram for `layout` gives p50 2.76 ms, p99 2.85 ms and max 2.86 ms. The memory map
under the timeline shows the legend and pie chart with the title, heap, profiler, GPU and kernel/extension blocks at
the snapshot.*

- **JSON report `cpu.counters`:** `spans.layout.average` is `[33255, 33849]` a call, 33 365 and 33 961 per frame:
  33 365 L1 data line fills and 33 961 L2 line fills inside the `layout` span, almost all of the frame's `DCU_LINES_IN`
  average of 61 365 and `L2_LINES_IN` average of 54 630. `functions` puts 41% of self samples on `ComputeLayout`.
- **Spans table:** the `DCU_LINES_IN` and `L2_LINES_IN` columns put both counts on `layout` (2.76 ms/frame self,
  10.1M and 10.3M over the capture); `draw grids` and `ui` show 0.
- **Timeline:** the `frame counters` row draws both counts per frame; the spikes are frames where the colour update
  evicted more lines. The counters below it track free memory, heap and the GPU heap.
- **CPU: functions by `DCU_LINES_IN` (self):** `ComputeLayout` first, at `main.cpp:103`, the scattered read.
- **Counters are global and statistical:** a sample's delta is what the whole processor counted between the two 1 ms
  ticks around it, attributed to the sampled function; a span's `SCOPE_COUNTERS` delta includes any other thread that
  ran during the span (interval timing preemptions are exact only with thread switch records).

![Counter tables: spans, source lines, functions by counter and CPU by span](profile_where.png)

*1.4 console: the spans table's `DCU_LINES_IN` and `L2_LINES_IN` columns, the title source lines ranked by self time
(`ComputeLayout` at `main.cpp:102` and `main.cpp:103` are the first two), `CPU: functions by DCU_LINES_IN (self)`
(`ComputeLayout` 6.6M L1 / 6.9M L2, about eight times the next function), and `CPU by span`.*

![Disassembly of ComputeLayout with per-instruction samples and counter deltas](profile_disassembly.png)

*1.4 console: **Disassemble a function** on `(anonymous namespace)::ComputeLayout` (inlined into `_main`). The source
line summary and the instruction table show samples and `DCU_LINES_IN` / `L2_LINES_IN` deltas beside each line and
instruction; **only instructions with samples** filters the table to the hot loop over the scattered records. At 1 ms
sampling the per-instruction and per-line figures are statistical; the hot loop at `main.cpp:102` starts with
`andl $0x3f, %ecx` (108 samples, 1 199 859 / 1 254 149 counts).*

## 4. Root cause

`ScatteredRecord` (`main.cpp:48`) is 8 bytes of data padded to 64 bytes so each record starts on a line of its own.
The loop at `main.cpp:101-103` reads one record per iteration: four passes over 8 192 records touch 32 768 lines a
frame, and the 512 KB working set does not fit in the L2, so nearly every line is also an L2 miss.

The disassembly panel's line summary agrees: `main.cpp:102` carries 396 of the function's 658 samples (60%) and
3 981 584 / 4 163 769 counter counts, `main.cpp:103` 197 samples (30%) and 1 943 158 / 2 037 406, and `main.cpp:100`
65 samples (10%); the other lines have 0 samples.

## 5. Fix

**Packed layout** stores the same values and tags in two flat arrays (`main.cpp:92-94`): four passes touch 2 048 lines
for the data (eight records a line), and the 64 KB working set stays in the L2.

## 6. Verify

Capture again with the same options as `after.xprof`, then **Compare with…** in the view (or
`bin/xodk profile compare before.xprof after.xprof`). 1.4 console:

| Metric | Before | After |
|---|---|---|
| `layout` span, self (ms/frame) | 2.76 | 1.11 |
| `layout` span, `DCU_LINES_IN` per frame | 33 365 | 8 477 |
| `layout` span, `L2_LINES_IN` per frame | 33 961 | 2 637 |
| all frames, average `DCU_LINES_IN` | 61 365 | 36 736 |
| all frames, average `L2_LINES_IN` | 54 630 | 22 964 |
| frame time, average (ms) | 16.64 | 16.66 |

The frame time does not change (both layouts hold 60 fps); the fix cuts the cache misses and the span's self time,
leaving CPU headroom for other work.

![Compare with the packed layout: differential flame graph and comparison table](profile_compare.png)

*1.4 console: **Compare with…** `after.xprof` with **Flame diff** on. The comparison table labels the open capture
`before` and the compared one `after`. The flame graph colours each function by the change in self samples a frame
from before to after (red more, blue fewer). The comparison table adds
`hardware counters (per frame)` and `hardware counters by span (per frame)` rows from the report's
`cpu.counters.frames` and `cpu.counters.spans`: `layout DCU_LINES_IN` falls from 33 365 to 8 477 and `L2_LINES_IN` from
33 961 to 2 637; frame averages fall from 61 365 / 54 630 to 36 736 / 22 964. `CPU self samples (per frame)` and the
resource/outstanding-allocation rows are from the same comparison.*

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
