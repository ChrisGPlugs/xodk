# Export

## What it tells you
A capture as a trace another tool can open: Chrome trace JSON, speedscope JSON or folded stacks for flame graph
viewers. It lets you take the profile out of VS Code without losing the stacks.

## When to reach for it
You need to share a capture with someone who does not have the extension, open it in a trace viewer, or
aggregate folded stacks in a script. Export is for CPU samples, spans and waits, not GPU or memory records.

## Capture
`bin/xodk profile capture HOST --for cpu --out before.xprof`, then:
```
bin/xodk profile export before.xprof --format chrome --out trace.json
bin/xodk profile export before.xprof --format speedscope --out profile.json
bin/xodk profile export before.xprof --format folded --out stacks.folded
```
Export reads the file and costs no console time.

## Read it
![The report after the fix](../../../samples/perf_profiler/cpu_hot_function/profile_after.png)

- Chrome trace: one event per span, wait and counter, with thread and process names; open it in a trace viewer.
- Speedscope: sampled profiles from CPU stacks, grouped by thread and source line.
- Folded stacks: one `a;b;c count` line per stack, for `flamegraph.pl` or similar.
- Trap: speedscope and folded need CPU samples in the capture; a quick capture without `--samples` exports
  spans only.

## Try it
[cpu_hot_function](../../../samples/perf_profiler/cpu_hot_function/README.md): export its capture and confirm the
hot stack appears in any of the three formats.

## What to change
- Export a capture with `--for cpu` or `--for counters` so source lines and stacks are present.
- Use Chrome trace for spans and waits on a timeline; speedscope or folded for stack analysis.
- See [cpu_sampling](cpu_sampling.md) for taking captures with stacks.

## Needs and limits
Export works on any `.xprof` file, console or xemu, with no console needed. Chrome trace includes spans, waits
and counters; speedscope and folded require CPU samples.

## For scripts and agents
`--format chrome|speedscope|folded` selects the output; `--out FILE` writes to a file instead of standard output.
Chrome trace events have `name`, `cat`, `ph`, `ts`, `dur`, `pid`, `tid`; speedscope has `$schema`, `shared.frames`,
`profiles` (`type`, `unit`, `startValue`, `endValue`, `samples`, `weights`); folded lines are
`frame;frame count`. Units: milliseconds in trace and speedscope timestamps; sample counts in folded.
