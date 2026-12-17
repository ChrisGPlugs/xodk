# CPU hot function

With the fix off the meter shows OVER BUDGET at about 30 fps and the wave surface crawls; the `waves` span takes the frame.

**Measured on a 1.6 console.** Every figure in this README is from that console.

![CPU hot function: the problem state on screen](screenshot.png)

*The problem state: the shared frame meter, the scene and the fix panel.*

## What you see

With the fix off the meter shows OVER BUDGET at about 30 fps and the wave surface crawls; the `waves` span takes the frame.

The meter is the same in every `perf_profiler` sample: a bar for frame time against the 16.7 ms budget, a large OVER BUDGET
or ON BUDGET status, the longest frame and a moving sweep. Additional bars appear when the cost is outside the frame
time (audio or memory). The fix panel sits at the bottom right.

## Capture

Command line (the `cpu` preset):

```sh
bin/xodk profile capture HOST --for cpu --symbols build/bin/main.exe --out build/profiles/before.xprof
```

With `make profile FOR=cpu` the same capture is written to
`build/profiles/before.xprof` and reported in one step. Open the file in VS Code or run
`bin/xodk profile report build/profiles/before.xprof`; the report starts with the verdict and findings.

## Diagnose

![Profiler report before the fix](profile_before.png)

*The current text report for the problem capture: verdict, trust, first finding and call site.*

1. Run the sample and watch the meter: with the fix off it reads OVER BUDGET at about 30 fps.
2. Capture with the `cpu` preset and open the report or capture. Read `Verdict` (`OVER BUDGET, CPU-bound`) and `Trust` (`good`).
3. Read the first finding: `hot_line` at `UpdateWaves (main.cpp:99)`, with `costMsPerFrame` about 23 ms. In the view, the summary panel shows the same finding; the **CPU: title source lines** table and the flame graph put most samples on that line.
4. Confirm with the `waves` span: its self time is about 27 ms a frame, so the span table points to the same subsystem.

The finding points to the CPU: title source lines table, call tree and flame graph. The view shows the same finding in its summary panel; clicking the call
site opens the source line.

## Root cause

`UpdateWaves` at `main.cpp:99` calls `std::sin` and `std::cos` three times for each of the 40 000 grid vertices every frame.

## Fix

**Sine table** looks each angle up in a 1 024-entry table built at start-up. The frame returns to 60 fps with the `waves` span about 5 ms a frame.

At the console, plug the remote pad and play the script, or press the switches by hand:

```sh
bin/xodk pad --console HOST plug
bin/xodk pad --console HOST play fix.pad
```

Or press A once, then D-pad down and A between switches. Each switch prints a line such as
`cpu_hot_function: <switch> on`; `bin/xodk log HOST` shows it.

![The fixed state on screen](screenshot_fixed.png)

*The fixed state after toggling the switch: the meter shows ON BUDGET and the symptom is gone.*

## Verify

![Compare output after the fix](verify.png)

*The compare command with the expected metric and regression check: exit 0 only after the fix.*

![Profiler report after the fix](profile_after.png)

*The report after the fix: the verdict and findings for the fixed capture.*

Capture `after.xprof` with the same preset after the fix and compare:

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:waves<15ms" --fail-on-regression
bin/xodk profile check build/profiles/after.xprof
```

The compare prints a verdict line, exits 0 after the fix, and exits 1 before it (the expectation or a regression fails).
`profile check` uses the default limit of no more than one frame over budget; with the budget headroom you agreed,
put `maxFrameMs`, `p99Ms`, `maxOverBudget`, `span` and `counter` limits in `profile_limits.json` beside the title and
it is picked up. `make verify` runs the compare on the reference captures shipped here.

## Reference captures

`captures/before.xprof` and `captures/after.xprof` are console captures of the problem and fix states. With no
console, run `bin/xodk profile report captures/before.xprof --summary`, `bin/xodk profile compare captures/before.xprof
captures/after.xprof --expect "span:waves<15ms" --fail-on-regression`, or `make verify`.
