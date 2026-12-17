# Hardware counters

## What it tells you
Two Pentium III performance counters sampled with the CPU, attributing cache line fills, branch misses, stalls or
float assists to functions, spans and source lines.

## When to reach for it
The finding `cache_misses`, `branch_mispredictions`, `float_assists` or `partial_register_stalls` points here, or
CPU sampling named a hot loop whose memory or branch behaviour you need to measure.

## Capture
`bin/xodk profile capture HOST --for counters --out before.xprof` records the cache preset and CPU samples.
`--counters branches`, `ipc`, `stalls`, `float` or `bus` selects other presets; `profile counters` lists events.
In VS Code sort the counter columns. Recording costs two counter reads per sample.

## Read it
![The compare output after the fix](../../../samples/perf_profiler/cache_misses/verify.png)

- Healthy: cache line fills per millisecond are low and the hottest function is not dominated by misses.
- A problem: high line fills or mispredictions on one function; the matching finding names the rate and function.
- Counts are global; per-sample attribution is statistical. With thread switches, other threads' counts are
  subtracted from preempted spans.
- Trap: xemu machines have no usable counters; `xodk doctor` reports it and the capture fails with the reason.

## Try it
[cache_misses](../../../samples/perf_profiler/cache_misses/README.md): a pointer-chasing loop fills cache lines
until the title packs the data.

## What to change
- Pack hot data densely and avoid large strides or pointer chasing.
- Make branches predictable or branchless; keep floating-point values normal.
- See [PERFORMANCE.md](../../../PERFORMANCE.md) sections 7 and 8.

## Needs and limits
Needs a console with performance counters and a current OXOS debugger: `xodk doctor` shows what this console
supports. `--samples` also needs the debugger; `--kernel-symbols` names kernel functions.

## For scripts and agents
`cpu.counters` holds `events`, `totals`, `seconds`, `perSecond`, `rates` (`unit`, `event`, `value` or `values`),
`functions` (`function`, `self`, `total`, `selfMilliseconds`, `totalMilliseconds`), `spans` and `frames`.
Thresholds: `cache_misses` needs 15000 line fills per ms; `branch_mispredictions` 10 per 1,000 instructions;
`float_assists` 1 per 1,000 instructions; `partial_register_stalls` 1 per ms. Counter units are events.
