audio_thread
============

![screenshot](screenshot.png)

**Problem:** a chord synthesized on SDL's audio thread with 16 sine partials, each evaluated with `sinf` and its phase
wrapped with `fmodf` for every output sample: about 1.4 million libm calls per second. Frame times stay at 16.7 ms, so
the frame statistics show nothing, but the audio thread consumes about 4 ms of CPU per frame that the rest of the title
cannot use.

**Covers:** per-thread tracks, CPU sampling on worker threads, title source lines per thread.

## 1. Run

`make run` in this folder. The bars show each partial's amplitude; the fix (**Wavetable**) is in the panel at the
bottom right.

## 2. Capture

VS Code: **Profile**, 5 seconds, select **CPU samples**. Command line:

```sh
bin/xodk profile capture HOST --seconds 5 --symbols build/bin/main.exe --samples --out before.xprof
```

## 3. Diagnose

![Call tree of the audio thread](profile.png)

*1.4 console: on the audio thread, `Synthesize` costs 3.3 ms/frame inclusive, 1.95 ms in `sinf` and 0.73 ms in `fmodf`.*

- **Timeline:** a second track below the main thread carries SDL's `audio: SDL mix` span about once per frame.
- **Spans (per frame):** `audio: SDL mix`, 4.1 ms, more than any span on the main thread.
- **Flame graph:** select thread 1 in the thread list. The stack runs from SDL's `PlaybackAudioThread` into the sample's
  `FeedAudio` and `Synthesize`, with `sinf` and `fmodf` beneath them.
- **Call tree (thread 1):** `Synthesize` 3.30 ms/frame inclusive; `sinf` 1.95 ms (58%), `fmodf` 0.73 ms (22%).

Work on other threads does not appear in frame times until it starves the main thread. Check every track.

## 4. Root cause

![Title source lines on both threads](profile_where.png)

*1.4 console: on the audio thread, `main.cpp:94` costs 2.2 ms/frame and `main.cpp:95` 1.0 ms/frame.*

**CPU: title source lines** attributes each thread's samples to the innermost line of title code on the stack:
`Synthesize (main.cpp:94)` 2.20 ms/frame (65% of thread 1) and `Synthesize (main.cpp:95)` 0.98 ms/frame (29%). Line 94
accumulates `std::sin` of each partial's phase; line 95 advances the phase with `std::fmod`. Both run 16 times per
sample at 44.1 kHz.

## 5. Fix

**Wavetable** reads each partial from a single-cycle sine table using a 32-bit fixed-point phase accumulator: no libm
calls, no `fmod`. For a real title, prefer the APU's hardware voices for anything it can mix
([`docs/audio.md`](../../../docs/audio.md)), and table- or recurrence-based oscillators for software synthesis.

## 6. Verify

Capture again with the same options and compare. 1.4 console:

| Metric | Before | After |
|---|---|---|
| `audio: SDL mix` span (ms/frame) | 4.14 | 0.58 |
| `sinf` / `fmodf` self time (% of samples) | 40 / 14 | 0 / 0 |

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
