# CPU hot function

One function eats the frame. This sample shows how **CPU sampling** and the **flame graph** take you from "the game
is slow" to the line of code. [Profiler guide](../../../docs/profiler.md#cpu-sampling)

## 1. See the problem

![The water grid at 30 fps, meter reading OVER BUDGET](screenshot.png)

The meter at the top left reads OVER BUDGET: the title runs at about 30 fps and the water crawls.

## 2. Capture it

```sh
make run
bin/xodk profile capture HOST --for cpu --symbols build/bin/main.exe --out build/profiles/before.xprof
```

No console? Open the shipped `captures/before.xprof` in VS Code instead.

## 3. Read the verdict

The first lines of the view, and of `bin/xodk profile report`, answer "is it slow, and where do I look" (call sites
shortened here):

```text
Verdict: OVER BUDGET, CPU-bound. 34.4 ms average against 16.7 ms, 175 of 175 frames over.
  1. 23.23 ms  UpdateWaves (main.cpp:99) carries 67% of the thread's samples
```

The CPU is the limit, and one line has two thirds of the samples.

## 4. Find the cause

![Timeline and flame graph before the fix](view_before.png)

1. Every frame is red and takes 34.7 ms, two frame budgets.
2. The `waves` span is 27.4 ms of each frame, so the cost is in the wave update, not in drawing.
3. In the flame graph, width is time. `UpdateWaves` is the widest bar under `main`.
4. Under it, nearly all the time is `sinf` and `cosf` from the C library.

Clicking the bar opens `main.cpp:99`:

```cpp
height = 0.45f * std::sin(0.45f * x + 1.7f * time) * std::cos(0.38f * z + 1.1f * time)
         + 0.12f * std::sin(0.9f * (x + z) + 2.3f * time);
```

Three library calls for each of 40,000 vertices is 120,000 calls a frame.

## 5. Fix it

Turn on **Sine table** (press A, or `bin/xodk pad --console HOST play fix.pad`). The same line then reads a
1,024-entry table built at start-up.

![The same scene at 60 fps, meter reading ON BUDGET](screenshot_fixed.png)

## 6. Prove the fix

Capture again as `after.xprof`, or open `captures/after.xprof`.

![Timeline and flame graph after the fix](view_after.png)

1. Every frame is green at 16.7 ms.
2. `UpdateWaves` is narrower than `DrawWaves`: the hot spot is gone, and what is left is drawing.

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:waves<15ms"
```

```text
frames average: 34.41 ms -> 16.67 ms  (-52%)  improved
spans  waves:   27.45 ms ->  5.22 ms  (-81%)  improved
```

`make verify` runs the same compare on the shipped captures and fails if the `waves` span is not under 15 ms.
