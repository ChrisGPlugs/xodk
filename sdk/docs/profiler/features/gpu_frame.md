# GPU frame

## What it tells you
What the GPU does in one frame: its passes, each draw's GPU time and pixels written, overdraw, and the NV2A
pipeline facts behind the cost. It answers a `gpu_bound` frame or an `overdraw` finding.

## When to reach for it
The findings `gpu_bound`, `overdraw`, `costly_draw_few_pixels`, `full_screen_passes` or an `nv2a_*` finding
point here. Use [what_if](what_if.md) to measure which part moves the GPU time.

## Capture
`bin/xodk profile capture HOST --for gpu --out before.xprof` captures one frame draw by draw (3 s with samples).
In VS Code open the GPU lane, passes and captured frame. The frame is measured once; GPU time in xemu is 0.

## Read it
![The problem state on the sample's screen](../../../samples/perf_profiler/gpu_overdraw/screenshot.png)

- Healthy: overdraw at or below 3x, passes under budget, opaque geometry front to back.
- A problem: overdraw above 3x, a draw taking 1 ms or more for little screen area, or four or more full-screen passes.
- `capturedFrame.costliest` lists GPU ms, pixels, CPU µs, span and call site; `nv2a.findings` lists pipeline facts.
- Trap: the frame-replay/pictures capture is slow on purpose; do not judge its frame time.

## Try it
[gpu_overdraw](../../../samples/perf_profiler/gpu_overdraw/README.md): layered translucent quads push overdraw
above 3x until the title draws opaque geometry front to back and merges layers.
[nv2a_pipeline](../../../samples/perf_profiler/nv2a_pipeline/README.md) shows combiner, program and anisotropy findings.

## What to change
- Draw opaque geometry front to back, sky last; merge full-screen passes; use small render targets.
- Use 16-bit colour, Z24S8 depth with Z-cull and switch anisotropy off except where needed.
- Shorten vertex programs, remove dead combiner stages and unused texture units.
- See [PERFORMANCE.md](../../../PERFORMANCE.md) sections 2, 4 and 5.

## Needs and limits
GPU timings need a console. `--frame` needs a current OXOS debugger and kernel; `--samples --sample-idle` gives
the GPU lane and whole-run GPU estimate. `xodk doctor` shows what this console supports.

## For scripts and agents
`gpu.passes`, `capturedFrame` (`draws`, `gpuMilliseconds`, `pixels`, `screenPixels`, `overdraw`, `bySpan`,
`bySite`, `costliest`, `inOrder`, `unmeasured`), `nv2a` (`findings`, `targets`, `programs`, `sampling`,
`drawPipeline`, `geometry`, `hardwareCheck`), `gpuSampling`. Thresholds: overdraw 3.0; costly draw 1.0 ms and
0.25 of pixels; full-screen passes 4 draws and 0.5 ms; NV2A thresholds are in [findings](../findings.md).
