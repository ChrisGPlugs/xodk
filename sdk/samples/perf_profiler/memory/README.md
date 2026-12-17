# Memory

With the fixes off free memory falls about 2 MB every second and the meter runs toward out of memory, showing OVER BUDGET and "Leak: buffers kept every second"; two RGBA8 panels take 2 MB.

**Measured on a 1.6 console.** Every figure in this README is from that console.

![Memory: the problem state on screen](screenshot.png)

*The problem state: the shared frame meter, the scene and the fix panel.*

## What you see

With the fixes off free memory falls about 2 MB every second and the meter runs toward out of memory, showing OVER BUDGET and "Leak: buffers kept every second"; two RGBA8 panels take 2 MB.

The meter is the same in every `perf_profiler` sample: a bar for frame time against the 16.7 ms budget, a large OVER BUDGET
or ON BUDGET status, the longest frame and a moving sweep. Additional bars appear when the cost is outside the frame
time (audio or memory). The fix panel sits at the bottom right.

## Capture

Command line (the `memory` preset):

```sh
bin/xodk profile capture HOST --for memory --symbols build/bin/main.exe --out build/profiles/before.xprof
```

With `make profile FOR=memory` the same capture is written to
`build/profiles/before.xprof` and reported in one step. Open the file in VS Code or run
`bin/xodk profile report build/profiles/before.xprof`; the report starts with the verdict and findings.

## Diagnose

![Profiler report before the fix](profile_before.png)

*The current text report for the problem capture: verdict, trust, first finding and call site.*

1. Run the sample and watch the meter: free memory falls about 2 MB every second, the memory bar climbs and the meter reads OVER BUDGET with the leak note.
2. Capture with the `memory` preset. Read `Verdict` (`ON BUDGET` for frame time) and the first finding: `leak`, about 18 MB in 60 blocks still allocated, at `UseBuffer (main.cpp:50)`.
3. Read the next findings: `uncompressed_textures` and `textures_without_mipmaps` at `UploadPictures (main.cpp:99)`.
4. Confirm in the **outstanding allocations** table by call site and the **largest resources** table with their creation sites.

The finding points to the memory counters, outstanding allocations and resources. The view shows the same finding in its summary panel; clicking the call
site opens the source line.

## Root cause

`UseBuffer` at `main.cpp:50` keeps each 2 MB buffer instead of releasing it, and `UploadPictures` at `main.cpp:99` uploads two 512 x 512 RGBA8 textures without mipmaps.

## Fix

**Free buffers** releases each buffer after use; **DXT1** compresses both images to DXT1 with full mip chains. The leak findings and both texture findings disappear.

At the console, plug the remote pad and play the script, or press the switches by hand:

```sh
bin/xodk pad --console HOST plug
bin/xodk pad --console HOST play fix.pad
```

Or press A once, then D-pad down and A between switches. Each switch prints a line such as
`memory: <switch> on`; `bin/xodk log HOST` shows it.

![The fixed state on screen](screenshot_fixed.png)

*The fixed state after toggling the switch: the meter shows ON BUDGET and the symptom is gone.*

## Verify

![Compare output after the fix](verify.png)

*The compare command with the expected metric and regression check: exit 0 only after the fix.*

![Profiler report after the fix](profile_after.png)

*The report after the fix: the verdict and findings for the fixed capture.*

Capture `after.xprof` with the same preset after the fix and compare:

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "allocations:outstanding<64kb" --fail-on-regression
bin/xodk profile check build/profiles/after.xprof
```

The compare prints a verdict line, exits 0 after the fix, and exits 1 before it (the expectation or a regression fails).
`profile check` uses the default limit of no more than one frame over budget; with the budget headroom you agreed,
put `maxFrameMs`, `p99Ms`, `maxOverBudget`, `span` and `counter` limits in `profile_limits.json` beside the title and
it is picked up. `make verify` runs the compare on the reference captures shipped here.

## Reference captures

`captures/before.xprof` and `captures/after.xprof` are console captures of the problem and fix states. With no
console, run `bin/xodk profile report captures/before.xprof --summary`, `bin/xodk profile compare captures/before.xprof
captures/after.xprof --expect "allocations:outstanding<64kb" --fail-on-regression`, or `make verify`.
