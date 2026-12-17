perf_profiler
=============

Eight small titles, each with one performance problem typical of real titles and a switch that fixes it. Each README is a
tutorial: run the sample on a console, capture it with the XODK profiler, diagnose the problem in VS Code's profile
view, trace it to the line of code responsible, apply the fix and verify the result.
[`docs/profiler/README.md`](../../docs/profiler/README.md) documents the profiler itself.

| Sample | Problem | Profiler data used | Root cause |
|---|---|---|---|
| [`cpu_hot_function`](cpu_hot_function/) | a 200 x 200 water grid with three libm trig calls a vertex | CPU samples: call tree, source lines; span `waves` | `main.cpp:99`, per-vertex `sin`/`cos` |
| [`draw_calls`](draw_calls/) | about 490 immediate-mode draws a frame, state re-sent per draw | draw records, draw calls by call site, CPU samples | `main.cpp:189`, one `glBegin` per crate |
| [`gpu_overdraw`](gpu_overdraw/) | 38 full-screen blended haze layers | GPU frame capture, overdraw, passes, call sites | `main.cpp:134`, a full-screen quad per layer |
| [`audio_thread`](audio_thread/) | libm calls per sample for 80 partials in SDL's audio callback | worker-thread spans, CPU samples, source lines | `main.cpp:98`, `sin` and `fmod` per partial per sample |
| [`file_stalls`](file_stalls/) | unbuffered 2 KB reads on the main thread every two seconds | frame outliers, file I/O by call site | `main.cpp:69`, unbuffered `fread` |
| [`memory`](memory/) | a 2 MB per-second leak and two uncompressed textures | memory counters, memory map, outstanding allocations, resource inventory | `main.cpp:50`, the leaked buffer; `main.cpp:99`, the RGBA8 uploads |
| [`cache_misses`](cache_misses/) | 8-byte data in 64-byte records read 44 times a frame | hardware counters (`--for counters`), span counters, source lines | `main.cpp:103`, the scattered read |
| [`nv2a_pipeline`](nv2a_pipeline/) | dead combiner stages, a 105-slot program over a large grid, 8x anisotropy | NV2A pipeline findings, what-if switches, GPU frame capture | `main.cpp:264`, eight stages with dead stages and anisotropy; `main.cpp:288`, the long terrain program |

**Workflow, common to all eight:**

1. **Run** the sample on a console: `make run` in its folder (console setup in
   [`docs/debugging.md`](../../docs/debugging.md)). Frame statistics are at the top left, the fix switches at the bottom
   right.
2. **Capture** with the problem present: in VS Code, right-click the console in the XODK Consoles view and choose
   **Profile**, or run `bin/xodk profile capture HOST --for PRESET --symbols build/bin/main.exe --out build/profiles/before.xprof`
   with the preset the tutorial names. The capture opens in the profile view.
3. **Diagnose:** the tutorial lists the rows, tables and graphs that show the problem and how to read them.
4. **Root cause:** the tables attribute cost to source lines, `function (main.cpp:98)`; clicking one opens it in the
   editor. Read the line before changing anything.
5. **Fix:** toggle the fix in the sample's panel (D-pad to select, A to toggle) and capture again as `after.xprof`.
6. **Verify:** **Compare with…** in the view, or `bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect RULE --fail-on-regression` (exit 0 only after the fix), or `make verify` on the shipped reference captures.

Measure on a console: under xemu, CPU times reflect the host PC and GPU timings are not available. All figures in the
tutorials were measured on a console (1.4 unless the tutorial says 1.6).
