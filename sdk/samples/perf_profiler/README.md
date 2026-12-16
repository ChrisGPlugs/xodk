perf_profiler
=============

Seven small titles, each with one performance problem typical of real titles and a switch that fixes it. Each README is a
tutorial: run the sample on a console, capture it with the XODK profiler, diagnose the problem in VS Code's profile
view, trace it to the line of code responsible, apply the fix and verify the result.
[`docs/profiling.md`](../../docs/profiling.md) documents the profiler itself.

| Sample | Problem | Profiler data used | Root cause |
|---|---|---|---|
| [`cpu_hot_function`](cpu_hot_function/) | 27 600 libm trig calls per frame | CPU samples: call tree, flame graph, source lines | `main.cpp:98`, per-vertex `sin`/`cos` |
| [`draw_calls`](draw_calls/) | 144 immediate-mode draws, state re-sent per draw | draw records, draw calls by call site, CPU samples | `main.cpp:188`, one `glBegin` per crate |
| [`gpu_overdraw`](gpu_overdraw/) | twelve full-screen blended layers | GPU frame capture, overdraw, frame replay, GPU time by call site | `main.cpp:133`, a full-screen quad per layer |
| [`audio_thread`](audio_thread/) | libm calls per sample in SDL's audio callback | worker-thread spans, CPU samples, source lines per thread | `main.cpp:94`, `sin` per partial per sample |
| [`file_stalls`](file_stalls/) | unbuffered 2 KB reads on the main thread | frame outliers, file I/O by call site | `main.cpp:68`, unbuffered `fread` |
| [`memory`](memory/) | a per-second leak, uncompressed textures | memory counters, outstanding allocations, resource inventory | `main.cpp:49`, the leaked buffer; `main.cpp:98`, the RGBA8 uploads |
| [`cache_misses`](cache_misses/) | 8-byte data in 64-byte records: 4x the L1 and 11x the L2 line fills | hardware counters (`--counters cache`), per-span counter deltas, counter columns | `main.cpp:103`, the scattered read |

**Workflow, common to all six:**

1. **Run** the sample on a console: `make run` in its folder (console setup in
   [`docs/debugging.md`](../../docs/debugging.md)). Frame statistics are at the top left, the fix switches at the bottom
   right.
2. **Capture** with the problem present: in VS Code, right-click the console in the XODK Consoles view and choose
   **Profile** with the options the tutorial names, or run
   `bin/xodk profile capture HOST --seconds 5 --symbols build/bin/main.exe --out before.xprof` with those options.
   The capture opens in the profile view.
3. **Diagnose:** the tutorial lists the rows, tables and graphs that show the problem and how to read them.
4. **Root cause:** the tables attribute cost to source lines, `function (main.cpp:98)`; clicking one opens it in the
   editor. Read the line before changing anything.
5. **Fix:** toggle the fix in the sample's panel (D-pad to select, A to toggle) and capture again as `after.xprof`.
6. **Verify:** **Compare with…** in the view, or `bin/xodk profile compare before.xprof after.xprof`.

Measure on a console: under xemu, CPU times reflect the host PC and GPU timings are not available. All figures in the
tutorials were measured on a 1.4 console.
