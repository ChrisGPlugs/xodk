# NV2A pipeline

The GPU is the limit, and overdraw is low. The cost is in how the NV2A is set up: the vertex program, the register
combiners and the texture filter. This sample shows how the **NV2A pipeline panel** tells them apart.
[Profiler guide](../../../docs/profiler.md#nv2a-pipeline)

## 1. See the problem

![A terrain mound on a checkered floor at 30 fps, meter reading OVER BUDGET](screenshot.png)

The meter reads OVER BUDGET at 30 fps, for one small mound and a floor.

## 2. Capture it

```sh
make run
bin/xodk profile capture HOST --for gpu --symbols build/bin/main.exe --out build/profiles/before.xprof
```

No console? Open the shipped `captures/before.xprof` in VS Code instead.

## 3. Read the verdict

```text
Verdict: OVER BUDGET, GPU-bound. 34.1 ms average against 16.7 ms, 106 of 106 frames over.
  1. 55.45 ms  dead or copy only combiner stage          DrawFloor (main.cpp:264)
  2. 55.45 ms  long combiner set up over many pixels     DrawFloor (main.cpp:264)
  3. 55.45 ms  anisotropic filtering on                  DrawFloor (main.cpp:264)
  4. 54.12 ms  heavy vertex load                         DrawTerrain (main.cpp:288)
```

Four findings, all real. The number beside an NV2A finding is the GPU time of the draws that carry it, not what
fixing it saves, and it lists the first call site only. The panel shows which of the four the time is in.

## 4. Find the cause

![Timeline and NV2A pipeline panel before the fix](view_before.png)

1. Frames take 33.6 or 49.8 ms.
2. The CPU spends 28 ms inside the `terrain` span.
3. Under it are `push buffer room` waits: the CPU is waiting for the GPU to take more commands. GPU-bound.
4. The panel has one card for each call site, costliest first. `DrawTerrain` has the whole GPU bar: 54.1 ms for
   only 24,204 pixels.
5. Its vertex program uses 105 of the 136 slots and runs on 217,800 vertices a frame.
6. Texture unit 0 is filtered with 8x anisotropy.
7. Eight combiner stages are enabled and seven are dead (struck through): nothing reads their output.
8. `DrawFloor` has the same combiner set-up and the same filter over seven times the pixels, and costs 1.33 ms.

Step 8 settles it. Pixel work is cheap in this scene, so the terrain's time is vertex work: the long program at
`main.cpp:288`, run 217,800 times a frame.

## 5. Fix it

Turn the switches on in the order the panel gives (`bin/xodk pad --console HOST play fix.pad` turns on all three):

- **Short program** cuts the vertex program from 105 slots to 8. This is the fix that matters.
- **Minimal combiner** enables one stage in place of eight.
- **Anisotropy off** uses plain trilinear filtering.

![The same scene at 60 fps, meter reading ON BUDGET](screenshot_fixed.png)

## 6. Prove the fix

![Timeline and NV2A pipeline panel after the fix](view_after.png)

1. Every frame is green at 16.7 ms.
2. The vertex program is 8 slots: 1.7 million slot runs a frame, down from 22.9 million.
3. Unit 0 is `mip linear` with no anisotropy.
4. One combiner stage is enabled, and it is used.

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:terrain<10ms"
```

```text
frames average:       34.15 ms -> 16.69 ms  (-51%)  improved
GPU passes terrain:   32.50 ms ->  2.52 ms  (-92%)  improved
GPU passes floor:      1.24 ms ->  0.48 ms  (-61%)  improved
```

The floor row is the combiner and filter fixes on their own: 0.76 ms. The terrain row is nearly all the short
program.

Two things to know when reading this capture:

- The GPU times in the panel come from the one frame the profiler measures draw by draw. In both captures that
  frame's terrain draw reads about 22 ms higher than the terrain pass does on every other frame, which is why the
  card still shows 25.1 ms after the fix. Use the panel to rank call sites and the GPU passes for the real cost.
- That measured frame is also the `1 of 222 frames over` in the after capture's verdict.

With a console, **Profile What-if** turns each of these three settings off on the running title and shows what each
one gains before you change any code. No what-if run is shipped with this sample.

`make verify` runs the same compare on the shipped captures.
