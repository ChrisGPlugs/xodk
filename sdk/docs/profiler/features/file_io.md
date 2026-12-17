# File I/O

## What it tells you
Every file call made while recording: path, operation, bytes, milliseconds, offset and seek distance, where it
was called from and which device it hit. It finds loads that run inside a frame.

## When to reach for it
The findings `file_io_in_frame`, `small_reads` or `long_seeks` point here, or a particular frame stalls and you
need the call that stalled it.

## Capture
`bin/xodk profile capture HOST --for hitch --out before.xprof` waits for a slow frame and records it with file
calls. For a general view use `--for quick`. In VS Code open the file table and jump to the slowest frame.
Each file call copies a 512-byte stack slot while recording.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/file_stalls/profile_before.png)

- Healthy: few reads, large blocks, away from the frame's critical path.
- A problem: file calls taking 2 ms or more inside a frame (`file_io_in_frame`); many reads below 4 KB (`small_reads`);
  seeks of 64 KB or more (`long_seeks`).
- `files.slowest` gives each call's `at`, `from`, `offset` and `seekDistanceBytes`; `files.bySite` aggregates
  by call site with the caller stack; `files.byDevice` splits disc, hard disk and cache.
- Trap: a long frame at the very end of a capture belongs to the capture's read, not the title.

## Try it
[file_stalls](../../../samples/perf_profiler/file_stalls/README.md): a read runs every frame until the title
loads the file behind the splash.

## What to change
- Move reads out of the frame: load behind a splash or at the start of a level.
- Read in large blocks with buffered I/O; read files sequentially.
- See [PERFORMANCE.md](../../../PERFORMANCE.md) section 3 and `docs/files.md`.

## Needs and limits
File calls work on a console and in xemu for counts and bytes; times on xemu are the host's. The hitch preset
needs the rolling buffer and a current OXOS debugger; `xodk doctor` shows what this console supports.

## For scripts and agents
`files` holds `calls`, `milliseconds`, `readBytes`, `writtenBytes`, `seekDistanceBytes`, `byDevice`, `byPath`,
`bySite` (`site`, `calls`, `milliseconds`, `bytes`, `paths`, `stack`) and `slowest` (`at`, `operation`, `path`,
`milliseconds`, `bytes`, `from`, `offset`, `seekDistanceBytes`). Thresholds: in-frame calls 2 ms and 0.5 ms a
frame; small reads under 4096 bytes, 5 reads and 1 ms; long seeks 64 KB. Units: ms, bytes.
