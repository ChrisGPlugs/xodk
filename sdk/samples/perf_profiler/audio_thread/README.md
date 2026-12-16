audio_thread
============

![screenshot](screenshot.png)

**Problem:** a chord synthesized on SDL's audio thread with 16 sine partials, each evaluated with `sinf` and its phase
wrapped with `fmodf` for every output sample: about 1.4 million libm calls per second. Frame times stay at 16.7 ms, so
the frame statistics show nothing, but the audio thread consumes about 4 ms of CPU per frame that the rest of the title
cannot use.

**Covers:** per-thread tracks, CPU sampling on worker threads, title source lines per thread, the Audio row
(voices, stream buffering, DSP load, underruns), exact and sampled run lanes, and the thread table.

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

![Run lanes, the Audio row and the Log row](profile_audio_row.png)

*1.4 console with the API 1.4.1 kernel and `oxos_gdb` 1.2.3: exact run lanes for the main, SDL audio (`SDLAudioP15`),
worker and idle threads from the thread switch records; the Audio row shows hardware voices in use (1 of 256), the SDL
stream's buffered milliseconds (55 to 58 ms for its 43 to 64 ms ring) and the DSP load (1.9%, read from the GP DSP's
idle counter); a red tick marks a stream running dry. The Log row places the title's debug lines.*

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

## 7. New in the updated view

- **Audio row:** hardware voices in use scaled to the 256 voices, the SDL stream's buffered milliseconds, and red ticks
  when a stream runs dry (`audio stream dry` marks, one per underrun); with the DSP program running, its load from the
  measured idle polls. The report's `audio` key gives the min, max and average of each, and the dry mark count.
- **Run lanes:** the exact per-thread run lanes (from thread switch records) show the audio thread sharing the processor
  with the main and idle threads; each span's tooltip splits its time into running and not running and names the thread
  that took over. Without the switch hook, `--sample-idle` gives 1 ms sampled lanes labelled "(1 ms)".
- **Span durations:** the distribution panel shows `audio: SDL mix` p50, p99 and max; clicking a bucket jumps to that
  instance on the timeline.
- **Thread table, switches and logs:** with the debugger's thread list the report adds `threadsTable` (state, priority,
  switches, kernel ms) and with the switch hook `switches` (CPU time by thread, preemptions, ready time). Kernel and
  extension debug lines appear in the Log row when `oxos_gdb` 1.2.3's log times are available.

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
