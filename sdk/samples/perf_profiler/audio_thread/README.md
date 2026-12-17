# Audio thread

The frame rate is perfect and the sound crackles. This sample shows that a profiler has to look past the main thread:
**thread run lanes** and the **Audio row** find a problem the frame meter cannot.
[Profiler guide](../../../docs/profiler.md#threads-and-waits)

## 1. See the problem

![Spectrum bars at 62 fps, with the audio thread bar over budget](screenshot.png)

The frame bar is fine at 62 fps. The meter still reads OVER BUDGET because of its second bar: the audio thread needs
21.7 ms for every 16.7 ms of sound, and the chord breaks up.

## 2. Capture it

```sh
make run
bin/xodk profile capture HOST --for cpu --symbols build/bin/main.exe --out build/profiles/before.xprof
```

No console? Open the shipped `captures/before.xprof` in VS Code instead.

## 3. Read the verdict

```text
Verdict: ON BUDGET. 16.6 ms average against 16.7 ms, 0 of 364 frames over.
  1. 16.55 ms  audio: SDL mix takes 16.55 ms a frame on the audio thread   Synthesize (main.cpp:98)
  4.        -  The audio stream runs dry 93 times (lowest buffer 0 ms)
```

On budget, and still two findings: the audio thread is working full time, and the stream ran dry 93 times.

## 4. Find the cause

![Timeline before the fix, zoomed to 200 ms](view_before.png)

1. Every frame is green. The frame row alone would tell you nothing is wrong.
2. The audio thread has its own span track. Its `audio: SDL mix` spans run back to back with no gap.
3. Its run lane is nearly solid: the thread never rests.
4. Each red mark on the Audio row is the stream running dry. Those are the gaps you hear.

The first finding names `main.cpp:98`, inside the audio callback:

```cpp
value += gains[partial] * std::sin(chord.phases[partial]);
chord.phases[partial] = std::fmod(chord.phases[partial] + FULL_TURN * chord.frequencies[partial] / SAMPLE_RATE, FULL_TURN);
```

That is a `sin` and an `fmod` for each of 80 partials, for every sample.

## 5. Fix it

Turn on **Wavetable** (press A, or `bin/xodk pad --console HOST play fix.pad`). Each partial then reads a table with
an integer phase.

![The same bars with the audio thread bar within budget](screenshot_fixed.png)

## 6. Prove the fix

![Timeline after the fix, same zoom](view_after.png)

1. The mix spans are short blocks with idle time between them.
2. The audio thread's run lane is mostly empty.
3. The Audio row has no red marks.

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:audio: SDL mix<4ms"
```

```text
frames average:         16.60 ms -> 16.67 ms  within noise
spans  audio: SDL mix:  16.55 ms ->  2.70 ms  (-84%)  improved
```

The frame time did not change, and was never the problem. `make verify` runs the same compare on the shipped
captures.
