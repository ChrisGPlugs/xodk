# Profiling a title

The profiler records a running title through the console debugger and answers three questions:

1. **Is the frame within budget?** The frame budget is the time one frame has before the display shows it: 16.7 ms at
   60 fps (or 33.3 ms at 30 fps). A frame that takes longer misses its vertical blank, so the title drops to the next
   refresh; the report's verdict says how often that happens and by how much.
2. **What costs the time?** Frame time is wall-clock time from one frame start to the next. It is spent on hardware
   or software work, or waiting for something to finish — whether that is the GPU, a file read, a lock, a device, or
   any other work or blocking call in the frame. The profiler attributes the time to what is busy or blocked and to
   the title code that asked for it. Knowing the source tells you which changes can help: speeding up work that is
   not on the critical path or not the limit moves nothing.
3. **Which title source line causes it?** Each finding ends at a call site, `function (file:line)`, and a fix. That
   turns the measurement into a line you can edit.

The profiler works on a console and in xemu, but xemu runs on the host PC: its timings are not console timings, and
its captures report counts, bytes, pixels and static facts only. Judge speed on a console.

## Five-minute quick start

`bin/xodk` is the SDK tool, in the `xodk/` folder of the SDK zip (it does not exist inside a title folder). In a
title folder, `make profile` calls it for you; from the SDK folder, run `bin/xodk` directly.

1. **Check the console.** From the SDK folder: `bin/xodk doctor`. Every line should say `ok`.
2. **Start the title.** In the title folder: `make run` (or start it from XODK Dash). Leave it running.
3. **Capture five seconds.** In the title folder: `make profile` (the `quick` preset: 5 seconds, writes
   `build/profiles/before.xprof` and prints its report). Without make:
   `bin/xodk profile capture HOST --for quick --out build/profiles/before.xprof --symbols PATH/TO/build/bin/main.exe`.
   `HOST` is the console debugger; `--symbols` is the running title's `main.exe`.
4. **Read the first lines.** `bin/xodk profile report build/profiles/before.xprof` (or `make profile` prints it).
   The verdict says whether frames miss the budget and names the main limit it can infer; trust says whether the
   capture is complete; the first finding gives the milliseconds a frame it costs, its call site and its fix.
5. **Open the capture in VS Code** for the timeline, tables, flame graph and summary panel. To let the tool pick the
   follow-up capture, run `bin/xodk profile auto HOST --symbols PATH/TO/build/bin/main.exe --summary`.

If the frame meets its budget and you still need detail, use the preset for the question you are asking (table
below); a capture records only the data its options ask for.

## Presets for `profile capture` and `profile auto`

Pass `--for NAME` to `profile capture` (or `profile auto` for the first capture). Explicit options override the
preset. Each preset records the always-on data (frames, spans, GPU waits and passes, memory and file I/O counters) plus
the rows shown here:

| Preset | Seconds | Also records | Use when |
|---|---|---|---|
| `quick` | 5 | nothing extra | First look: is the frame over budget, and what is the first limit it points to? |
| `cpu` | 5 | CPU samples (call stacks, call tree, source lines) | You need the hot function or source line, or a worker thread's CPU use. |
| `draws` | 2 | Per-draw CPU cost, state sent, call sites, NV2A pipeline facts and CPU samples | The CPU is busy and you suspect draw count or state changes. |
| `gpu` | 3 | One frame captured draw by draw (GPU time and pixels per draw) and draw records | The GPU is the limit, or you need overdraw and per-draw GPU cost. |
| `memory` | 8 | Allocation call sites and outstanding allocations | Memory grows, leaks, fragments or is used by unexpected resources. |
| `hitch` | up to 30 wait | Waits for a frame over 25 ms, then records it with CPU samples | A rare stutter or a slow frame that a short capture may miss. |
| `counters` | 5 | Pentium III hardware counters (`cache`, or pass `--counters PRESET`) and CPU samples | You need cache misses, branch mispredictions, stalls or float assists. |

## Root causing common issues

| Issue and visible symptom | Preset | Feature page | Sample |
|---|---|---|---|
| Frame time above budget (under 60 fps) | `--for quick` | [frame_time](features/frame_time.md) | [file_stalls](../../samples/perf_profiler/file_stalls/README.md) |
| One span or subsystem takes most of the frame | `--for quick` | [spans](features/spans.md) | [cpu_hot_function](../../samples/perf_profiler/cpu_hot_function/README.md) |
| One function or source line is hot | `--for cpu` | [cpu_sampling](features/cpu_sampling.md) | [cpu_hot_function](../../samples/perf_profiler/cpu_hot_function/README.md) |
| High cache line fills, mispredictions or stalls | `--for counters` | [hardware_counters](features/hardware_counters.md) | [cache_misses](../../samples/perf_profiler/cache_misses/README.md) |
| A worker thread or blocking wait is slow | `--for quick` | [threads_and_waits](features/threads_and_waits.md) | [audio_thread](../../samples/perf_profiler/audio_thread/README.md) |
| Too many draw calls or state sent every draw | `--for draws` | [draw_calls](features/draw_calls.md) | [draw_calls](../../samples/perf_profiler/draw_calls/README.md) |
| GPU-bound frame, overdraw or expensive passes | `--for gpu` | [gpu_frame](features/gpu_frame.md) | [gpu_overdraw](../../samples/perf_profiler/gpu_overdraw/README.md) |
| Which GPU feature costs the frame | `--for gpu` | [what_if](features/what_if.md) | [nv2a_pipeline](../../samples/perf_profiler/nv2a_pipeline/README.md) |
| Memory grows, leaks or fragments | `--for memory` | [memory](features/memory.md) | [memory](../../samples/perf_profiler/memory/README.md) |
| A file read stalls a frame | `--for quick` or `--for hitch` | [file_io](features/file_io.md) | [file_stalls](../../samples/perf_profiler/file_stalls/README.md) |
| Audio mixing costs CPU or the sound breaks up | `--for quick` | [audio](features/audio.md) | [audio_thread](../../samples/perf_profiler/audio_thread/README.md) |
| A rare stutter or a long capture | `--for hitch` | [hitches](features/hitches.md) | [file_stalls](../../samples/perf_profiler/file_stalls/README.md) |
| Need before/after proof or CI limits | `--for quick` | [compare_and_check](features/compare_and_check.md) | [draw_calls](../../samples/perf_profiler/draw_calls/README.md) |
| Need the CPU trace in another tool | any capture | [export](features/export.md) | [cpu_hot_function](../../samples/perf_profiler/cpu_hot_function/README.md) |

## More detail

Read these when the quick start leaves a question unanswered: the [workflow](workflow.md) explains the diagnosis
method step by step; [findings](findings.md) explains every finding id and its fix; [view](view.md) covers the VS Code
profile view and its keys. Each feature page in `features/` has one command, a sample and report keys; the
`reference/` pages document capture options, report keys, the capture file format, error messages, measured overheads
and internals.

## Rules that prevent wrong conclusions

- **Measure on a console.** xemu timings belong to the host PC; the tool marks those captures `counts_only`.
- **Read the verdict and trust before the findings.** Trust reports lost ring events, cut stacks or missing features.
- **Compare captures taken with the same options.** Different presets add different overhead.
- **Open the call site before changing code.** A finding names the line; confirm it is your line and not only an SDK
  call made by it.
