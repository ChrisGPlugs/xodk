# Hitches

## What it tells you
How to catch a rare slow frame without recording forever: wait for the hitch in a rolling ring, record a few
frames around it, and follow a running title live without stopping it.

## When to reach for it
A stutter happens once in a while and a normal capture misses it, or a capture lost events to ring overflow.

## Capture
`bin/xodk profile capture HOST --for hitch --out before.xprof` waits for a frame over 25 ms, records two frames
more with CPU samples, then reads the ring. Raise the wait with `--timeout`; use `--stream` for long captures.
For a live look run `bin/xodk profile live HOST --symbols build/bin/main.exe`; in VS Code use Profile Live.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/file_stalls/profile_before.png)

- Healthy: the trigger does not fire within the timeout; the frame is within budget.
- A problem: the hitch capture's `hitches` or `file_io_in_frame` finding names the slow frame, its span or file
  call. `frames.slowest` gives the frame's time and `at`; `files.slowest`, spans and waits near it name the cause.
- `--stream` fetches events while the title runs; any stretch it could not fetch appears in `gaps` and a
  `ring_overflowed` finding prints first. `--ring-bytes N` enlarges the ring.
- Trap: a long frame at the capture's end belongs to reading the capture, not the title.

## Try it
[file_stalls](../../../samples/perf_profiler/file_stalls/README.md): one file read makes a single frame stall;
the fix moves the read behind the splash.

## What to change
- Move the slow frame's file call, sleep or lock out of the frame.
- Stream long captures; keep a rolling buffer sized for the event rate when `--draws` records many events.
- See [PERFORMANCE.md](../../../PERFORMANCE.md) sections 3 and 7.

## Needs and limits
The trigger and `--stream` need a current OXOS debugger and rolling-buffer support: `xodk doctor` shows what
this console supports. Live view stops the title only to read the ring. xemu gives counts, not timings.

## For scripts and agents
`frames.slowest` (`frame`, `milliseconds`, `at`), `overwritten`, `gaps`, `files.slowest`, `spans`, `waits`,
`blocks`. `verdict.trust` is `reduced` when events were lost; findings `ring_overflowed` and `hitches` point
here. Thresholds: hitch longest above 1.5 times budget and at least 2 ms over, at most 20% of frames over; trigger
25 ms by default. Units: milliseconds.
