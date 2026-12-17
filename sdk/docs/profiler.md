# Profiling a title

XODK's profiler records a running title through the console debugger, on an Xbox or in xemu, and turns the recording
into a report of where frame time goes and which title source line causes it.

## What it is used for

Profiling is how you find out why a running title is slow instead of guessing. A profiler records what the title
actually does while it runs: how long each frame takes, which work or wait fills that time, which code asked for it,
and how memory, I/O and other resources change. It turns those measurements into evidence you can act on — whether
the frame misses its display deadline, where the time goes or what it waits for, which function and source line is
responsible, and whether a change made the frame faster without making something else worse. It is used to find the
real limit before optimizing, confirm a suspected cause at the line that causes it, guide changes one measured step
at a time, and prove the result before and after or fail a build when a slowdown is introduced. Without that evidence
optimization is guesswork: effort goes into code that is not the limit, or one cost is traded for another the frame
then waits on.

## Main features

- **One capture command with presets:** `quick`, `cpu`, `draws`, `gpu`, `memory`, `hitch` and `counters`;
  `profile auto` takes a quick capture and the follow-up the verdict calls for.
- **Findings and verdict first:** every report opens with the frame verdict, capture trust and ranked findings with
  cost, call site and fix. No finding is drawn from xemu timings.
- **VS Code view:** timeline, flame graph, call tree, source lines, disassembly, run lanes, memory map, GPU frame and
  what-if panels.
- **CPU and hardware counters:** sampled stacks with inlined source lines, cache and branch counters, kernel time,
  thread switches and blocking waits.
- **GPU:** per-pass and per-draw GPU time, pixels and overdraw, NV2A pipeline findings (combiners, programs, texture
  sampling, depth culling), frame replay and what-if switches.
- **Memory, I/O and audio:** heap and GPU heap maps, fragmentation, allocation call sites and churn, file calls with
  call stacks and seeks, audio voices, stream buffering and underruns.
- **Scripts and CI:** JSON reports and summaries, `profile compare`, `profile check`, Chrome/speedscope/folded
  exports, live view and disassembly.

## Guide and tutorials

- [Profiler guide](profiler/README.md): five-minute quick start, presets, common issues and the diagnosis method.
- [Workflow](profiler/workflow.md): budget, bottleneck, subsystem, root cause, fix and verification.
- [Findings](profiler/findings.md): every finding id, what it means and its fixes.
- [VS Code view](profiler/view.md): panels, keys and controls.
- **Feature pages** in [`profiler/features/`](profiler/features/): one page per feature with its capture preset, sample
  and report keys.
- **Reference** in [`profiler/reference/`](profiler/reference/): capture options, report JSON, capture file format,
  messages, measured overheads and internals.

### Tutorials

Eight samples in [`samples/perf_profiler/`](../samples/perf_profiler/README.md) each show one performance problem
with a run-time fix switch and a current guide:

| Tutorial | Problem |
|---|---|
| [cpu_hot_function](../samples/perf_profiler/cpu_hot_function/README.md) | per-vertex `sin`/`cos` calls fill the CPU |
| [draw_calls](../samples/perf_profiler/draw_calls/README.md) | immediate-mode draws and state resent every draw |
| [gpu_overdraw](../samples/perf_profiler/gpu_overdraw/README.md) | layered full-screen draws miss the GPU budget |
| [audio_thread](../samples/perf_profiler/audio_thread/README.md) | software mixing in the audio callback breaks up sound |
| [file_stalls](../samples/perf_profiler/file_stalls/README.md) | unbuffered disc reads hitch a frame |
| [memory](../samples/perf_profiler/memory/README.md) | a leaking buffer and uncompressed textures |
| [cache_misses](../samples/perf_profiler/cache_misses/README.md) | a scattered layout fills cache lines |
| [nv2a_pipeline](../samples/perf_profiler/nv2a_pipeline/README.md) | dead combiner stages, a long vertex program and anisotropy |

Start with the [five-minute quick start](profiler/README.md#five-minute-quick-start). `bin/xodk` lives in the SDK's
`xodk/bin/` folder; in a title folder, `make profile` runs it and prints the report.
