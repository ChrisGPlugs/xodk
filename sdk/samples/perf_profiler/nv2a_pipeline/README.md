# NV2A pipeline

With the fixes off the meter shows OVER BUDGET at about 30 fps; the GPU window shows terrain about 32 ms with push buffer waits, and the terrain moves slowly.

**Measured on a 1.6 console.** Every figure in this README is from that console.

![NV2A pipeline: the problem state on screen](screenshot.png)

*The problem state: the shared frame meter, the scene and the fix panel.*

## What you see

With the fixes off the meter shows OVER BUDGET at about 30 fps; the GPU window shows terrain about 32 ms with push buffer waits, and the terrain moves slowly.

The meter is the same in every `perf_profiler` sample: a bar for frame time against the 16.7 ms budget, a large OVER BUDGET
or ON BUDGET status, the longest frame and a moving sweep. Additional bars appear when the cost is outside the frame
time (audio or memory). The fix panel sits at the bottom right.

## Capture

Command line (the `gpu` preset):

```sh
bin/xodk profile capture HOST --for gpu --symbols build/bin/main.exe --out build/profiles/before.xprof
```

With `make profile FOR=gpu` the same capture is written to
`build/profiles/before.xprof` and reported in one step. Open the file in VS Code or run
`bin/xodk profile report build/profiles/before.xprof`; the report starts with the verdict and findings.

## Diagnose

![Profiler report before the fix](profile_before.png)

*The current text report for the problem capture: verdict, trust, first finding and call site.*

1. Run the sample and watch the meter: with the fixes off it reads OVER BUDGET at about 30 fps, and frame statistics show terrain GPU time and push buffer waits.
2. Capture with the `gpu` preset. Read `Verdict` (`OVER BUDGET, GPU-bound`).
3. Read the first findings: `nv2a_dead_combiner_stage`, `nv2a_long_combiner_setup` and `nv2a_anisotropy_on` at `DrawFloor (main.cpp:264)`, then `nv2a_heavy_vertex_load` at `DrawTerrain (main.cpp:288)`.
4. Confirm in the **NV2A** findings and tables: the combiner set-up has dead stages and 8 stages, texture sampling is 8x anisotropic, and the terrain program has 105 slots. The `terrain` span takes about 22 ms a frame from push buffer waits.

The finding points to the NV2A findings, combiner/program tables and captured frame. The view shows the same finding in its summary panel; clicking the call
site opens the source line.

## Root cause

`DrawFloor` at `main.cpp:264` uses an eight-stage combiner set-up with dead stages and 8x anisotropy; `DrawTerrain` at `main.cpp:288` runs a 105-slot vertex program over a large indexed grid.

## Fix

**Short program** uses the 8-slot program, **Minimal combiner** keeps one stage, and **Anisotropy off** sets anisotropy to 1. GPU frame time falls from about 34 ms to about 4 ms and the frame holds 60 fps.

At the console, plug the remote pad and play the script, or press the switches by hand:

```sh
bin/xodk pad --console HOST plug
bin/xodk pad --console HOST play fix.pad
```

Or press A once, then D-pad down and A between switches. Each switch prints a line such as
`nv2a_pipeline: <switch> on`; `bin/xodk log HOST` shows it.

![The fixed state on screen](screenshot_fixed.png)

*The fixed state after toggling the switch: the meter shows ON BUDGET and the symptom is gone.*

## Verify

![Compare output after the fix](verify.png)

*The compare command with the expected metric and regression check: exit 0 only after the fix.*

![Profiler report after the fix](profile_after.png)

*The report after the fix: the verdict and findings for the fixed capture.*

Capture `after.xprof` with the same preset after the fix and compare:

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:terrain<10ms" --fail-on-regression
bin/xodk profile check build/profiles/after.xprof
```

The compare prints a verdict line, exits 0 after the fix, and exits 1 before it (the expectation or a regression fails).
`profile check` uses the default limit of no more than one frame over budget; with the budget headroom you agreed,
put `maxFrameMs`, `p99Ms`, `maxOverBudget`, `span` and `counter` limits in `profile_limits.json` beside the title and
it is picked up. `make verify` runs the compare on the reference captures shipped here.

## Reference captures

`captures/before.xprof` and `captures/after.xprof` are console captures of the problem and fix states. With no
console, run `bin/xodk profile report captures/before.xprof --summary`, `bin/xodk profile compare captures/before.xprof
captures/after.xprof --expect "span:terrain<10ms" --fail-on-regression`, or `make verify`.
