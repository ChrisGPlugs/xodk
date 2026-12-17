# Frame time

## What it tells you
How long each frame takes against the display period, its distribution and the isolated slow frames. This is the
first question: is the title within budget, and is it a steady miss or a stutter?

## When to reach for it
The title runs below 60 fps or feels uneven, or a reading of `over_budget`, `hitches`, `headroom`, `cpu_bound` or
`gpu_bound` points here. The verdict at the top of every report carries the same result.

## Capture
`bin/xodk profile capture HOST --for quick --out before.xprof`, then open it in VS Code or run
`bin/xodk profile report before.xprof`. The cost is the profiler's always-on records: about 0.7 µs a span.

## Read it
![The problem state on the sample's screen](../../../samples/perf_profiler/file_stalls/screenshot.png)

- Healthy: the average is under the budget and `p99` is close to it. The verdict says `ON BUDGET`.
- A problem: `overBudget` is above zero or `p99` is well above the average. The verdict says `OVER BUDGET` and
  names the bottleneck.
- An isolated spike with a healthy average is a hitch, not a steady miss: see [hitches](hitches.md).
- Trap: xemu frame times are the host PC's. The verdict marks them `counts_only` and the tool skips timing findings.

## Try it
[file_stalls](../../../samples/perf_profiler/file_stalls/README.md): a file read makes one frame miss the budget.
The fix removes the read from the frame.

## What to change
- CPU-bound frames: [PERFORMANCE.md](../../../PERFORMANCE.md) sections 5 to 7 (draws, CPU and threads).
- GPU-bound frames: [PERFORMANCE.md](../../../PERFORMANCE.md) sections 2 and 4 (fill and passes).
- Hitches: move loads and blocking calls out of the frame; see [file_io](file_io.md).

## Needs and limits
A console gives valid timings. xemu gives counts and static facts only. No optional data is needed; `xodk doctor`
shows the console and debugger.

## For scripts and agents
`verdict.status` is `over_budget`, `within_budget`, `counts_only` or `unknown`; `verdict.bottleneck` is `cpu`,
`gpu`, `none` or `unknown`. `frames` holds `count`, `averageMilliseconds`, `longestMilliseconds`, `budgetMs`,
`p50Milliseconds`, `p90Milliseconds`, `p95Milliseconds`, `p99Milliseconds`, `overBudget`,
`longestOverBudgetRun`, `slowest` and `histogram`. Thresholds: `over_budget` needs at least one frame over;
`hitches` needs the longest frame above 1.5 times the budget and at least 2 ms over, with at most 20% of frames
over; `headroom` needs the average at most 75% of the budget. Units are milliseconds.
