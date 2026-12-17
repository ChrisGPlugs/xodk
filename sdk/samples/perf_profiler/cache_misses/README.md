# Cache misses

A plain loop with no slow call in it takes 30 ms. CPU sampling says where the time is. This sample shows how
**hardware counters** say why. [Profiler guide](../../../docs/profiler.md#hardware-counters)

## 1. See the problem

![Two data layouts side by side at 31 fps, meter reading OVER BUDGET](screenshot.png)

The meter reads OVER BUDGET at about 31 fps. The work is one pass over 8,192 items, 44 times a frame.

## 2. Capture it

```sh
make run
bin/xodk profile capture HOST --for counters --symbols build/bin/main.exe --out build/profiles/before.xprof
```

No console? Open the shipped `captures/before.xprof` in VS Code instead.

## 3. Read the verdict

```text
Verdict: OVER BUDGET, CPU-bound. 34.0 ms average against 16.7 ms, 178 of 178 frames over.
  1.        -  Cache line fills run at 22747.4 per ms         ComputeLayout (main.cpp:103)
  2. 29.99 ms  ComputeLayout is 88% of CPU samples (4410 samples)
```

The second finding is the usual hot function. The first is the reason: the function is filling cache lines at a
rate no working loop should.

## 4. Find the cause

![Timeline and flame graph before the fix](view_before.png)

1. Every frame is red, about 34.4 ms.
2. The `layout` span is 30.2 ms of it.
3. With `--for counters` the timeline gains a frame counters row, and the span and function tables gain a column
   for each counter.
4. `ComputeLayout` has nothing under it in the flame graph. There is no slow callee to blame. Its own loop is slow.

The counters for the `layout` span, from the report:

```text
layout L2_LINES_IN:   371005 a frame     (lines fetched from memory into the L2 cache)
layout DCU_LINES_IN:  366653 a frame     (lines fetched into the L1 data cache)
```

That is about one cache line for every item read. `main.cpp:103` reads 8 bytes out of a 64-byte record, so each
item is on a line of its own:

```cpp
const ScatteredRecord &record = layout.scattered[static_cast<size_t>(index)];
uint32_t tag = record.tag & 63u;
total += record.value * (1.0f + 0.001f * static_cast<float>(tag)) + time;
```

## 5. Fix it

Turn on **Packed layout** (press A, or `bin/xodk pad --console HOST play fix.pad`). The same values are read from
two tight arrays, 64 KB in place of 512 KB.

![The same scene at 60 fps, meter reading ON BUDGET](screenshot_fixed.png)

## 6. Prove the fix

![Timeline and flame graph after the fix](view_after.png)

1. Every frame is green at 16.7 ms.
2. `ComputeLayout` is still the widest bar, and it fits in the frame.

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:layout<15ms"
```

```text
spans  layout:        30.12 ms -> 9.34 ms   (-69%)  improved
layout L2_LINES_IN:   371005   -> 4211      (-99%)  improved
```

The same code runs three times faster because it touches 99% fewer lines. `make verify` runs the same compare on
the shipped captures.
