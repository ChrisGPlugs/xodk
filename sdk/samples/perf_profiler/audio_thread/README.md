# Audio thread

With the fix off the audio callback needs more than a frame of CPU: the sound breaks up, the log fills with underruns, and the meter shows OVER BUDGET on its audio bar (the main thread still holds 60 fps).

**Measured on a 1.6 console.** Every figure in this README is from that console.

![Audio thread: the problem state on screen](screenshot.png)

*The problem state: the shared frame meter, the scene and the fix panel.*

## What you see

With the fix off the audio callback needs more than a frame of CPU: the sound breaks up, the log fills with underruns, and the meter shows OVER BUDGET on its audio bar (the main thread still holds 60 fps).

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

1. Run the sample and watch the meter: the frame line holds 60 fps, the audio bar reads OVER BUDGET and the log prints audio underruns; the sound breaks up.
2. Capture with the `cpu` preset. Read `Trust`, then the first finding: `software_mixing_cost`, the `audio: SDL mix` span taking about 16.5 ms a frame at `Synthesize (main.cpp:98)`.
3. In the view, read the Audio row and the spans table for `audio: SDL mix`; `worker_thread_load` shows the audio thread carries most CPU samples and `stream_underruns` counts the dry marks.
4. Confirm in the **CPU: title source lines** table for the audio thread: `Synthesize (main.cpp:98)` and `main.cpp:99` carry the samples.

The finding points to the audio: SDL mix span, the audio thread track and source lines. The view shows the same finding in its summary panel; clicking the call
site opens the source line.

## Root cause

`Synthesize` at `main.cpp:98` evaluates `std::sin` and `std::fmod` for 80 partials on every audio sample inside SDL's audio callback.

## Fix

**Wavetable** reads a single-cycle sine table with a fixed-point phase accumulator. The audio thread falls from about 16.5 ms to about 2.7 ms a frame, underruns stop and the meter shows ON BUDGET.

At the console, plug the remote pad and play the script, or press the switches by hand:

```sh
bin/xodk pad --console HOST plug
bin/xodk pad --console HOST play fix.pad
```

Or press A once, then D-pad down and A between switches. Each switch prints a line such as
`audio_thread: <switch> on`; `bin/xodk log HOST` shows it.

![The fixed state on screen](screenshot_fixed.png)

*The fixed state after toggling the switch: the meter shows ON BUDGET and the symptom is gone.*

## Verify

![Compare output after the fix](verify.png)

*The compare command with the expected metric and regression check: exit 0 only after the fix.*

![Profiler report after the fix](profile_after.png)

*The report after the fix: the verdict and findings for the fixed capture.*

Capture `after.xprof` with the same preset after the fix and compare:

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:audio: SDL mix<4ms" --fail-on-regression
bin/xodk profile check build/profiles/after.xprof
```

The compare prints a verdict line, exits 0 after the fix, and exits 1 before it (the expectation or a regression fails).
`profile check` uses the default limit of no more than one frame over budget; with the budget headroom you agreed,
put `maxFrameMs`, `p99Ms`, `maxOverBudget`, `span` and `counter` limits in `profile_limits.json` beside the title and
it is picked up. `make verify` runs the compare on the reference captures shipped here.

## Reference captures

`captures/before.xprof` and `captures/after.xprof` are console captures of the problem and fix states. With no
console, run `bin/xodk profile report captures/before.xprof --summary`, `bin/xodk profile compare captures/before.xprof
captures/after.xprof --expect "span:audio: SDL mix<4ms" --fail-on-regression`, or `make verify`.
