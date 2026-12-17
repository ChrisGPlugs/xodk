# GPU overdraw

The CPU is idle and the frame is still late: the GPU is filling the same pixels again and again. This sample shows
how the **GPU frame capture** measures overdraw. [Profiler guide](../../../docs/profiler.md#gpu-frame)

## 1. See the problem

![Towers behind thick haze at 30 fps, meter reading OVER BUDGET](screenshot.png)

The meter reads OVER BUDGET. The scene is a few boxes behind haze.

## 2. Capture it

```sh
make run
bin/xodk profile capture HOST --for gpu --symbols build/bin/main.exe --out build/profiles/before.xprof
```

No console? Open the shipped `captures/before.xprof` in VS Code instead.

## 3. Read the verdict

```text
Verdict: OVER BUDGET, GPU-bound. 35.6 ms average against 16.7 ms, 102 of 102 frames over.
         Not counted: 1 frame the profiler measured draw by draw.
  1. 35.32 ms  Overdraw 38.2x: 62 draws write 11742323 pixels for a 307200-pixel target   DrawHazeLayer (main.cpp:134)
```

GPU-bound: more CPU work would not make this frame slower, and less would not make it faster.

## 4. Find the cause

![Timeline and NV2A panel before the fix](view_before.png)

1. Frames take 33.4 or 50.1 ms: two or three screen refreshes each.
2. The GPU row is busy for the whole frame.
3. On the CPU side the frame is one long `swap` span. The CPU has finished and is waiting for the GPU. That is what
   GPU-bound looks like.
4. The NV2A pipeline panel shows where the GPU time goes: `DrawHazeLayer` writes 11,673,600 pixels a frame, 38 times
   the 640x480 target, in 35.1 ms.
5. Blending is on and depth write is off, so every layer is drawn in full over the one before. Nothing is culled.

`main.cpp:134` draws one full-screen quad, and it is called for each of 38 haze layers.

## 5. Fix it

Turn on **Merge layers** (press A, or `bin/xodk pad --console HOST play fix.pad`). The haze becomes one layer with
the combined opacity of the 38.

![The same scene at 60 fps, meter reading ON BUDGET](screenshot_fixed.png)

## 6. Prove the fix

![Timeline and NV2A panel after the fix](view_after.png)

1. Every frame is green at 16.7 ms.
2. The GPU is busy for a sliver of each frame.
3. The haze is no longer the costliest call site. The boxes are, at 0.84 ms.

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "overdraw<3"
```

```text
frames average:   35.61 ms -> 16.68 ms  (-53%)  improved
GPU passes haze:  35.03 ms ->  0.77 ms  (-98%)  improved
```

`make verify` runs the same compare on the shipped captures and fails if overdraw is 3x or more.
