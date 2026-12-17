# Compare and check

## What it tells you
Whether a change helped: two captures side by side with the change and its percentage, and pass/fail limits for
a build script. It keeps before and after from being judged by eye.

## When to reach for it
After a fix, to confirm the targeted metric improved and frames did not regress; in a build script or CI to fail
when frames, spans or counters exceed limits.

## Capture
Capture before and after with the same preset:
`bin/xodk profile capture HOST --for quick --out before.xprof` and again after with `--out after.xprof`. Then
run `bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof` or **Compare with…** in VS Code.
Add `--expect "span:waves<2ms"` to assert the fix and `--fail-on-regression` to fail on frame or pass regressions.
The capture cost is the same as either capture.

## Read it
![The compare output after the fix](../../../samples/perf_profiler/draw_calls/verify.png)

- Healthy: the targeted measure improves beyond 5% and frame times do not regress.
- A problem: a regression row is worse; differences under 5% are within run-to-run noise, so capture again.
- `compare` warns when the captures' options differ; compare only captures taken with the same options.
- Trap: code layout alone moves copy-bound timings between builds; compare interleaved runs (A, B, A, B).

## Try it
Every sample's verify step compares its before and after captures; start with
[draw_calls](../../../samples/perf_profiler/draw_calls/README.md).

## What to change
- Change one thing, rebuild, capture with the same options, compare.
- Use `profile check after.xprof --max-frame-ms 16.7 --p99-ms 20 --max-over-budget 5` to fail a build; limit
  forms are `--span NAME=MS` and `--counter NAME=VALUE`. Put limits in `profile_limits.json` beside the title or
  pass `--limits FILE`; `--baseline before.xprof --max-regression 5` checks a regression.
- See [PERFORMANCE.md](../../../PERFORMANCE.md) section 1 for measurement rules.

## Needs and limits
Compare works on any two `.xprof` files; check needs no console. xemu captures compare counts and static facts,
not timings. Limits are passed on the command line or in `profile_limits.json`.

## For scripts and agents
`profile compare --json` prints rows `section`, `name`, `a`, `b`, `unit`, `status`; `--expect` rules are
`span:NAME<MS`, `frames:average|longest|p99<MS`, `pass:NAME<MS`, `counter:NAME<N`, `overdraw<X` and
`allocations:outstanding<KB`. `profile check` exits 1 and prints failed limits as JSON `{limit, name, actual,
maximum, unit}`. Report keys per page: frames and spans. Thresholds
for noise: 5% run-to-run. Units: ms, KB, %, events.
