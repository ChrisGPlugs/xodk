# File stalls

With the fix off the moving ball hitches every two seconds; the meter flashes OVER BUDGET on the slow frame and the frame average stays near 16.6 ms.

**Measured on a 1.6 console.** Every figure in this README is from that console.

![File stalls: the problem state on screen](screenshot.png)

*The problem state: the shared frame meter, the scene and the fix panel.*

## What you see

With the fix off the moving ball hitches every two seconds; the meter flashes OVER BUDGET on the slow frame and the frame average stays near 16.6 ms.

The meter is the same in every `perf_profiler` sample: a bar for frame time against the 16.7 ms budget, a large OVER BUDGET
or ON BUDGET status, the longest frame and a moving sweep. Additional bars appear when the cost is outside the frame
time (audio or memory). The fix panel sits at the bottom right.

## Capture

Command line (the `quick` preset):

```sh
bin/xodk profile capture HOST --for quick --symbols build/bin/main.exe --out build/profiles/before.xprof
```

With `make profile FOR=quick` the same capture is written to
`build/profiles/before.xprof` and reported in one step. Open the file in VS Code or run
`bin/xodk profile report build/profiles/before.xprof`; the report starts with the verdict and findings.

## Diagnose

![Profiler report before the fix](profile_before.png)

*The current text report for the problem capture: verdict, trust, first finding and call site.*

1. Run the sample and watch the moving ball: a frame stalls about every two seconds and the meter flashes OVER BUDGET.
2. Capture with the `quick` preset (or `hitch` to wait for the slow frame directly). Read `Verdict` and `Trust`.
3. Read the first finding: `file_io_in_frame`, 256 file calls in the slow frame taking about 28 ms, at `ReadPartFromDisc (main.cpp:69)`. `hitches` names the slow frame.
4. Confirm in the **slowest frames** table and in `files.slowest` / **file I/O by call site**: the reads and seeks come from `ReadPartFromDisc (main.cpp:69)`.

The finding points to the slowest frame, file calls and call site. The view shows the same finding in its summary panel; clicking the call
site opens the source line.

## Root cause

`ReadPartFromDisc` calls unbuffered `std::fread` at `main.cpp:69` 128 times on the main thread for each 256 KB level part.

## Fix

**Preload** reads the whole level once behind the start-up wait instead of streaming a part every two seconds. The longest frame falls from about 30 ms to 16.7 ms.

At the console, plug the remote pad and play the script, or press the switches by hand:

```sh
bin/xodk pad --console HOST plug
bin/xodk pad --console HOST play fix.pad
```

Or press A once, then D-pad down and A between switches. Each switch prints a line such as
`file_stalls: <switch> on`; `bin/xodk log HOST` shows it.

![The fixed state on screen](screenshot_fixed.png)

*The fixed state after toggling the switch: the meter shows ON BUDGET and the symptom is gone.*

## Verify

![Compare output after the fix](verify.png)

*The compare command with the expected metric and regression check: exit 0 only after the fix.*

![Profiler report after the fix](profile_after.png)

*The report after the fix: the verdict and findings for the fixed capture.*

Capture `after.xprof` with the same preset after the fix and compare:

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "frame:longest<20ms" --fail-on-regression
bin/xodk profile check build/profiles/after.xprof
```

The compare prints a verdict line, exits 0 after the fix, and exits 1 before it (the expectation or a regression fails).
`profile check` uses the default limit of no more than one frame over budget; with the budget headroom you agreed,
put `maxFrameMs`, `p99Ms`, `maxOverBudget`, `span` and `counter` limits in `profile_limits.json` beside the title and
it is picked up. `make verify` runs the compare on the reference captures shipped here.

## Reference captures

`captures/before.xprof` and `captures/after.xprof` are console captures of the problem and fix states. With no
console, run `bin/xodk profile report captures/before.xprof --summary`, `bin/xodk profile compare captures/before.xprof
captures/after.xprof --expect "frame:longest<20ms" --fail-on-regression`, or `make verify`.
