# What-if switches

## What it tells you
How many milliseconds of frame time each part of the draws costs on the GPU. It switches one part off or down
at a time while the title runs, measures frames before and after, and reports only changes larger than the
baseline's spread.

## When to reach for it
A `gpu_bound` frame or a GPU finding needs confirmation: is the cost fill, texture traffic, combiners, anisotropy,
depth culling, blending or one call site? The finding `costly_draw_few_pixels` and the NV2A findings point here.

## Capture
```
bin/xodk profile whatif HOST --symbols build/bin/main.exe
bin/xodk profile whatif HOST --symbols build/bin/main.exe --site main.cpp:263
```
It measures 60 frames per baseline and switch; in VS Code use **Profile What-if**. No capture file is written;
pictures are wrong on purpose while a switch is on.

## Read it
![GPU findings and what-if panel](../../../samples/perf_profiler/nv2a_pipeline/screenshot.png)

- Switches: W1 one-pixel scissor (fill), W2 tiny textures, W3 one combiner stage, W4 anisotropy off, W5 nearest
  filtering, W6 depth culling off, W7 skip draws, W8 blending off.
- A conclusion appears only when the change exceeds the baseline spread; otherwise the row says none.
- The scene must hold still for the measurement. `--site FILE:LINE` limits switches to one call site.
- Trap: xemu reports 0 GPU time, so no GPU conclusion can be drawn.

## Try it
[nv2a_pipeline](../../../samples/perf_profiler/nv2a_pipeline/README.md): a wasteful combiner set-up, a long vertex
program and anisotropy each show their cost and drop when the title switches the fix on.

## What to change
- Fill: merge passes, draw opaque front to back, use 16-bit colour and Z-cull; see
  [PERFORMANCE.md](../../../PERFORMANCE.md) section 2.
- Textures: compress, mipmap, power-of-two sides, anisotropy off; see section 5.
- Combiners and vertex programs: fewer stages and shorter programs; see section 4.

## Needs and limits
GPU time needs a console with timer queries; xemu gives none. The command needs a current OXOS debugger and a
running title whose symbols match `--symbols`; `xodk doctor` checks the console. `--frames` sets frames measured.

## For scripts and agents
`xodk profile whatif ... --json` prints `frames`, `site` and `switches`: each with `id`, `name`, `does`, `baseline`,
`switched`, `delta` (`gpuMs`, `cpuMs`, `frameMs`), `conclusion` and `reason`. Baseline and switch timings hold
`frames`, `mean`, `minimum`, `maximum` and `spread`, in milliseconds. A conclusion needs the change above the
spread; the tool prints why when it is not.
