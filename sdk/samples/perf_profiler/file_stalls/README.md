# File stalls

The game runs at 60 fps and hitches every two seconds. An average cannot show that. This sample shows how the
**timeline** finds one long frame and how **file I/O records** explain it.
[Profiler guide](../../../docs/profiler.md#file-io-and-hitches)

## 1. See the problem

![A moving dot at 61 fps, meter reading ON BUDGET](screenshot.png)

A still picture looks fine: ON BUDGET, 61 fps. On the console the dot jerks every two seconds, and the meter's
`longest` number jumps to about 30 ms.

## 2. Capture it

```sh
make run
bin/xodk profile capture HOST --for quick --symbols build/bin/main.exe --out build/profiles/before.xprof
```

No console? Open the shipped `captures/before.xprof` in VS Code instead.

## 3. Read the verdict

```text
Verdict: OVER BUDGET, budget exceeded. 16.6 ms average against 16.7 ms, 3 of 342 frames over.
  1. 0.08 ms  256 file calls in the 30.5 ms frame 251 take 27.8 ms   ReadPartFromDisc (main.cpp:69)
  3.       -  384 reads of D:\default.xbe average 2048 bytes
```

The average is on budget. Three frames are not, and the first finding says what happened inside one of them.

## 4. Find the cause

![Whole capture and one long frame before the fix](view_before.png)

1. On the whole capture, three frames stand out in yellow, two seconds apart. Press N to jump to the slowest.
2. Zoomed in, that frame takes 30.4 ms between neighbours of 16.7 ms.
3. The `level data` span fills it: 29.0 ms.
4. The blue stripes under the span are file calls, one stripe each. There are 256 of them in this one frame.
5. The main thread's run lane is broken into slivers. The thread is not computing, it is waiting for the disc.

`main.cpp:69` reads a level part in 2 KB records, with a seek before each and buffering turned off:

```cpp
std::setvbuf(file, nullptr, _IONBF, 0);
for (size_t piece = 0; piece < LEVEL_BYTES / PIECE_BYTES; piece++) {
    std::fseek(file, static_cast<long>(PieceOffset(piece)), SEEK_SET);
    std::fread(level.piece.data(), 1, PIECE_BYTES, file);
}
```

## 5. Fix it

Turn on **Preload** (press A, or `bin/xodk pad --console HOST play fix.pad`). The file is read once at start-up and
the same records are then copied from memory.

![The same scene with the fix on](screenshot_fixed.png)

## 6. Prove the fix

![Whole capture and the same zoom after the fix](view_after.png)

1. No frame stands out on the whole capture.
2. At the same place every frame is 16.7 ms, and the `level data` span is too short to see.

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "frame:longest<20ms"
```

```text
frames longest:    30.54 ms -> 16.74 ms  (-45%)   improved
files total time:  83.33 ms ->  0.00 ms  (-100%)  improved
```

The check is on the longest frame, not the average, because the average never moved. `make verify` runs the same
compare on the shipped captures.
