draw_calls
==========

![screenshot](screenshot.png)

**Problem:** 144 crates, each drawn in immediate mode (`glBegin`/`glEnd`, 24 vertices submitted one call at a time),
each binding its texture and enabling texturing and blending before the draw and disabling them after. The GPU could
draw the whole field in a few draws; the CPU spends 11 ms per frame submitting it.

**Covers:** per-draw CPU cost, state groups re-sent per draw, draw calls by call site, CPU sampling.

## 1. Run

`make run` in this folder. Frame statistics (146 draws per frame) are at the top left; the fixes (**Static VBO**,
**Sort by texture**) are in the panel at the bottom right.

## 2. Capture

VS Code: **Profile**, 2 seconds, select **Draw calls** and **CPU samples**. Command line:

```sh
bin/xodk profile capture HOST --seconds 2 --symbols build/bin/main.exe --draws --samples --out before.xprof
```

Each draw records three events; at 147 draws per frame the default 2 MB event ring fills in about 2.5 seconds. Keep
the capture short or enlarge the ring with `--ring-bytes 8388608`.

## 3. Diagnose

![Draw call tables](profile_draws.png)

*1.4 console: 147 draws per frame at 25 µs each; transform, texture stages and blend state re-sent by nearly every draw.*

- **Spans (per frame):** `crates`, 10.3 ms.
- **Draw calls:** 147 per frame at 24.7 µs CPU each, of which 5.8 µs is state emission and 2.4 µs texture-stage setup.
  A draw that changes no state costs a few µs.
- **State groups sent:** transform 100%, texture stages 99%, blend 99%. Each crate has its own model-view matrix, and
  each crate's texture and blend state differ from those left by the previous crate.

![Call tree](profile_calls.png)

*1.4 console: `DrawCrateImmediately` 6.3 ms/frame inclusive, 2.7 ms of it under `glVertex3f`.*

- **Call tree:** `DrawCrateImmediately` 6.31 ms/frame; `glVertex3f` 2.70 ms and `glEnd`, where the batch is
  submitted, 2.45 ms.

## 4. Root cause

![Draw calls by call site and title source lines](profile_where.png)

*1.4 console: 145 draws per frame issued at `main.cpp:188`; lines 192 and 194 cost 3.4 and 3.1 ms/frame.*

- **Draw calls by call site:** `DrawCrateImmediately (main.cpp:188)`, 145 draws per frame, 3.44 ms CPU, 23.7 µs per
  draw, every draw re-sending transform, texture stages and blend. Line 188 is the per-crate `glBegin`.
- **CPU: title source lines:** `main.cpp:192` (`glVertex3f`, once per vertex) 3.35 ms/frame; `main.cpp:194` (`glEnd`)
  3.11 ms/frame.
- The state churn comes from `StartCrateState` and `FinishCrateState`, which bind, enable and disable per crate; the
  transform is re-sent because lines 186 and 187 set a matrix per crate.

## 5. Fix

- **Static VBO:** all crates are pre-transformed into one vertex buffer object at start-up (`MakeCrates`) and drawn with
  `glDrawArrays`. No per-vertex calls, no per-crate matrix.
- **Sort by texture:** crates are drawn grouped by texture, with texture and texturing set once per group and blending
  left untouched.

With both enabled the field is two draw calls.

## 6. Verify

Capture again with the same options and compare. 1.4 console, both fixes enabled:

| Metric | Before | After |
|---|---|---|
| draw calls per frame | 147 | 4 |
| `crates` span (ms/frame) | 10.89 | 0.31 |
| `crates` GPU pass (ms/frame; GPU was CPU-starved) | 10.37 | 3.01 |

Each fix can also be measured alone: **Sort by texture** keeps 144 immediate-mode draws but removes the texture and blend
churn; **Static VBO** removes the per-vertex calls but keeps 144 draws, each re-sending its state.

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
