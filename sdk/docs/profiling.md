# Profiling a title

The XODK profiler records a running title on a console at full speed: frame and GPU times, spans, GPU waits, draw
calls, file I/O, memory, and optionally sampled call stacks, per-draw GPU cost and heap allocations. Captures open in
VS Code's profile view and are also available as text and JSON reports. Every cost is attributed to a function and
source line in the title. Take timings on a console: xemu can record, but its CPU times are the host PC's and it
reports no GPU timings.

1. [Quick start](#quick-start)
2. [Tutorial: eight lessons](#tutorial-eight-lessons)
3. [The profile view](#the-profile-view)
4. [Analysis workflow](#analysis-workflow)
5. [Capture options](#capture-options)
6. [JSON report](#json-report)
7. [Instrumenting title code](#instrumenting-title-code)
8. [Reference](#reference)

## Quick start

Requirements: the title running on a console (or xemu) with OXOS's debugger extension enabled, set up as for debugging
([`debugging.md`](debugging.md)), and the matching build on the PC.

**VS Code** (the XODK extension in `../vscode_extension/`), with the title's folder open:

1. `make run`.
2. In the **XODK Consoles** view, right-click the console and choose **Profile**.
3. Choose a duration (5 seconds is a reasonable default) and any additional data: **CPU samples**, **Draw calls**,
   **GPU frame capture**, **Frame replay**, **Allocations**. Frames, spans, GPU waits, memory and file I/O are always
   recorded.
4. The capture opens in the profile view and is saved in `build/profiles/`.

**Command line**, from the title's folder:

```sh
bin/xodk profile capture HOST --seconds 5 --symbols build/bin/main.exe --out before.xprof
bin/xodk profile report before.xprof          # text report (--json for scripts and agents)
code before.xprof                             # open in VS Code's profile view
```

**`main.exe`** is the linked PE image the build produces before converting it to `default.xbe`. It carries the symbol
table, DWARF line information and unwind tables, none of which go into the XBE. The profiler uses it on the PC to
locate the recorder in the running title and to resolve addresses to functions and source lines, so it must match the
build running on the console: profile directly after `make run`.

A capture currently needs that matching `main.exe`: an XBE has no symbol table, so the tool cannot locate the recorder
in a title without one. Profiling a symbol-less XBE (a title built with XODK whose `main.exe` was not kept, or was
stripped) is not supported yet; the planned support keeps the raw disassembly and every part that needs no names
(frames, GPU waits, spans, memory map, files, audio, counters), with function names and source lines when a matching
symbol file is available.

## Tutorial: eight lessons

The samples in [`samples/perf_profiler/`](../samples/perf_profiler/) each contain one performance problem and a switch
that fixes it; [`cache_misses`](../samples/perf_profiler/cache_misses/) covers the hardware counters (`--counters cache`).
Each lesson introduces one part of the profiler; the sample's README is the full walkthrough with screenshots and
console measurements. For each: `make run`, capture with the options listed, diagnose, trace the cost
to its source line, enable the fix (D-pad to select, A to toggle), capture again and **Compare with…** the first
capture.

**1. Frame budget and spans** ([`cpu_hot_function`](../samples/perf_profiler/cpu_hot_function/), no options). Frames
are 16.7 ms, on budget at 60 fps. Each frame on the main thread's track ends in a red `swap` wait, the headroom left in
the frame: 7.5 ms. **Spans (per frame)** ranks spans by self time; `waves` costs 6.3 ms/frame. Spans identify the
subsystem, not the code.

**2. CPU sampling and source lines** (same sample, **CPU samples**). The flame graph shows the main thread spending
most of its time in `sinf` and `cosf` under `UpdateWaves`. The call tree quantifies it: `UpdateWaves` 5.4 ms/frame
inclusive, `sinf` 2.9 ms and `cosf` 1.4 ms, self time close to inclusive time. **CPU: title source lines** attributes
4.6 ms/frame to `UpdateWaves (main.cpp:98)`, the per-vertex height computed from three `sin`/`cos` terms. `UpdateWaves`
is inlined into `main`; inlined frames are resolved from the DWARF data. With **Sine table** enabled, `waves` drops to
1.2 ms and the swap wait grows to 12.6 ms.

**3. Worker threads** ([`audio_thread`](../samples/perf_profiler/audio_thread/), **CPU samples**). Frame times are on
budget and the main thread is lightly loaded, yet SDL's `audio: SDL mix` span on a second track takes 4.1 ms/frame.
Selecting that thread in the flame graph's thread list shows `FeedAudio` calling `sinf` and `fmodf`; title source lines
attribute 2.2 ms/frame to `Synthesize (main.cpp:94)` and 1.0 ms to line 95. Load on other threads does not show in
frame times until it starves the main thread.

**4. Frame-time outliers and file I/O** ([`file_stalls`](../samples/perf_profiler/file_stalls/), no options, 6 s).
Average frame time is fine, but **Slowest frames** shows a 33 ms frame every two seconds. N zooms the timeline to it:
the `level data` span is filled with blocking file calls. **File I/O** reports 128 reads and 128 seeks of
`D:\default.xbe` per stall; **File I/O by call site** attributes them to the unbuffered `fread` at
`ReadPartFromDisc (main.cpp:68)` and the `fseek` at line 67, called from `main.cpp:217`.

**5. Draw call cost** ([`draw_calls`](../samples/perf_profiler/draw_calls/), **Draw calls** and **CPU samples**, 2 s).
147 draws per frame at 25 µs CPU each, most of it state emission. **State groups sent** shows transform, texture stages
and blend re-sent by almost every draw. **Draw calls by call site** attributes 145 of them to
`DrawCrateImmediately (main.cpp:188)`, a per-crate `glBegin`; title source lines put 3.4 ms/frame on `glVertex3f`
(line 192) and 3.1 ms on `glEnd` (line 194). Draws are cheap only when they change little state: batch by material from
vertex buffer objects ([`PERFORMANCE.md`](../PERFORMANCE.md) section 5). With both fixes: 4 draws, `crates` from 10.9
to 0.3 ms.

**6. GPU cost and overdraw** ([`gpu_overdraw`](../samples/perf_profiler/gpu_overdraw/), **GPU frame capture** and
**Frame replay**). The CPU is mostly idle; the `haze` GPU pass takes 9.5 ms. The captured frame has an overdraw of
12.25x. **Most expensive draws (GPU)** lists twelve full-screen draws issued at `DrawHazeLayer (main.cpp:133)`;
**GPU time by call site** totals them at 9.4 ms. Frame replay shows each layer changing the image only slightly.

**7. Memory leaks and resources** ([`memory`](../samples/perf_profiler/memory/), **Allocations**, 8 s). `free memory`
drops in steps once per second and `heap used` rises; in a steady scene both are flat. The memory map under the
timeline shows the physical-memory split at the snapshot as a legend and pie chart (free, kernel, extensions, title
image, virtual memory and GPU memory with `OXOS-MEMORY?`), with the heap's and GPU heap's largest free blocks and
free-block counts below. **Outstanding allocations** lists the blocks allocated during the capture and not freed, by
call site and call stack: nine 256 KB blocks from `UseBuffer (main.cpp:49)`, one per second. **Largest resources**
shows two 1 MB RGBA8 textures with a single mip level, created at `UploadPictures (main.cpp:98)`; DXT1 with a mip chain
takes 170 KB each.

**8. A complete title.** Real titles combine several of these. Capture with **CPU samples** and **Draw calls**, then
**GPU frame capture** if the GPU is the bottleneck, and work top-down as in the
[analysis workflow](#analysis-workflow). `showcase/neon_alley` at 720p with all effects enabled, on a 1.4:

- Frames hold 16.7 ms with an 8.2 ms/frame swap wait: the main thread finishes in half the frame, leaving headroom.
- The audio thread spends 5.5 ms/frame in `audio: SDL mix` (lesson 3), in the title's software mixer: title source lines
  attribute it to `LowPass::Run (sound.cpp:76)` and `MixSign (sound.cpp:306, 308, 320)`, per-sample filtering and
  synthesis. Lookup tables, or APU voices with the DSP's filters, would remove most of it.
- 28% of main-thread samples are under `glVertex3f`, from immediate-mode sprites and mist: `EmitSprite
  (renderer.cpp:533)` 0.57 ms/frame and `EmitMistCorner (renderer.cpp:720)` 0.46 ms/frame (lessons 2 and 5). Vertex
  buffer objects or display lists would remove most of it.
- 44 draws per frame at 73 µs CPU each, 20 µs of it state emission. `DrawStrip (renderer.cpp:127)` issues 9.8 draws per
  frame at 85 µs each, re-sending program constants (90%) and combiner state (80%) (lesson 5).
- The GPU frame capture records 30 draws, 12.4 ms of GPU time and an overdraw of 2.15x; the most expensive draw is a
  `DrawStrip` pass at 3.4 ms, writing 548 000 pixels (lesson 6).
- The resource inventory lists 24 textures totalling 12.1 MB, 10.6 MB of it RGBA8 with full mip chains, created at
  `UploadTexture (procedural_textures.cpp:165)` (lesson 7). DXT5 would cut the RGBA8 share to about 2.6 MB.

## The profile view

**Recently added to the view:** exact run lanes (and 1 ms sampled lanes from `--sample-idle`) with each span's
running / not running split; blocking waits in purple; the frame counters row and counter columns in the tables with
counter rows in comparisons; the memory map legend and pie chart with largest free blocks and free-block counts; the Audio row; the Log row with console
lines; the span-duration histogram; the **Disassemble a function** panel with samples and counter deltas per
instruction and source line; **Flame diff** and expanded comparison rows; **Tables follow zoom**; and **Profile Live**
(rolling frame graph with **Pause and capture**). The screenshots below show each on console captures.

![The profile view: timeline, run lanes, frame counters, memory map, frame-time histogram and span durations](images/profile_view_timeline.png)

*`cache_misses` on a 1.4 (5.0 s, 302 frames). Header; frames and GPU rows; the `frame counters` row drawing
`DCU_LINES_IN` and `L2_LINES_IN` per frame; exact run lanes from the API 1.4.1 kernel's thread switch records (main, two
title threads and idle); the title's spans and Log row; counter rows; the memory map legend and pie chart (with the
`OXOS-MEMORY?` breakdown); the frame-time histogram; and the span-duration histogram for `layout` (p50 2.76 ms, p99
2.85 ms, max 2.86 ms).*

**Header:** title and console, capture length, frame count, average and maximum frame time, GPU frame time; then the
search box, **Compare with…**, and **Tables follow zoom** (and **Flame diff** once a second capture is compared).

**Timeline**, top to bottom:

| Row | Content |
|---|---|
| frames | one box per frame, width proportional to its duration: green up to the budget, yellow up to twice it, red above; thin vertical lines mark the vertical blanks, so a frame that missed one shows the gap |
| GPU | GPU time per frame, split into the passes the title times with `gl::BeginPass` (only when the title uses frame statistics) |
| main thread, thread 1, … | spans, nested by depth and coloured by name; GPU waits in red (push buffer, staging ring, swap); file calls in blue; blocking waits in purple; with **Draw calls**, a tick per draw under the spans, height proportional to its CPU cost |
| run lanes | with the debugger's thread switch records (`oxos_gdb` 1.2.3 on, console `switch=1`), one row per thread with the exact times it ran; each span's tooltip gives the time its thread ran and did not, and the red strip along the top of a span marks where another thread took over. Without the switch hook, `--sample-idle` (sampler mode `all`) gives 1 ms sampled lanes labelled `(1 ms)` as the fallback |
| interrupts/DPCs | samples taken at dispatch level or above (the title's or kernel's DPCs and interrupt routines), each a tick coloured by level, the innermost function in the tooltip |
| Audio | hardware voices in use (line scaled to the total), the SDL stream's buffered milliseconds (blue), and red ticks where a stream ran dry |
| counters | one graph per counter with its range: free memory, heap, GPU heap, staging and push buffer bytes per frame, and title counters |
| Log | a tick per debug output line written while recording (the title's own, and kernel and extension lines from the console's log times), its text in the tooltip; the Log table jumps to a line's time |

Marks (`profile::Mark`) are triangles on their thread's track. Hovering any element shows its details.

**Memory map** (under the timeline, when the capture has a recorder state block of version 9 or later): a legend on
the left with each block's colour, name, size and share and a pie chart on the right using the same fixed colour
per block; the blocks (free, title image, heap used, profiler, GPU memory, kernel and extensions, and with
`OXOS-MEMORY?` the kernel's own breakdown); the heap's and GPU heap's largest free block and free-block counts; and
the change since the recording's first snapshot. Hovering a legend entry describes its block (loaded extension images
and their state pages, for example).

![Run lanes, the Audio row and the Log row](images/profile_view_audio_run_lanes.png)

*`audio_thread` on a 1.4 with the API 1.4.1 kernel and `oxos_gdb` 1.2.3: exact run lanes for the main, SDL audio
(`SDLAudioP15`), worker and idle threads; the Audio row (hardware voices in use 1 of 256, the SDL stream's buffered
milliseconds 55 to 58, DSP load 19 permille; red ticks mark streams running dry); the Log row.*

![Memory map legend and pie chart, frame-time histogram and span durations](images/profile_view_memory.png)

*The memory map legend and pie chart with the `OXOS-MEMORY?` breakdown (free, kernel, extensions,
extension rings, title image, virtual memory, title page tables, GPU memory, unlisted), the heap, GPU heap and
profiler details below, the frame-time histogram and the span-duration panel for `audio: SDL mix` (p50 5.18 ms, p99
5.26 ms, max 5.26 ms).*

| Input | Action |
|---|---|
| wheel, W/S | zoom |
| drag, A/D, arrow keys | pan |
| double-click, 0 | show the whole capture |
| N / P | next / previous of the slowest frames |
| / | search |
| [ / ] | step through frame replay |

**Frame-time histogram:** one bar per 1 ms bucket with a line at the budget; hovering says how many frames the bucket holds,
and clicking a bucket outlines those frames on the timeline and zooms the timeline to them.

**Flame graph:** the CPU samples of one thread within the timeline's visible range, outermost frames at the top, each box
as wide as its share of samples. The thread list next to the heading selects the thread. Zooming the timeline to a
single frame restricts the graph to that frame. With a second capture loaded through **Compare with…** (the open
capture is `before`, the picked one `after`), **Flame diff** colours the boxes by the change in self samples a frame
from before to after (red: more in the after capture, blue: fewer), with the delta in the tooltip.

**Span durations:** pick a span name to see the distribution of its durations (20 buckets), with calls, p50, p99 and
maximum; clicking a bucket zooms the timeline to the first span in it.

**Disassembly:** in the function tables, clicking a function under **Disassemble a function** disassembles it from
`main.exe` with `llvm-objdump` and lists every instruction's CPU samples and (with counters) counter deltas beside its
source line, with a source-line summary above it. **only instructions with samples** filters the instruction table to
instructions that were sampled or carry counter deltas. Inlined functions are disassembled within their containing
symbol, with the lines named for the inlined function. At 1 ms sampling the per-instruction and per-line figures are
statistical.

![Disassembly of ComputeLayout with samples and counter deltas](images/profile_view_disassembly.png)

*`cache_misses` on a 1.4: **Disassemble a function** on `(anonymous namespace)::ComputeLayout` (inlined into `_main`),
with **only instructions with samples** on. The line summary shows 396 samples and 3 981 584 / 4 163 769 counter counts
at `main.cpp:102`, 197 and 1 943 158 / 2 037 406 at `main.cpp:103`, and 65 at `main.cpp:100`; the instruction table shows
the loop's `andl $0x3f, %ecx` etc. with per-instruction samples and DCU/L2 deltas.*

**Tables follow zoom:** the checkbox in the header switches the tables from the whole capture to the visible range of
the timeline (frames, spans, waits, draws, CPU samples and lines, files, counters clipped to it).

![The flame graph and call tree](images/profile_view_calls.png)

*`cache_misses` on a 1.4: the main thread's flame graph and call tree. `ComputeLayout` costs 2.19 ms/frame inclusive,
2.18 ms of it in its own instructions (41.4% of samples), with `main.cpp:102` its top line (60% of its samples);
`UpdateColours` follows at 0.64 ms/frame.*

**Call tree:** the same samples as a table, outermost first, with inclusive and self time in ms/frame, share of the
thread, and the **top line**: the source line where the function's samples were most often, either executing or
calling out. The heaviest path is expanded automatically; clicking a function expands or collapses it, clicking a line
opens it in the editor. Read it top-down, following the largest inclusive time until a function's self time accounts
for most of its inclusive time: that function holds the cost, and the path above it shows how the frame reaches it.

![The profile view's tables](images/profile_view_tables.png)

*`cache_misses` on a 1.4: slowest frames, spans and GPU waits per frame with `DCU_LINES_IN` and `L2_LINES_IN` columns,
GPU passes, and functions by self time with the same counter columns (or per-function counters from the CPU samples
with `--counters`).*

**Tables** (each shown when the capture contains its data):

| Table | Columns | Use |
|---|---|---|
| Slowest frames | frame, time, GPU time, timestamp | click to zoom the timeline to the frame |
| Spans (per frame) | calls, inclusive, self, longest; with `--counters` and `XODK_PROFILE_COUNTER_SCOPE`, the two counter columns | self time excludes child spans; the largest self times are where the frame goes; the counter columns put a span's deltas on it |
| GPU waits (per frame) | count, total, longest | CPU blocked on the GPU: `swap` (vertical blank or a free back buffer), `push buffer room`, `staging room` |
| GPU passes | average, longest | GPU time per timed pass |
| Draw calls | CPU cost breakdown per draw, elements per draw, client arrays staged per frame | where a draw's CPU time goes |
| State groups sent | % of draws sending each group | groups sent by most draws indicate state thrashing between batches |
| Draw calls by span | draws per frame, µs per draw | which subsystem issues many or expensive draws |
| Draw calls by call site | call site, draws per frame, CPU per frame, µs per draw, state groups sent | the line issuing the draws |
| Captured frame, most expensive draws (GPU) | GPU time, pixels written, CPU time, span, call site | per-draw GPU cost and overdraw (**GPU frame capture**) |
| GPU time by call site | draws, GPU time, pixels written | the lines responsible for fill cost |
| CPU: title source lines (inclusive) | line, thread, ms/frame, % of thread | each sample counted at the innermost line of title code on its stack: the lines to change |
| CPU: hottest source lines (self) | line, thread, ms/frame, % of thread | where execution was, in any code |
| CPU: functions by self / inclusive time | function, share of samples; with `--samples --counters`, self and inclusive counter columns | hot functions, and the functions whose callees are hot |
| CPU: functions by <first counter> (self) | function, both counters | the functions carrying the most of the first counted event (for example cache line fills); sorted by it |
| CPU by span | samples, top functions | which code each span's time goes to |
| Disassemble a function | function, self samples, share | click a function to open the disassembly panel below the tables |
| Log | time, text | every debug line in the capture (title and console kernel/extension lines); click to jump, filtered by search |
| File I/O | time, opens, reads, KB read, writes, seeks, per path | file activity per path |
| Slowest file calls, File I/O by call site | per-call time and call site; calls, time and bytes per call site, with callers | the line issuing the I/O |
| Memory (high-water marks) | min free memory, peak heap, peak GPU heap, peak staging and push buffer per frame | memory pressure over the capture |
| Outstanding allocations | call site, count, size, frame range, callers (**Allocations**) | blocks allocated during the capture and not freed by its end |
| Resources, largest resources | count and size per kind; size, shape, format, mip levels, creation site | every texture, buffer, render target and display list |
| Counters | lowest, highest, last | counter ranges |

Clicking any `function (file:line)` cell opens that line in the editor. **Search** dims timeline and flame-graph
elements that do not match and filters table rows: a span name, a function, a file name.

**Compare with…** loads a second capture and adds a table at the top with each metric in both captures (`before`, the
open capture, and `after`, the one picked) and the difference; increases in time or memory are red, decreases green.
Its rows include hardware counters per frame and by span (when counted), CPU self samples per frame, resources by kind
and outstanding allocations by site, and turning on **Flame diff** colours the flame graph by the change in self
samples a frame from before to after (red: more in the after capture, blue: fewer), with the delta in the tooltip.

![Comparison with hardware counters and a differential flame graph](images/profile_view_compare.png)

*`cache_misses` before and after **Packed layout**: the comparison table names its captures `before` and `after`,
**Flame diff** on the flame graph, and the table with
the new `hardware counters (per frame)` and `hardware counters by span (per frame)` rows (`layout DCU_LINES_IN` 33 365
to 8 477, `L2_LINES_IN` 33 961 to 2 637), `CPU self samples (per frame)`, memory, and resources.*

![Frame replay](images/profile_view_frame_steps.png)

*Frame replay of `showcase/neon_alley` on a 1.4: draw 28 of the 36 in the frame, with its details.*

**Frame replay** (**Frame replay** option, `--pictures`): a downscaled image of the render target after each draw of
one frame, navigated with the slider or `[` and `]`, next to the draw's render target, span, call site, CPU time,
element count, state groups sent and client-array bytes staged. Off-screen passes (shadow maps, reflections, glow
targets) appear at their own resolution; depth targets are shown in greyscale.

## Analysis workflow

Work top-down: whether the frame is over budget, which processor is the bottleneck, which subsystem, then which line.

**1. Frame budget.** Check the header's average and maximum frame time and the frame row's colours against 16.7 ms
(60 fps). Isolated red frames among green ones are outliers (step 4); a run of yellow frames is a sustained cost.

**2. Bottleneck.** Press N to go to the slowest frame and inspect the main thread:

| Main thread | Meaning | Next |
|---|---|---|
| long `swap` wait, frame on budget | headroom | nothing to fix; the headroom is available for effects |
| long `swap` wait, frame over budget | CPU idle while the GPU finishes: GPU-bound | GPU passes, **GPU frame capture** (most expensive draws, overdraw), **Frame replay** |
| `push buffer room` or `staging room` waits | CPU submits faster than the GPU consumes, or the staging ring is too small | as above; for staging, a larger ring (`XODK_GL_STAGING_BYTES`) or vertex buffer objects |
| spans fill the frame with little or no wait | CPU-bound | span self times, flame graph, call tree, draw call tables |

**3. Subsystem and line.**

| Observation | Meaning | Action |
|---|---|---|
| one span's self time dominates the frame | that subsystem is the cost | add nested spans to split it, then **CPU samples** |
| title functions dominate the flame graph or the call tree's inclusive times | hot code | follow the call tree to the function whose self time ≈ its inclusive time; **CPU: title source lines** gives the line |
| `glVertex*` and `AddVertex` in the CPU tables | immediate-mode submission | vertex buffer objects or display lists ([`PERFORMANCE.md`](../PERFORMANCE.md) section 5) |
| many draws at ≥ 30 µs each; blend, combiners or texture stages sent by most draws | state thrashing between batches | sort by material: set each state once, then draw all its batches |
| counter `combiner set-ups built a frame` high, with few distinct shaders | the set-ups' keys differ, often by texture base format (opaque DXT1 against DXT5) | one base format across the title's textures ([`PERFORMANCE.md`](../PERFORMANCE.md) section 7) |
| client arrays staged every frame | per-draw copies of client arrays | vertex buffer objects for static geometry |
| overdraw above 3x, or single draws writing millions of pixels | fill-rate bound | front-to-back opaque geometry, 16-bit colour, smaller effect targets, merged full-screen passes |
| an expensive GPU draw writing few pixels | texture bandwidth or vertex program cost | compressed, mipmapped textures; a shorter vertex program |
| `(kernel, passive or APC)`, `(kernel, dispatch)`, `(kernel, above dispatch)` or `(kernel)` high in the CPU tables | time in the kernel: calls for the thread, DPCs or interrupt routines | `cpu.levels` gives the split; the interrupts/DPCs row and its callers in the flame graph |
| `audio: SDL mix` taking several ms/frame on the audio thread | software mixing or decoding on the CPU | lookup tables instead of per-sample libm calls; APU voices ([`audio.md`](audio.md)) |
| file calls during gameplay: many small reads, seeks | blocking I/O on the main thread | load before gameplay, read in large blocks, store archive entries uncompressed |
| free memory falling or heap rising over the capture | a leak | **Allocations**: outstanding allocations by call site |
| large RGBA8 textures in the resource inventory | uncompressed textures | DXT via `XODK_TEXTURES` ([`PERFORMANCE.md`](../PERFORMANCE.md) section 6) |
| frame replay: a draw that changes nothing visible | overdrawn or off-screen geometry | culling, front-to-back ordering |
| frame replay: the draw where the image goes wrong | wrong state or texture on that draw | the draw's details: state groups sent, call site |

**4. Outliers.** Click a slow frame in **Slowest frames** to zoom to it, and compare its spans, waits and file calls with
those of a normal frame. Whatever only the slow frame contains is the cause: a load, the first use of a texture, a
controller being enumerated.

**5. Verify.** Change one thing, capture again under the same conditions (same scene, moving objects frozen where the
title allows) and **Compare with…** the previous capture.

## Capture options

`bin/xodk profile capture HOST --symbols build/bin/main.exe` (HOST: the debugger as `HOST[:PORT]`, or `XODK_CONSOLE`
from `local.mk`) starts recording in the running title, waits, reads the recording through the debugger and writes the
`.xprof` file. With `oxos_gdb` 1.2.3 or later the title's memory is read while it runs (`OXOS-MEM?`, the request words
written with `OXOS-MEMW`), so the console is not stopped; an older debugger stops the title for about two seconds at the
end.

| Option (VS Code) | Records | Overhead while recording |
|---|---|---|
| none (always) | frames, spans, GPU waits, GPU passes, counters, memory high-water marks, memory snapshots (first frame and each `Snapshot`: system free/total, title image, C heap used/free/largest and free-block histogram, GPU heap use/largest/histogram, profiler memory), the resource inventory at the end with texture creation sites, file calls with call stacks and positions, blocking waits (sleeps, contended locks, object waits, thread joins) with call stacks, allocations/frees/bytes a frame; the thread table from the debugger (`oxos_gdb` 1.2.3 on); kernel and extension log lines (`logtimes=1`); the kernel's memory line (`memory=1`) | about 0.7 µs per span; a 500-byte stack copy per file call and per wait that blocks; two atomics per heap allocation or free while recording; a heap walk per snapshot (at the first frame and each snapshot request) |
| thread switches (automatic) | with `oxos_gdb` 1.2.3 on a kernel with the switch hook (`switch=1`): per-thread run lanes, each span split into running and not running, CPU time by thread, preemptions and ready time in the report's `switches`; with `--counters`, counter snapshots in the records so other threads' counts are subtracted from preempted `XODK_PROFILE_COUNTER_SCOPE` spans | 80–82 cycles a switch plain, 209–246 with counter snapshots, measured by OXOS on a console |
| `--draws` (**Draw calls**) | per-draw CPU cost breakdown, state groups sent, client-array bytes staged, call site | about 1.7 µs per draw |
| `--frame [N\|after-trigger]` (**GPU frame capture**) | per-draw GPU time and pixels written for one frame, overdraw: the next frame (N=1), the Nth frame from now, or with `--trigger-frame-ms` the frame after the trigger's slow frame; `--frame-draws N` sets how many draws it measures (1 to 8191, default 8191; the GPU report buffer is 16 bytes a slot, 132 KB) | that frame only |
| `--pictures` (**Frame replay**) | the render target after each draw of one frame | that frame stalls on the GPU after every draw |
| `--samples [HZ]` (**CPU samples**) | sampled call stacks, 1000 Hz by default: call tree, flame graph, source lines | 1–3% of CPU, more for deep stacks |
| `--sample-idle` | with `--samples`, sampler mode `all`: every 1 ms tick, idle included, giving one sampled run lane per thread as the fallback when the debugger has no exact switch records | the same sampler cost |
| `--counters PRESET\|EVENT,EVENT` | two Pentium III hardware counters into the samples, every frame (`FRAME_COUNTERS`) and every `XODK_PROFILE_COUNTER_SCOPE` span (`SCOPE_COUNTERS`), for the report's `cpu.counters`; `bin/xodk profile counters` lists the events and presets (`cache`, `branches`, `ipc`, `stalls`, `float`, `bus`) | the counters are read with `rdpmc` at each frame end and around each counter scope: 260 cycles (0.35 µs) more a span on a 1.4 (measured in `tests/profile`'s probe), so counter scopes are opt-in |
| `--kernel-symbols FILE` | names kernel functions in CPU samples from the console's `oxoskrnl.elf` (checked against `kernel=` in the debugger's status line; on a mismatch it warns and keeps the kernel level labels without names); or set `XODK_KERNEL_SYMBOLS` in the environment or `local.mk` (VS Code: `xodk.kernelSymbols`) | none |
| always | the title's debug output lines (`printf`, `OutputDebugStringA`, `xodk::debug::output::Print`) into a 64 KB text ring: the view's Log row and Log table | a copy per line and one event |
| `--allocations` (**Allocations**) | every heap allocation (`new`, `malloc`) with a stack copy; outstanding allocations by call site; an allocation call-site table with counts, bytes, frees, freed bytes and one kept stack per site (`allocations.churn.bySite`) | a 500-byte stack copy per allocation, a spin lock per allocation and free, 4 MB of heap for tracking records and the call-site table |
| `--seconds N` | capture length (default 5) | |
| `--budget-ms MS` | the frame budget to judge frames against (default: the display's frame period from the title's refresh rate) | |
| `--stream` | follow the event ring while the title runs, so a capture can be longer than the ring; a stretch the host could not fetch in time is recorded as `gaps`; with `--draws` and a high event rate, draws are recorded in every Nth frame (`drawFrameInterval`) chosen from the first second's rate | |
| `--from-ring` | read what the event ring already holds without starting a recording (a frozen rolling buffer); resources are present only if the title stopped recording with the ring intact (a trigger freeze) | |
| `--trigger-frame-ms MS` (**rolling buffer**) | wait for a frame longer than MS milliseconds, record `--after-frames N` more (default 2), then recording freezes by itself with the ring holding the slow frame and what came before; `--timeout S` bounds the wait (default 30) | |
| `--out FILE` | output file (default `profile-DATE-TIME.xprof`) | |

Other commands:

```sh
bin/xodk profile report FILE [--json]          # text report, or JSON
bin/xodk profile compare BEFORE AFTER [--json] # metric-by-metric comparison of two captures
bin/xodk profile check FILE [--max-frame-ms MS] [--p99-ms MS] [--max-over-budget N] [--span NAME=MS] [--counter NAME=VALUE]
                                               # pass/fail against limits: prints failed limits as JSON, exit 1 on failure
bin/xodk profile export FILE --format chrome|speedscope|folded [--out FILE]   # Chrome/Perfetto trace, speedscope or folded stacks
bin/xodk profile disassemble FILE --function NAME [--symbols main.exe] [--json]   # disassembly with samples and counter deltas (1 ms: statistical)
bin/xodk profile pictures FILE FOLDER          # export a frame replay as PNG files with an index
bin/xodk profile live HOST --symbols build/bin/main.exe --json-lines   # follow frames and span totals while it runs
```

`profile check` prints `[]` when every limit passes; otherwise it prints the failed limits as JSON and exits 1
(`--span NAME=MS` compares a span's inclusive milliseconds a frame, `--counter NAME=VALUE` a counter's last value).
`profile export --format chrome` writes spans, waits, counters and marks; `speedscope` and `folded` write CPU stacks
and need a capture with `--samples`. `profile disassemble` takes a function name as the CPU tables show it, including an
inlined function (disassembled within its containing symbol).

**Live view** (`xodk profile live`, `oxos_gdb` 1.2.3 or later, or VS Code's **Profile Live**): follows the title without
stopping it, about 20 reads a second: one JSON line per frame summary (`frame`, `milliseconds`, `waitMilliseconds`,
`gpuMilliseconds`, `draws`, `freeMemory`, `flags`) and once a second the spans that ended in that second
(`{"type":"spans","second":N,"spans":{name: milliseconds}}`). It starts recording if the title is not recording and
stops it at the end only if it started it. VS Code's live panel draws a rolling frame graph with the budget line; its
**Pause and capture** button stops the live stream and runs `xodk profile capture --from-ring`, opening what the ring
holds in the profile view.

Keep captures short and focused on the problem: about 5 seconds. With `--draws`, long captures overflow the 2 MB event
ring (`--ring-bytes`) and the oldest events are lost.

**Source attribution.** Reports name code as `function (file:line)`, using the DWARF line tables in `main.exe`, with
inlined functions resolved. Files in the title's folder are shown relative to it; other files by name. A cost is
attributed to the innermost frame in title code, skipping the C and C++ runtime, the allocator and the file layer;
without one, to the innermost SDK frame. A draw's call site is the line that called the GL entry point (`glDrawElements`,
`glBegin`, …); if that line is inside a title helper function, the helper's callers are the next place to look. The
`main.exe` used must match the build running on the console.

## JSON report

`bin/xodk profile report FILE --json` produces everything the view shows as a single JSON object with the same
figures. The agents' guide ([`CLAUDE.md`](../CLAUDE.md), "Profiling autonomously") gives the full procedure: which
options to capture with, the order in which to read the keys, thresholds, verification and pitfalls.

| Key | Content | Use |
|---|---|---|
| `frames` | `count`, `averageMilliseconds`, `longestMilliseconds`, `budgetMs`, `p50Milliseconds`, `p90Milliseconds`, `p95Milliseconds`, `p99Milliseconds`, `overBudget` (frames over the budget by more than 3%, the view's green threshold), `longestOverBudgetRun`, `histogram` (frames per 1 ms bucket, index = bucket start), `blanks` (frames by the vertical blanks they spanned, index = count; empty without `VBLANK` events), `slowest` (frame, milliseconds, at) | frame budget, outliers and runs over budget (`xodk profile report --budget-ms MS` overrides the capture's budget) |
| `waits` | per wait: `calls`, `milliseconds`, `longest` over the capture | divided by `frames.count`: a long `swap` wait with on-budget frames is headroom; with over-budget frames, GPU-bound |
| `gpu` | `averageMilliseconds`, `passes` by name | GPU share of the frame (titles that time passes) |
| `spans` | per span: `calls`, `milliseconds`, `selfMilliseconds`, `longest`, `value` (sum of `Scope::SetValue`), largest self time first | cost by subsystem |
| `cpu.callTree` | main-thread call tree: `function`, `totalMilliseconds` and `selfMilliseconds` per frame, `share`, `lines` (ms/frame per line), `children` | descend the largest `totalMilliseconds` to the node whose self time ≈ its total |
| `cpu.titleLines`, `cpu.hottestLines` | per-thread title source lines (inclusive) and hottest lines (self): `line`, `thread`, `milliseconds` per frame, `share` of the thread | the first entries are the lines to change |
| `cpu.self`, `cpu.total`, `cpu.bySpan`, `cpu.threads` | functions by self and inclusive share, top functions per span, samples per thread (by `NameThread` name when given) | hot functions and their threads |
| `cpu.counters` | `--counters`: `events`, `totals`, `seconds`, `perSecond`, `rates` (the other event per 1,000 instructions when `INST_RETIRED` is one of the pair, else counts per millisecond), `functions` (self and total counts from the samples' deltas), `frames` (`average` and `highest` per frame from `FRAME_COUNTERS`) and `spans` (totals and averages from `SCOPE_COUNTERS`; with switch records carrying counter snapshots, the other threads' counts during preemptions are subtracted and `spanPreemptionsSubtracted` gives how many spans were adjusted) | cache misses, branch mispredictions, instructions per cycle and stalls |
| `audio` | per-frame audio COUNTER events: `voicesInUse` (min, max, average, last), `voicesTotal`, `streamBufferedMilliseconds` (min, max, average, last), `dryMarks` and, when the hardware DSP exposes its idle polls, `dspLoadPermille` (min, max, average, last) | voices against the 256 hardware voices, how far ahead the SDL stream is, underruns, DSP load |
| `memoryMap` | latest memory snapshot: `blocks` (the pie slices), `totalBytes`, `freeBytes`, `kernelAndExtensionsBytes`, title image, heap used/free/largest/free blocks, GPU heap used/reserved/largest/allocations/regions, `profilerBytes`, `resourcesByKind`, `fragmentation.heap` and `fragmentation.gpu` (8-bucket histogram, largest free block, free block count), `oxos` from `OXOS-MEMORY?` when present, and `change` (first to latest snapshot deltas of the details and blocks) | what fills the 64 MB and what grew over the capture; with `memory=1` OXOS's kernel, extensions and rest-of-memory blocks, without it one computed `kernel and extensions` block |
| `snapshotDiff` | with two or more resource snapshots in one capture: `fromAt`, `toAt` and `resources` (`added`, `removed`, `grown` with kind, GL name and bytes, plus `addedBytes`, `removedBytes`, `grownBytes`) | resources added, removed or grown between snapshots |
| `allocations.churn` | allocations, frees and bytes per frame from the `COUNT` events, and with `--allocations` `bySite` (call site, allocations, bytes, frees, freed bytes, stack) | allocation churn per frame and the call sites that allocate and free |
| `files` (details) | per path: `device` (disc, hard disk, cache), read/write milliseconds, `readBytesPerSecond`, `writeBytesPerSecond`, `seekDistanceBytes`, `largestSeekBytes`; per call `offset` and `seekDistanceBytes`; `byDevice` totals | throughput, seek distances and which device the I/O went to |
| `blocks` | blocking waits: `count`, `milliseconds`, `longest`, `byKind`, `bySite` (with `stack`), `byObject` (kind and address) and `byThread` | sleeps, contended locks, object waits and thread joins, with the line that made them |
| `threadsTable` | with the debugger's thread list: per thread `thread`, `name`, `state`, `priority`, `switches`, `kernelMilliseconds` over the capture | which threads exist, their state and kernel time |
| `switches` | with the thread switch records: `count`, `cpu` (per thread `milliseconds` and `share` of the capture window), `preemptions` (who took over from whom: `from`, `to`, `count`, `milliseconds`), `ready` (time each thread spent ready but not running) | exact CPU time by thread, preemptions and waiting for the processor |
| `cpu.levels` | samples and share per level: title passive, title dispatch or above, kernel passive or APC, kernel dispatch, kernel above dispatch, OXOS extension | interrupt and DPC time against time in the title |
| `threadNames` | the title's `NameThread` names by thread id (8 hex digits), when it gave any | which thread a track is |
| `draws` | `perFrame`, `averageMicroseconds`, `parts`, `groupsSent`, `stagedKilobytesPerFrame`, `bySpan`, `bySite` (`site`, `draws` per frame, `microsecondsPerFrame`, `sent`) | per-draw CPU cost, state thrashing, issuing lines |
| `capturedFrame` | `gpuMilliseconds`, `overdraw`, `costliest` (GPU ms, pixels, `site`), `bySite`, `inOrder` | per-draw GPU cost and its lines |
| `memory`, `resources`, `counters` | high-water marks; resources `byKind` and `largest` (with `madeAt`, the creation site); counter ranges | memory pressure and its largest consumers |
| `allocations` | `made`, `perFrame`, `outstanding`, `outstandingBytes`, `untracked`, `bySite` (`site`, `count`, `bytes`, `firstFrame`, `lastFrame`, `stack`) | outstanding allocations by call site (`--allocations`) |
| `files` | `byPath` (time, opens, reads, bytes, seeks), `slowest` (with `from`, the call site), `bySite` (`site`, `calls`, `milliseconds`, `bytes`, `stack`) | file I/O and its call sites |
| `pictures` | draws with a frame-replay image, in order | `xodk profile pictures` exports them |
| `overwritten` | events lost to ring overflow | shorten the capture or enlarge the ring |
| `gaps` | stretches of event sequence numbers a streaming capture could not fetch before the ring overwrote them (`[fromSequence, toSequence]`, inclusive); not an error | fewer draws recorded per frame, or a larger ring |

`bin/xodk profile compare BEFORE AFTER --json` returns rows of `section`, `name`, `a`, `b` and `unit`, where `a` is
BEFORE and `b` is AFTER; check the metric a change targeted, and that frame times did not regress, before reporting a
gain.

## Noise, pitfalls and capture errors

- **Noise:** differences under 5% are run-to-run noise; take two more captures before claiming a change. Code and
  data layout alone move copy-bound timings by up to 20% between builds: compare builds in interleaved runs (A, B, A,
  B) and judge the parts the change touches. Compare only captures taken with the same options (overheads differ:
  `--draws` about 1.7 µs a draw, `--samples` about 2% of CPU, `--allocations` a 512-byte stack copy and a lock per
  allocation and free plus 4 MB of heap, blocking waits a stack copy each, two atomics per heap allocation and free
  while recording, and a snapshot's heap walk).
- **Outliers and overflow:** `overwritten` above 0 means the event ring wrapped: shorten the capture or pass
  `--ring-bytes`; `gaps` names stretches a streaming capture could not fetch in time. A long frame at the very end
  belongs to the capture (the end of recording and its reads).
- **Sampling:** at 1 ms the frames are statistical; check `(deeper than the sample)` counts before ranking inclusive
  time. Without `--sample-depth`, the host watches the first second and restarts the sampler at 32 KB (then 64 KB) when
  more than 5% of samples had their scan cut; an explicit `--sample-depth KB` sets the starting depth (up to 64 KB).
  Kernel time appears under the level frames `(kernel, passive or APC)`, `(kernel, dispatch)`, `(kernel, above
  dispatch)` and `(kernel)`, with `--kernel-symbols` naming kernel functions under them.
- **Blocking waits** only record a contended lock, a sleep or a wait that blocks; a zero-timeout poll writes nothing.

| Message | Cause and fix |
|---|---|
| `no profiler state at ... (the symbols are not the running title's)` | `main.exe`/`--symbols` does not match the running build (profile directly after `make run`) |
| no `xodk_profile_state` in `main.exe` | the symbols are from a title built before the profiler; rebuild with XODK |
| `the title has not recorded: it ends no frames through XODK (SDL_GL_SwapWindow, the canvas, SDL's renderer) or xodk::profile::EndFrame` | the title never presented a frame through the SDK or calls `profile::EndFrame()` itself |
| `the ring holds no events: the title ended no frame while recording` | recording started, but no frame ended before the read stopped (a stalled title, or a custom presenter without `EndFrame`) |
| `the title was built with an XODK whose profiler does not record allocations` / `has no rolling-buffer trigger` / `has no frame summary ring: rebuild it` | the title's recorder state block is older than the option needs; rebuild with the current XODK |
| `--from-ring cannot be used with --stream, --trigger-frame-ms or --samples` / `--from-ring cannot be used with --counters` / `--stream and --trigger-frame-ms cannot be used together` | conflicting capture options |
| `... does not sample (...)` or `oxos_gdb 1.2.3 or later is required for CPU samples` | the debugger has no `OXOS-SAMPLE` or is older; update OXOS/oxos_gdb (`xodk doctor` says which) |
| `no usable hardware counters on this machine (OXOS-FEATURES reports pmc=0)` / `oxos_gdb 1.2.3 or later is required for hardware counters` / `OXOS-PMC error` | xemu or a console whose counters do not work, or an older debugger, or `OXOS-PMC` was off; `xodk profile counters` lists events |
| `no frame longer than N ms ended within T s` | the trigger timeout passed without a frame over the threshold, or the title stopped recording |
| `thread switches were not started (...)` | the debugger or kernel has no switch hook (`switch=1`) or its ring could not be allocated; the capture goes on without exact lanes |
| `could not read the thread list` / `could not read the kernel's memory figures` | the debugger has no `OXOS-THREADS?`/`OXOS-MEMORY?` or the query failed; those optional tables are left out |
| `kernel symbols from FILE (kernel X)...` mismatch warning | the `oxoskrnl.elf` version differs from the console's `kernel=`; kernel samples keep their level frames |
| `the debugger at HOST:PORT does not answer ...` | wrong address, debugger off, or an old OXOS; update OXOS/oxos_gdb (`xodk doctor`) |

**What each graphics API records today:**

| API | Frames and waits | Spans and GPU passes | Draw records | Notes |
|---|---|---|---|---|
| OpenGL (through SDL) | yes | yes, with `gl::BeginPass` GPU passes, frame capture, replay pictures, draw records (`--draws`) | full per-draw parts, state groups, staging bytes, call site | the SDK's full profiler support |
| SDL renderer | frame ends and swap wait, counters, resources | frame boundary spans only | no (until `src/graphics/gpu/` records draws) | software surface presented through SDL |
| XODK UI and canvas | frame ends and waits, the `ui` span | canvas/UI spans | no | widgets on the canvas |
| video player (`xodk::media::video`) | frames and waits | `video: decode picture`, `video: sound`, `video: draw picture` spans | no | |
| a title writing the push buffer itself | only what the title records with `profile::Scope`/`Count`/`Mark`; it must call `profile::EndFrame()` once a frame | title's own | no | no SDK frame-end hook |

## Instrumenting title code

No instrumentation is required: the SDK records frames, waits, draws, memory, file I/O and audio itself, and CPU
sampling needs no code changes. Spans naming the title's own subsystems make the timeline and tables far easier to
read. API: `<xodk/profile/profile.hpp>` (included by `<xodk.hpp>`; C: `<xodk/profile/profile.h>`).

```cpp
#include <xodk.hpp>

namespace profile = xodk::profile;

void RunFrame()
{
    {
        XODK_PROFILE_SCOPE("simulate");        // span on this thread's track until the end of the block
        Simulate();
    }
    {
        XODK_PROFILE_SCOPE("draw world");      // draws issued inside are attributed to "draw world"
        DrawWorld();
    }
    profile::Count("enemies", enemies.size());  // counter: a graph below the timeline
    if (player.hit)
        profile::Mark("hit", player.health);    // event marker on the thread's track
    SDL_GL_SwapWindow(window);                  // the SDK ends the frame and records the swap wait
}
```

- Place spans around subsystems (simulation, each render pass, audio, AI) and around loads, not around individual
  primitives. A span name is a string literal, or a run-time string interned once with `profile::KeepName(text)` (up to
  1,024 names of 64 bytes, kept for the title's lifetime). `Scope::SetValue(number)` or `EndScope(name, number)` attaches
  a number to a span (items processed, bytes loaded): summed per span name in the report and the span table, shown in the
  timeline's tooltip.
- `XODK_PROFILE_COUNTER_SCOPE("name")` is a span that also records the hardware counters' deltas while `--counters`
  is on (`SCOPE_COUNTERS`): it costs 260 cycles more a span on a 1.4, so it is opt-in per span; `XODK_PROFILE_SCOPE`
  spans record no per-span counters. `--counters` also records `FRAME_COUNTERS` at every frame end automatically.
- `profile::NameThread("ai worker")` names the calling thread (C: `xodk_profile_name_thread`): the timeline track, CPU
  samples, report and view show it instead of a thread id. Up to 27 bytes, 32 threads; works whether or not a recording
  runs. The SDK names its own threads: `main`, SDL's (`SDLAudioP1`, `SDLasyncio0`, ...) and lwIP's (`tcpip`).
- Recording is off by default; an inactive span costs one flag test (4 cycles). `profile::Start()` and
  `profile::Stop()` record from within the title (a loading sequence, for example); `profile::Snapshot()` takes a
  resource inventory at a chosen moment.
- OpenGL's swap and the canvas's and SDL renderer's present end the frame; a title that presents frames another way
  calls `profile::EndFrame()` once per frame.

## Reference

The capture file's layout is documented in [`profiling_format.md`](profiling_format.md).

**Recorded by the SDK** while recording:

| Event | Source |
|---|---|
| frame boundaries, free memory each frame, C heap in use once per second | OpenGL swap, canvas, SDL renderer |
| GPU heap use and regions, staging ring and push buffer bytes per frame | OpenGL swap |
| GPU heap or OpenGL out-of-memory (marks) | GPU heap, OpenGL |
| file open, read, write and seek, with path, bytes and call stack | the file layer, hence `fopen`, `<fstream>`, SDL streams and any library built on them |
| debug output lines, with their position in a 64 KB text ring | `printf`, `OutputDebugStringA`, `xodk::debug::output::Print` |
| SDL audio mixing (`audio: SDL mix`, including SDL_mixer), on the audio thread | SDL audio |
| video decode, audio and presentation spans (`video: decode picture`, `video: sound`, `video: draw picture`) and frames | `xodk::media::video` |
| XODK UI frame (`ui`, from `ui::BeginFrame` to the end of drawing) | XODK UI |
| swap wait (vertical blank and a free back buffer) | same as frame boundaries |
| vertical blank marks (their time) | the GPU's vertical blank handler, written as events at frame end |
| per-frame hardware counter deltas (`FRAME_COUNTERS`) | the recorder's `EndFrame`, while `--counters` is on |
| per-span hardware counter deltas (`SCOPE_COUNTERS`) | `XODK_PROFILE_COUNTER_SCOPE` spans, while `--counters` is on |
| push buffer waits | every GPU client |
| staging ring waits (client arrays staged faster than the GPU consumes them) | OpenGL draws |
| GPU time per frame and per pass | frame statistics (`<xodk/graphics/gl/frame_statistics.hpp>`, `gl::BeginPass`); a title that does not call `BeginPass` gets automatic passes at each render target change, named by the target's size and format (up to 32 names and 32 pass calls a frame) |
| the GL's internal passes as spans (`OpenGL: clear drawn as a quad`, `OpenGL: multisample resolve`, `OpenGL: glDrawPixels`) | OpenGL |
| blocking waits (`BLOCK_BEGIN`/`BLOCK_END`, with the blocked object, kind and call stack) | Win32 `Sleep`/`SleepEx`, `WaitForSingleObjectEx`/`WaitForMultipleObjectsEx`, contended `EnterCriticalSection`, the wait queue, C11 `mtx_lock`/`mtx_timedlock`/`thrd_join`, C++ `sleep_for` and `nanosleep` |
| allocation churn (`COUNT`: allocations, frees, allocated and freed bytes a frame) | the C heap's `malloc`/`free`/`realloc` wrappers, while recording |
| file positions (`FILE_OFFSET`) | the file layer, after each open, read, write and seek |
| memory snapshots (system image, heap and GPU heap, fragmentation, profiler memory) | the recorder's `EndFrame` at a recording's first frame and after each `Snapshot` request |
| audio figures (`COUNT`: voices in use and total, stream buffered ms, DSP load; `MARK`: `audio stream dry`) | the APU engine (voices and DSP), SDL audio (stream buffering and underruns) |

**Recorder:** a ring of 32-byte events in title memory, 2 MB by default (`profile::Settings::ringBytes`,
`--ring-bytes`), allocated when recording first starts. A span costs about 500 cycles while recording; events are
written with non-temporal stores to keep the title's working set in cache. The PC locates the ring through the symbols
in `main.exe` and reads it with debugger memory reads (through OXOS's memory service while the title runs with
`oxos_gdb` 1.2.3 or later, else with the console stopped). The state block also holds a frame summary ring (1,024
records of 64 bytes: end time, frame, event index, frame cycles, GPU wait cycles, GPU nanoseconds, draws, free memory
and an over-budget flag) for the live view, and `Settings::drawFrameInterval` records draws in every Nth frame.

**Draw calls** (`--draws`): every draw path (client arrays, buffer objects, display lists, `glBegin`/`glEnd`) records
its CPU time split into other state emission, vertex program and constants, texture stages, register combiners,
client-array staging, the draw's checks, the GPU claim and texture bindings, vertex setup and the push buffer block, with
the rest of the draw call (index writing and the passes' own words) as what none of them covers; the state groups sent; the client-array bytes staged; and the call site. A draw is attributed to
the innermost open span on its thread. When not recording, draws run the same code as without the profiler
(`tests/gl_draw_cost`).

**GPU frame capture** (`--frame`): the GPU counts the pixels each draw writes (those passing depth and stencil tests)
and timestamps the end of each draw. A draw's GPU time runs from the end of the previous draw, so it includes GPU idle
time waiting for the CPU, as with timer queries: a run of draws with the same small time indicates a CPU-starved GPU.
Draws inside the title's own occlusion queries, and draws beyond the 1 023rd, are not measured. xemu reports no GPU
times.

**Frame replay** (`--pictures`): taken in the frame after the GPU frame capture so its timings are unaffected. The GPU
is drained after each draw and the CPU samples every Nth pixel of the colour target into an image about 160 pixels
wide. Images use up to 8 MB (capped at a third of free memory), allocated at the start of recording and released at
its end: about 280 draws at 720p.

**Thread table and switches** (OXOS debugger `oxos_gdb` 1.2.3 on, and a kernel with the switch hook): the host
reads `OXOS-THREADS?` at the capture's start and end, and with `switch=1` starts `OXOS-SWITCH` and drains
`OXOS-SWITCHES?` on a reader thread while the title records. The switch hook is in OXOS's debug port; the flash kernel of
an older console has no `switch` key, and the host then captures without `switches`.

**CPU samples** (`--samples`, OXOS debugger `oxos_gdb` 1.2.3 or later): at each tick the debugger records the
instruction pointer, the top 16 stack words, and up to 160 further stack words that are return addresses into title
code or pointers into the stack (`--sample-words`, `--sample-scan`), without stopping the title. The PC unwinds each
sample with the unwind tables in `main.exe` (titles are built with them; they are stripped from the XBE). 96% of
`neon_alley`'s samples on a 1.4 unwind to the thread entry point; at 21 000 cycles per retained sample, sampling at
1000 Hz costs about 2% of CPU for a title idle a third of the time, about 3% for one that never idles. A stack that
cannot be fully unwound ends in `(deeper than the sample)`. The scan covers 16 KB of stack above esp by default;
`--sample-depth KB` sets the starting depth up to 64 KB, which titles with large stack frames need; without it the
host restarts the sampler at 32 KB (then 64 KB) after the first second when more than 5% of samples had the scan cut.
Quake3 port, main thread: with an oxos_gdb whose scan did not keep return addresses first, 87% of samples were
truncated; with return addresses first and a 32 KB scan, 14%, and inclusive time under the draw calls matched
`--draws` (7.4 against 7.1 ms/frame).
`--walk-report FILE` writes where and why each short walk stopped, and `--raw-samples FILE` the sampler's records.
Kernel time appears under `(kernel, passive or APC)`, `(kernel, dispatch)` or `(kernel, above dispatch)`; with
`--kernel-symbols` (the console's `oxoskrnl.elf`, its version checked against `kernel=`), each kernel sample's function is
named under its level frame. The idle thread is excluded.

**Allocations** (`--allocations`): the C heap's `malloc`, `free`, `calloc`, `realloc` and aligned variants (and with
them C++ `new` and `delete`) record each allocation made while recording, with a 488-byte stack copy, in a hash table of
up to 4 MB of records; freeing a block drops its record. The records remaining at the end are read before recording
stops. Allocations beyond the table's capacity are counted as untracked.

**File I/O:** paths keep their last 127 characters, up to 256 paths per recording; files opened before recording
started appear as "(a file opened before the recording)". Each call records a 488-byte stack copy in a 512 KB ring.

**Resources:** at the end of the capture (or at `profile::Snapshot()`): every texture with its creation site, buffer
object (and any CPU-side copy kept for indices or reads), renderbuffer and display list, the multisample buffers, the
staging ring and the framebuffers, with sizes, dimensions, mip levels and formats.

**What each option needs:**

| Capture option | Title | Console debugger | xemu |
|---|---|---|---|
| none (always) | XODK with the profiler: the symbol `xodk_profile_state` in `main.exe` (titles built with an XODK before the profiler have none) | any `oxos_gdb` that reads memory | yes; no GPU times |
| `--draws` | the same; records the SDK's OpenGL draws | the same | yes; OpenGL draws only |
| `--frame` | the same; GPU frame capture in the SDK's OpenGL | the same | yes: draws and pixels, no GPU times |
| `--pictures` | rebuilt with an XODK whose recorder state block is version 2 (frame pictures) or later | the same | yes |
| `--allocations` | rebuilt with an XODK whose recorder state block is version 3 (allocation records) or later; `xodk profile capture` refuses an older one and says so | the same | yes |
| `--samples` | the `main.exe` the SDK builds, with unwind and line tables | `oxos_gdb` 1.2.3 or later; it answers `OXOS-SAMPLE` and `OXOS-SAMPLES?` on UDP 2161; `xodk profile capture` names the version when the answer is missing | yes; CPU times are the host PC's, not the console's |
| `--kernel-symbols FILE` | the console's `oxoskrnl.elf` (every OXOS kernel ships it with function names) | `--samples` | yes |
| `--counters PRESET\|EVENT,EVENT` | rebuilt with an XODK whose recorder knows option bit 16 (`FRAME_COUNTERS`, `SCOPE_COUNTERS`, `XODK_PROFILE_COUNTER_SCOPE`); sample deltas and totals work on any title with the profiler | `oxos_gdb` 1.2.3 or later, `OXOS-FEATURES?` `pmc=1`, a console whose counters work | no: `pmc=0` in xemu |
| `--trigger-frame-ms MS` | rebuilt with an XODK whose recorder state block is version 6 or later (rolling-buffer trigger) | the same; `oxos_gdb` 1.2.3 or later polls the state without stopping (older debuggers are polled through gdb once a second, each poll stopping the title for a moment) | yes |
| `--stream` | rebuilt with an XODK whose state block is version 7 or later (the frame summary ring; version 8 for the draw frame interval with `--draws`) | `oxos_gdb` 1.2.3 or later (`OXOS-MEM?` reads while the title runs, at most 1,000 queries a second: about 43 events each) | yes |
| `live` (and VS Code's Profile Live) | rebuilt with an XODK whose state block is version 7 or later (the frame summary ring) | `oxos_gdb` 1.2.3 or later (`OXOS-MEM?`, about 20 reads a second) | yes |
| reading the capture's end without stopping | the same | `oxos_gdb` 1.2.3 or later (`mem=2` writes the request word over UDP; `mem=1` keeps a gdb stop for it) | yes |
| `--sample-depth KB` | the same | `oxos_gdb` 1.2.3 or later with the scan's `depth=`; first builds of 1.2.3 without it fall back to stack words only. Without an explicit depth the host watches the first second: when more than 5% of samples have the scan-cut flag it restarts the sampler at 32 KB, then 64 KB if still cut | yes |
| thread table (automatic) | the same | `oxos_gdb` 1.2.3 or later (`OXOS-FEATURES?` `threads=1`) | with a debugger that has it |
| thread switches (automatic) | the same | `oxos_gdb` 1.2.3 or later on a kernel with the switch hook (`OXOS-FEATURES?` `switch=1`); without it the capture has no `switches` | only with a kernel/debugger that has `switch=1` |
| memory map, churn, audio (automatic) | rebuilt with an XODK whose recorder state block is version 9 or later (memory snapshots, allocation call sites) | the same; `memory=1` (`oxos_gdb` 1.2.3) adds the kernel's memory breakdown, without it the map has one computed `kernel and extensions` block | yes (the audio counts come from the title's APU/SDL use) |
| console log lines (automatic) | the same | `logtimes=1` (`oxos_gdb` 1.2.3) for kernel and extension lines from `OXOS-LOGTIMES?`/`OXOS-LOG?` | with a debugger that has `logtimes=1` |

`--ring-bytes`, `--keep-recording`, `--symbols`, `--out`, `--seconds`, `--sample-words`, `--sample-scan`,
`--walk-report` and `--raw-samples` change what is read or where it is written, not what the console or the title needs.
`xodk profile capture --samples` asks `OXOS-FEATURES?` (oxos_gdb 1.2.3) for the debugger's features; an older debugger
that does not answer it is probed with `OXOS-SAMPLE info`, and the host names the `oxos_gdb` version a missing feature
requires.

**Limits:**

- The recorder is read through OXOS's debugger extension (`oxos_gdb`); without it, use the frame statistics' log lines.
- Per-pass GPU times come from frame statistics; a title that times no passes shows only the GPU frame time.
