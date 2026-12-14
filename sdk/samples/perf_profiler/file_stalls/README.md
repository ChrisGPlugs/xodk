file_stalls
===========

![screenshot](screenshot.png)

**Problem:** every two seconds the title streams the next 256 KB "level part" from disc on the main thread, as 128
unbuffered 2 KB reads, each preceded by a seek to a scattered offset: the access pattern of record-by-record loading
code. (The sample reads its own `default.xbe` as stand-in level data.) On a console hard disk the burst blocks the frame
for 31 ms, a visible hitch.

**Covers:** frame-time outliers, file I/O tracing, file calls by call site with caller stacks.

## 1. Run

`make run` in this folder. The moving ball makes the hitch visible every two seconds; the fix (**Preload**) is in the
panel at the bottom right.

## 2. Capture

VS Code: **Profile**, 6 seconds (the stall recurs every 2 s), no options. Command line:

```sh
bin/xodk profile capture HOST --seconds 6 --symbols build/bin/main.exe --out before.xprof
```

## 3. Diagnose

![Slowest frame and its file calls](profile.png)

*1.4 console, slowest frame (zoomed with N): 33.5 ms, of which 32.1 ms is the `level data` span, filled with reads of
`D:\default.xbe`.*

- **Header and frame row:** average frame 16.8 ms, maximum 33.5 ms; a long frame every two seconds.
- **Slowest frames:** three frames of 33 ms, two seconds apart; all others 16.7 ms. N jumps to the slowest.
- **Main thread in that frame:** the `level data` span takes 32.1 ms, with a dense row of blocking file calls below it.
- **File I/O:** `D:\default.xbe`, 384 reads and 381 seeks, 93.6 ms total. **Slowest file calls:** the first read of each
  part takes 4.6 ms (head seek), the rest about 0.2 ms; 128 of them add up to the stall.

## 4. Root cause

![File I/O by call site](profile_where.png)

*1.4 console: every read originates at `main.cpp:68` and every seek at `main.cpp:67`, both called from `main.cpp:217`.*

Each file call records its call stack, so the tables attribute I/O to title code rather than to the C library:

- **File I/O by call site:** `ReadPartFromDisc (main.cpp:68)`, 384 calls, 92.8 ms, 768 KB; `main.cpp:67`, 381 seeks;
  `main.cpp:62`, 3 opens. Line 68 is the 2 KB `std::fread`, line 67 the `std::fseek` before it, line 62 the
  `std::fopen`. The callers column shows `main (main.cpp:217)`.
- **Slowest file calls, call site column:** the 4.6 ms reads are also line 68.
- Line 65 disables stdio buffering (`setvbuf(..., _IONBF, 0)`), so every `fread` is a separate disk request.

## 5. Fix

**Preload** reads the whole level data into memory once at start-up (`LoadLevel`) and serves each part from RAM. In a
real title: load before gameplay behind a loading screen, read whole files or large contiguous blocks, and stream on a
dedicated thread when data must arrive during play.

## 6. Verify

Capture again with the same options and compare. 1.4 console:

| Metric | Before | After |
|---|---|---|
| longest frame (ms) | 33.11 | 16.73 |
| file calls during the capture | 768 (93 ms) | 0 |

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
