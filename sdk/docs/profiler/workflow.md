# The profiling workflow

The method is the same for every title: find the budget, the bottleneck, the subsystem, the line, make one
change and verify it. Allow about two minutes a capture on a console.

## 1. Budget

The frame budget is the display's frame period: 16.7 ms at 60 fps, or `--budget-ms` when a title targets another
rate. The verdict says `OVER BUDGET` or `ON BUDGET`, the average against the budget and how many frames missed.
`Trust:` says whether the capture is complete: lost ring events, cut stacks and xemu timings appear there.

## 2. Bottleneck

Read the bottleneck finding: `cpu_bound` when the CPU fills the frame with little swap wait, `gpu_bound` when
the GPU's frame or the swap wait fills it. A GPU saving does nothing for a CPU-bound frame and the reverse.
A quick capture answers this without extra overhead.

## 3. Subsystem

Open the finding's call site and page. By preset:

| Question | Preset | Read |
|---|---|---|
| Which span takes the frame? | `--for quick` | spans by self time |
| Which function or line? | `--for cpu` | CPU samples, call tree, source lines |
| Draws or state overhead? | `--for draws` | draw calls by call site and state sent |
| GPU fill or passes? | `--for gpu` | captured frame, overdraw, passes |
| GPU part costs? | any capture of the running title | `profile whatif` |
| Memory growth? | `--for memory` | allocations, memory map, resources |
| Rare slow frame? | `--for hitch` | trigger hitches, slow frame's file calls and waits |
| Cache, branches or stalls? | `--for counters` | hardware counters |

## 4. Root cause to the line

Every finding resolves to `function (file:line)`, title files relative to the title's folder. Read that line
and its caller before changing anything. An SDK line means the title calls that SDK function; find the title
caller in the stack. Inlined functions resolve to their title line.

## 5. Fix one thing

Change the line named by the finding. Prefer the SDK's measured recipes in `PERFORMANCE.md`: buffer objects,
grouped draws, 16-bit colour, Z-cull, compressed mipmapped textures, work moved off the frame thread. Keep the
visual result unless the person accepts the trade-off.

## 6. Verify

Capture again with the same options and run:

```
bin/xodk profile compare before.xprof after.xprof
bin/xodk profile check after.xprof --max-frame-ms 16.7 --p99-ms 20 --max-over-budget 5
```

The targeted measure must improve and frames must not regress. Differences under 5% are run-to-run noise: take
two more captures before claiming them. Code layout alone moves copy-bound timings between builds; compare
interleaved runs (A, B, A, B) and judge the parts the change touches.

## Presets

| Preset | Length | Records |
|---|---|---|
| `quick` | 5 s | frames, spans, waits, memory and file counters |
| `cpu` | 5 s | plus CPU samples and source lines |
| `draws` | 2 s | plus per-draw CPU parts, state sent and CPU samples |
| `gpu` | 3 s | plus one frame's per-draw GPU time and pixels |
| `memory` | 8 s | plus allocation call sites |
| `hitch` | trigger | waits for a frame over 25 ms, then records it with samples |
| `counters` | 5 s | plus cache hardware counters and CPU samples |

Explicit options win over a preset: `--for draws --seconds 4` records four seconds. `profile auto` takes a quick
capture, classifies it and takes the one follow-up capture the verdict calls for.

## Pitfalls

- Compare captures taken with the same options; the overhead table is in
  [overhead and limits](reference/overhead_and_limits.md).
- A capture longer than the event ring loses events unless `--stream` is given; the report prints
  `ring_overflowed` first.
- xemu reports no GPU timings and host CPU times. Judge speed only on a console.
- A title that swaps frames without the SDK's swap calls `xodk::profile::EndFrame()` once a frame.
- Captures need the matching `main.exe` with `--symbols`.
