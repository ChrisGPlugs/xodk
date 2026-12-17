# CPU sampling

## What it tells you
Which functions and source lines the CPU executes, with samples taken on a timer. The call tree, flame graph and
source lines turn "the frame is CPU-bound" into a title line.

## When to reach for it
The findings `hot_function`, `hot_line` or `kernel_time` point here, or a span is too coarse to name the line.

## Capture
`bin/xodk profile capture HOST --for cpu --out before.xprof` (5 s at 1000 samples a second). In VS Code open the
capture and read the call tree, flame graph and source lines. Sampling costs about 2% of CPU.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/cpu_hot_function/profile_before.png)

- Healthy: samples spread over the frame's real work and no one function or line takes 30% or more.
- A problem: the top self function or title line carries 30% or more; `hot_function` or `hot_line` names it.
- Healthy kernel share is small; 10% or more names `kernel_time`.
- Trap: stacks cut short at the top undercount inclusive times. The capture raises the scan depth when over 5%
  of the first second's samples are cut, and trust reports any that remain.

## Try it
[cpu_hot_function](../../../samples/perf_profiler/cpu_hot_function/README.md): one hot function appears at the top
until the title replaces the per-element work.

## What to change
- Replace per-element libm or `double` work with tables or integer steps; see
  [PERFORMANCE.md](../../../PERFORMANCE.md) section 7.
- Move per-vertex work into vertex programs, and loads onto a worker thread.
- Disassemble the hot function in VS Code to see which instruction carries the samples.

## Needs and limits
CPU samples need a current OXOS debugger: `xodk doctor` shows what this console supports. Take timing captures on
a console; xemu samples the host CPU. Name kernel functions with `--kernel-symbols`.

## For scripts and agents
`cpu.samples`, `cpu.hz`, `cpu.dropped`, `cpu.self`, `cpu.total` (`function`, `samples`, `share`), `cpu.callTree`,
`cpu.titleLines`, `cpu.hottestLines` (`line`, `milliseconds`, `share`, `thread`), `cpu.levels` and `cpu.threads`.
Thresholds: `hot_function` and `hot_line` need a share of at least 0.3 (and 50 samples for a function);
`kernel_time` needs a kernel share of at least 0.1.
