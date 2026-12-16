gpu_overdraw
============

![screenshot](screenshot.png)

**Problem:** twelve full-screen alpha-blended haze layers. Every pixel is written thirteen times per frame, and the GPU
spends 9.5 ms on an effect a single layer can reproduce. The CPU is mostly idle; the frame is fill-rate bound.

**Covers:** GPU pass timing, GPU frame capture (per-draw GPU time and pixels written), choosing the captured frame
and draw limit, overdraw, frame replay, GPU time by call site, automatic passes and zoom-following tables.

## 1. Run

`make run` in this folder. Frame statistics are at the top left; the fix (**Merge layers**) is in the panel at the
bottom right.

## 2. Capture

VS Code: **Profile**, 3 seconds, select **GPU frame capture** and **Frame replay**. Command line:

```sh
bin/xodk profile capture HOST --seconds 3 --symbols build/bin/main.exe --frame --pictures --out before.xprof
```

Frame replay stalls on the GPU after every draw of one frame to read the render target back, so that frame takes far
longer than the rest (576 ms here). Ignore it when reading frame times.

## 3. Diagnose

![GPU frame capture and frame replay](profile.png)

*1.4 console: the twelve haze draws take 9.4 ms of the 10.3 ms GPU frame, each writing all 307 200 pixels; overdraw
12.25x.*

- **GPU passes:** `haze` 9.5 ms/frame, `towers` 2.6 ms; 12.8 ms GPU frame against a light CPU load.
- **Captured frame:** 37 draws, 10.27 ms GPU, overdraw 12.25x. `haze`: 12 draws, 9.39 ms, 3 686 400 pixels written.
- **Most expensive draws (GPU):** the twelve haze draws, 0.7–0.9 ms each, 307 200 pixels each (the full 640 x 480
  target).
- **Frame replay:** stepping through draws 25–36 with `]` shows each layer making only a small change to the image.

## 4. Root cause

![Most expensive draws with their call sites](profile_where.png)

*1.4 console: all expensive draws are issued at `main.cpp:133`; 9.4 ms of GPU time in total.*

- **Most expensive draws (GPU), call site column:** all twelve are `DrawHazeLayer (main.cpp:133)`, the `glBegin` of a
  full-screen quad.
- **GPU time by call site:** `main.cpp:133`, 12 draws, 9.39 ms, 3 686 400 pixels; the towers at `main.cpp:45`, 24
  draws, 0.85 ms.
- The call site is the line that called into GL. Its caller, the per-layer loop at `main.cpp:165`, is where the twelve
  passes come from.

## 5. Fix

**Merge layers** draws one layer with the combined opacity of the twelve, `1 - (1 - 0.06)^12`. General remedies for
full-screen layers: collapse them into one pass, render the effect into a small target and composite once, or combine
textures in the register combiners instead of blending extra passes.

## 6. Verify

Capture again with **GPU frame capture** only and compare. 1.4 console:

| Metric | Before | After |
|---|---|---|
| `haze` GPU pass (ms/frame) | 9.49 | 0.88 |
| GPU frame (ms) | 12.77 | 4.11 |
| captured frame GPU time (ms) | 10.26 | 1.70 |
| overdraw | 12.25x | 1.24x |

## 7. New in the updated view

- **Frame choice and draw limit:** `--frame N` captures the Nth frame from now; `--frame after-trigger` with
  `--trigger-frame-ms MS` captures the frame after the slow frame; `--frame-draws N` (1 to 8191, default 8191) sets how
  many of its draws are measured. The GPU report buffer is 16 bytes a slot (132 KB); draw events take 32 KB, allocated
  on the first captured draw.
- **Automatic GPU passes:** with frame statistics active, a title that does not call `gl::BeginPass` gets a pass on
  every render target change, named by target size and format, up to 32 passes/calls a frame.
- **Tables follow zoom:** zoom to the slow captured frame and tick **Tables follow zoom** so the slowest frames,
  spans, waits and GPU tables summarize that frame only; **Flame diff** compares CPU samples against another capture.
- **Compare with…** includes resources by kind and outstanding allocations by site, so the merged-layer fix's resource
  change and any allocations can be checked beside frame times.


**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
