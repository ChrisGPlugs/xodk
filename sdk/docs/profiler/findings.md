# Findings

The profiler reports every finding from one rules table. A finding has an `id`, a `severity` (`high`, `medium`, `low` or
`info`), the `costMsPerFrame` it takes from the frame, a `summary`, `evidence` (`metric`, `value`, `threshold`), `where`
(call sites or objects), `fix`, a `learn` page, a `sample` and, when more data would confirm it, `captureMore`. Findings
are ranked by cost; capture-quality findings (category `capture`) print first. A finding never fires on xemu timings:
xemu reports counts, bytes, pixels and static facts only.

Use this page to confirm what a finding means before changing code. Each section gives the meaning, how to confirm it,
the fixes and the sample. Feature pages explain the tables; the rules table in `tools/xodk/xodk.py` holds the
thresholds.

## Capture quality

### ring_overflowed

**Severity:** high. **Confidence:** measured. **Means:** The event ring overwrote events before the capture fetched
them.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Capture with --for hitch/--stream or raise --ring-bytes.

**Thresholds:** `minLost` 1.

**Learn and try:** [sample](../../samples/perf_profiler/file_stalls/README.md), [feature page](features/hitches.md),
capture with `bin/xodk profile capture --for hitch`.

### stacks_truncated

**Severity:** medium. **Confidence:** measured. **Means:** A significant share of CPU stacks stopped before reaching the
outermost function.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Raise --sample-depth or --sample-scan.

**Thresholds:** `minCutShare` 0.05.

**Learn and try:** [sample](../../samples/perf_profiler/cache_misses/README.md), [feature
page](features/cpu_sampling.md), capture with `bin/xodk profile capture --for cpu --sample-depth 64`.

### timings_from_xemu

**Severity:** info. **Confidence:** measured. **Means:** The capture comes from xemu, so timings describe the host PC
and only counts, bytes, pixels and static facts are valid.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Take timing captures on a console.

**Learn and try:** [feature page](workflow.md).

### symbols_mismatch

**Severity:** high. **Confidence:** measured. **Means:** CPU stacks were recorded but could not be named because symbols
do not match the running build.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Use the main.exe from the running build.

**Learn and try:** [feature page](reference/messages.md).

### feature_missing

**Severity:** info. **Confidence:** measured. **Means:** Some optional data could not be recorded because the console
debugger or kernel lacks the feature.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Use a current OXOS debugger; xodk doctor shows what this console supports.

**Learn and try:** [feature page](reference/messages.md).

## Frame

### over_budget

**Severity:** low. **Confidence:** measured. **Means:** One or more frames ran longer than the display budget.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Bring the frame under the display budget; fix the highest-cost finding.

**Thresholds:** `minOverBudgetFrames` 1.

**Learn and try:** [sample](../../samples/perf_profiler/draw_calls/README.md), [feature page](features/frame_time.md).

### hitches

**Severity:** medium. **Confidence:** measured. **Means:** The longest frame is a spike well above the budget while most
frames stay within it.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Find the slow frame's span, wait or file call; see docs/profiler/workflow.md.

**Thresholds:** `minLongestOverBudgetRatio` 1.5, `minLongestOverBudgetMs` 2.0, `maxOverBudgetShare` 0.2.

**Learn and try:** [sample](../../samples/perf_profiler/file_stalls/README.md), [feature page](features/frame_time.md),
capture with `bin/xodk profile capture --for hitch`.

### headroom

**Severity:** info. **Confidence:** measured. **Means:** The average frame is well under budget and no frame missed it.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** The frame is under budget; spend the headroom on the title or keep it as margin.

**Thresholds:** `maxAverageBudgetRatio` 0.75.

**Learn and try:** [sample](../../samples/perf_profiler/file_stalls/README.md), [feature page](features/frame_time.md).

## Bottleneck

### cpu_bound

**Severity:** medium. **Confidence:** inferred. **Means:** Frames miss budget while the CPU is busy and the CPU waits
little for the GPU.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Use the CPU, spans and draw tables to find the line that fills the frame.

**Thresholds:** `maxSwapWaitShare` 0.25, `minGpuShare` 0.75.

**Learn and try:** [sample](../../samples/perf_profiler/cpu_hot_function/README.md), [feature page](workflow.md),
capture with `bin/xodk profile capture --for draws`.

### gpu_bound

**Severity:** medium. **Confidence:** inferred. **Means:** The GPU frame time or the swap wait is close to the frame
time while frames miss budget.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Capture a GPU frame (--for gpu) and inspect its passes and most expensive draws.

**Thresholds:** `minSwapWaitShare` 0.25, `minGpuShare` 0.75.

**Learn and try:** [sample](../../samples/perf_profiler/gpu_overdraw/README.md), [feature page](features/gpu_frame.md),
capture with `bin/xodk profile capture --for gpu`.

### push_buffer_waits

**Severity:** medium. **Confidence:** measured. **Means:** The CPU waits for room in the GPU push buffer during the
frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Reserve larger push buffer blocks or raise gpu::SetPushBufferSize.

**Thresholds:** `minWaitsPerFrame` 0.5, `minMsPerFrame` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/draw_calls/README.md), [feature page](features/draw_calls.md).

### staging_waits

**Severity:** medium. **Confidence:** measured. **Means:** The CPU waits for room in the array staging ring during the
frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Put static arrays in vertex buffer objects, or enlarge the staging ring.

**Thresholds:** `minWaitsPerFrame` 0.5, `minMsPerFrame` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/draw_calls/README.md), [feature page](features/draw_calls.md).

## CPU

### span_dominates

**Severity:** high. **Confidence:** measured. **Means:** One named span takes a large share of the frame with its own
work (self time).

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Move the work out of the dominant span or narrow it with nested spans.

**Thresholds:** `minSelfMsPerFrame` 1.0, `minShare` 0.3.

**Learn and try:** [sample](../../samples/perf_profiler/cpu_hot_function/README.md), [feature page](features/spans.md).

### hot_function

**Severity:** medium. **Confidence:** measured. **Means:** One function carries a large share of CPU samples.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Open the function in the source lines table and cut the hottest line.

**Thresholds:** `minShare` 0.3, `minSamples` 50.

**Learn and try:** [sample](../../samples/perf_profiler/cpu_hot_function/README.md), [feature
page](features/cpu_sampling.md), capture with `bin/xodk profile capture --for cpu`.

### hot_line

**Severity:** medium. **Confidence:** measured. **Means:** One title source line carries a large share of the thread
samples.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Change the hottest title source line; check the disassembly for the instruction.

**Thresholds:** `minShare` 0.3.

**Learn and try:** [sample](../../samples/perf_profiler/cpu_hot_function/README.md), [feature
page](features/cpu_sampling.md), capture with `bin/xodk profile capture --for cpu`.

### kernel_time

**Severity:** medium. **Confidence:** measured. **Means:** The kernel runs for a significant share of sampled time.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Reduce kernel calls in the frame: buffered I/O, fewer locks and sleeps.

**Thresholds:** `minShare` 0.1.

**Learn and try:** [sample](../../samples/perf_profiler/audio_thread/README.md), [feature
page](features/cpu_sampling.md), capture with `bin/xodk profile capture --for cpu`.

### worker_thread_load

**Severity:** medium. **Confidence:** inferred. **Means:** A non-main thread carries a large share of CPU samples.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Move or reduce the work on the worker thread; check that it does not starve the main thread.

**Thresholds:** `minThreadShare` 0.35.

**Learn and try:** [sample](../../samples/perf_profiler/audio_thread/README.md), [feature
page](features/threads_and_waits.md), capture with `bin/xodk profile capture --for cpu`.

## Threads

### lock_contention

**Severity:** high. **Confidence:** measured. **Means:** Threads block on critical sections or mutexes for measurable
time a frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Shrink the critical section or hand work to the other thread through a queue.

**Thresholds:** `minMsPerFrame` 0.5.

**Learn and try:** [feature page](features/threads_and_waits.md).

### preempted_span

**Severity:** low. **Confidence:** inferred. **Means:** Higher-priority threads preempt spans for measurable time a
frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Raise the span thread's priority or shorten the preempting higher-priority work.

**Thresholds:** `minPreemptMsPerFrame` 0.5.

**Learn and try:** [feature page](features/threads_and_waits.md).

### sleep_in_frame

**Severity:** low. **Confidence:** measured. **Means:** Frame-path code sleeps for measurable time a frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Move sleeps off the frame path; wait on the object that completes the work.

**Thresholds:** `minMsPerFrame` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/file_stalls/README.md), [feature
page](features/threads_and_waits.md).

## Draw submission

### immediate_mode_draws

**Severity:** high. **Confidence:** measured. **Means:** Many draws each frame use immediate mode or other non-buffer
vertex submission.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Put static geometry in vertex buffer objects. Sort draws by texture and set state once.

**Thresholds:** `minDrawsPerFrame` 20, `minShare` 0.5, `minMsPerFrame` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/draw_calls/README.md), [feature page](features/draw_calls.md),
capture with `bin/xodk profile capture --for draws`.

### state_resent_per_draw

**Severity:** medium. **Confidence:** measured. **Means:** Most draws resend one group of GL state (for example texture
stages or blend).

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Group draws by material: set each kind of state once, then draw its batches.

**Thresholds:** `minGroupShare` 0.8, `minDrawsPerFrame` 10, `minMsPerFrame` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/draw_calls/README.md), [feature page](features/draw_calls.md),
capture with `bin/xodk profile capture --for draws`.

### combiner_setups_built

**Severity:** medium. **Confidence:** measured. **Means:** Many NV2A combiner set-ups are built each frame compared with
the draw count.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Use one texture base format and keep the set-ups' keys equal.

**Thresholds:** `minBuiltPerFrame` 4, `minShareOfDraws` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature
page](features/draw_calls.md), capture with `bin/xodk profile capture --for draws`.

### client_arrays_staged

**Severity:** medium. **Confidence:** measured. **Means:** Client vertex arrays are copied into the staging ring each
frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Put static geometry in vertex buffer objects instead of client arrays.

**Thresholds:** `minKilobytesPerFrame` 64, `minMsPerFrame` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/draw_calls/README.md), [feature page](features/draw_calls.md),
capture with `bin/xodk profile capture --for draws`.

## GPU

### overdraw

**Severity:** high. **Confidence:** measured. **Means:** The captured frame writes many more pixels than the screen has.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Draw opaque geometry front to back, merge full-screen passes and draw the sky last.

**Thresholds:** `minOverdraw` 3.0.

**Learn and try:** [sample](../../samples/perf_profiler/gpu_overdraw/README.md), [feature page](features/gpu_frame.md),
capture with `bin/xodk profile capture --for gpu`.

### costly_draw_few_pixels

**Severity:** medium. **Confidence:** measured. **Means:** A draw with a small pixel footprint takes a large GPU time.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Cut the draw's vertex program, texture reads or state; use what-if W1/W2/W4 to isolate it.

**Thresholds:** `minGpuMs` 1.0, `maxPixelsShare` 0.25.

**Learn and try:** [sample](../../samples/perf_profiler/gpu_overdraw/README.md), [feature page](features/gpu_frame.md),
capture with `bin/xodk profile capture --for gpu`.

### full_screen_passes

**Severity:** medium. **Confidence:** measured. **Means:** Several draws fill the whole screen in the captured frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Merge full-screen passes into one, or render effects into a smaller target.

**Thresholds:** `minFullScreenDraws` 4, `minGpuMs` 0.5, `pixelShare` 0.9.

**Learn and try:** [sample](../../samples/perf_profiler/gpu_overdraw/README.md), [feature page](features/gpu_frame.md),
capture with `bin/xodk profile capture --for gpu`.

## NV2A pipeline

### nv2a_dead_combiner_stage

**Severity:** high. **Confidence:** measured. **Means:** A combiner stage's output is read by nothing (dead or copy-only
stage).

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Remove stages whose outputs nothing reads.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_texture_bound_unread

**Severity:** medium. **Confidence:** measured. **Means:** A texture unit is bound or enabled but no stage reads it.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Disable unused texture units.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_long_combiner_setup

**Severity:** high. **Confidence:** measured. **Means:** A long combiner set-up runs on a large surface.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Merge passes into fewer general stages.

**Thresholds:** `longStageCount` 4, `longStageMinPixels` 10000.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_anisotropy_on

**Severity:** high. **Confidence:** measured. **Means:** Anisotropic filtering is enabled on a sampled texture.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Leave anisotropic filtering off unless the surface needs it.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_texture_no_mipmaps

**Severity:** medium. **Confidence:** measured. **Means:** A minified large texture has no mipmaps.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Mipmap minified textures.

**Thresholds:** `largeTextureSizeClass` 3.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_linear_texture

**Severity:** medium. **Confidence:** measured. **Means:** A large texture uses a linear (non-swizzled) layout.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Use power-of-two swizzled textures.

**Thresholds:** `linearTextureSizeClass` 2.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_texture_shader_unused

**Severity:** medium. **Confidence:** measured. **Means:** A texture shader stage contributes nothing to the output.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Disable texture shader stages whose result nothing reads.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_clip_planes_take_stages

**Severity:** medium. **Confidence:** measured. **Means:** Clip planes consume combiner or vertex stages.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Use vertex-program clipping or fewer clip planes.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_heavy_vertex_load

**Severity:** high. **Confidence:** measured. **Means:** Vertex program work per frame is high.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Shorten vertex programs; reduce vertices or lights.

**Thresholds:** `heavyProgramLoad` 2000000, `heavyLightingLoad` 20000.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_depth_culling_off

**Severity:** high. **Confidence:** measured. **Means:** The render target cannot use NV2A depth culling (subsurface or
layout reason listed).

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Use a tiled Z24S8 depth buffer and keep depth culling on.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_unmeasured_draws

**Severity:** medium. **Confidence:** measured. **Means:** Some draws in the captured frame have no GPU time
measurement.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Shorten the captured frame or raise --frame-draws.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_depth_only_clear

**Severity:** medium. **Confidence:** measured. **Means:** A depth-only clear after stencil was written costs extra
work.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Clear depth and stencil together.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_always_depth_write

**Severity:** medium. **Confidence:** measured. **Means:** GL_ALWAYS with depth writes draws a large surface.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Avoid GL_ALWAYS with depth writes on large surfaces.

**Thresholds:** `alwaysDepthMinPixels` 10000.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_unindexed_triangles

**Severity:** medium. **Confidence:** measured. **Means:** A large mesh is drawn without indexed elements.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Index the mesh with glDrawElements or glDrawRangeElements.

**Thresholds:** `largeMeshVertices` 1000.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_fat_vertices

**Severity:** medium. **Confidence:** measured. **Means:** A large mesh uses wide vertices.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Compact vertex formats; fewer attributes.

**Thresholds:** `largeMeshVertices` 1000, `fatVertexBytes` 32.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_vertex_cache_order

**Severity:** medium. **Confidence:** measured. **Means:** A large indexed mesh misses the post-transform vertex cache
often.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Reorder indices for the post-transform vertex cache.

**Thresholds:** `largeMeshVertices` 1000, `vertexCacheMissRatio` 1.5.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

### nv2a_target_not_cullable

**Severity:** medium. **Confidence:** measured. **Means:** A render target's depth buffer cannot be culled.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Use a tiled Z24S8 depth buffer.

**Learn and try:** [sample](../../samples/perf_profiler/nv2a_pipeline/README.md), [feature page](features/gpu_frame.md).

## Memory

### leak

**Severity:** high. **Confidence:** measured. **Means:** Memory remains allocated at the end, or free memory falls and
heap use rises over the capture.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Free the blocks allocated by the leaking site, or reuse a pool.

**Thresholds:** `minOutstandingBytes` 65536, `minFreeDropBytes` 1048576, `minHeapGrowthBytes` 1048576.

**Learn and try:** [sample](../../samples/perf_profiler/memory/README.md), [feature page](features/memory.md), capture
with `bin/xodk profile capture --for memory`.

### allocation_churn

**Severity:** medium. **Confidence:** measured. **Means:** Heap allocations and frees happen at a high rate every frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Allocate once or from a pool instead of every frame.

**Thresholds:** `minAllocationsPerFrame` 100, `minBytesPerFrame` 65536.

**Learn and try:** [sample](../../samples/perf_profiler/memory/README.md), [feature page](features/memory.md), capture
with `bin/xodk profile capture --for memory`.

### fragmentation

**Severity:** medium. **Confidence:** measured. **Means:** A large free total is spread over small blocks so allocation
request sizing suffers.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Allocate the persistent large blocks up front, or reuse them.

**Thresholds:** `minFreeBytes` 65536, `maxLargestShare` 0.25, `minFreeBlocks` 20.

**Learn and try:** [sample](../../samples/perf_profiler/memory/README.md), [feature page](features/memory.md).

### uncompressed_textures

**Severity:** medium. **Confidence:** measured. **Means:** Large textures use an uncompressed colour format.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Compress textures to DXT1/DXT5 with a mip chain (XODK_TEXTURES).

**Thresholds:** `minTextureBytes` 262144.

**Learn and try:** [sample](../../samples/perf_profiler/memory/README.md), [feature page](features/memory.md).

### textures_without_mipmaps

**Severity:** medium. **Confidence:** measured. **Means:** Large textures have a single mip level.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Mipmap static textures; use a power-of-two swizzled texture.

**Thresholds:** `minSide` 256.

**Learn and try:** [sample](../../samples/perf_profiler/memory/README.md), [feature page](features/memory.md).

## File I/O

### file_io_in_frame

**Severity:** high. **Confidence:** measured. **Means:** A file call of several milliseconds runs inside a frame, often
the slowest frame.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting. If the data is missing, take the capture it names.

**Fix:** Load the file before the frame, behind the splash, into memory.

**Thresholds:** `minCallMs` 2.0, `minPerFrameMs` 0.5.

**Learn and try:** [sample](../../samples/perf_profiler/file_stalls/README.md), [feature page](features/file_io.md),
capture with `bin/xodk profile capture --for hitch`.

### small_reads

**Severity:** medium. **Confidence:** measured. **Means:** A file is read many times in small blocks.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Read in large blocks with the C library's buffered I/O or a bigger buffer.

**Thresholds:** `maxBytesPerRead` 4096, `minReads` 5, `minMs` 1.0.

**Learn and try:** [sample](../../samples/perf_profiler/file_stalls/README.md), [feature page](features/file_io.md).

### long_seeks

**Severity:** medium. **Confidence:** measured. **Means:** File access jumps large distances within a file.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Read a file sequentially or keep its small tail in memory.

**Thresholds:** `minSeekBytes` 65536.

**Learn and try:** [sample](../../samples/perf_profiler/file_stalls/README.md), [feature page](features/file_io.md).

## Audio

### software_mixing_cost

**Severity:** high. **Confidence:** measured. **Means:** Software audio mixing takes a measurable share of a frame on
its span.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Use APU voices or a lookup table instead of per-sample libm calls.

**Thresholds:** `minMsPerFrame` 4.0.

**Learn and try:** [sample](../../samples/perf_profiler/audio_thread/README.md), [feature page](features/audio.md).

### stream_underruns

**Severity:** medium. **Confidence:** measured. **Means:** An audio stream ran dry or stayed near empty.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Feed the stream earlier or increase the buffered milliseconds.

**Thresholds:** `minDryMarks` 1, `minBufferedMs` 5.0.

**Learn and try:** [sample](../../samples/perf_profiler/audio_thread/README.md), [feature page](features/audio.md).

## Hardware counters

### cache_misses

**Severity:** high. **Confidence:** inferred. **Means:** L1 or L2 cache line fills run at a high rate.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Pack hot data densely; avoid large strides and pointer chasing.

**Thresholds:** `minLinesPerMs` 15000.0.

**Learn and try:** [sample](../../samples/perf_profiler/cache_misses/README.md), [feature
page](features/hardware_counters.md).

### branch_mispredictions

**Severity:** medium. **Confidence:** inferred. **Means:** Retired branches mispredict at a high rate per thousand
instructions.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Make branches predictable or use branchless arithmetic.

**Thresholds:** `minRatePer1000` 10.0.

**Learn and try:** [feature page](features/hardware_counters.md).

### float_assists

**Severity:** medium. **Confidence:** inferred. **Means:** Floating-point microcode assists run at a high rate
(denormals, unsupported values).

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Flush denormals to zero or add a small bias so values stay normal.

**Thresholds:** `minRatePer1000` 1.0.

**Learn and try:** [feature page](features/hardware_counters.md).

### partial_register_stalls

**Severity:** medium. **Confidence:** inferred. **Means:** The processor stalls on partial-register writes/reads at a
high rate.

**Confirm:** Confirm with the `where` call site and the `evidence` values in the report; check the trust line before
acting.

**Fix:** Write full registers; avoid partial-register writes before reads.

**Thresholds:** `minRatePerMs` 1.0.

**Learn and try:** [feature page](features/hardware_counters.md).

