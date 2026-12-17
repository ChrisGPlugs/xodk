# Draw calls

## What it tells you
What each OpenGL draw costs on the CPU, by part: state emission, staging, checks, vertex setup and the push
buffer block. It also shows the state each call site sends and the per-draw records on the NV2A.

## When to reach for it
The findings `immediate_mode_draws`, `state_resent_per_draw`, `combiner_setups_built`,
`client_arrays_staged`, `push_buffer_waits` or `staging_waits` point here, or the frame is CPU-bound with many
draws.

## Capture
`bin/xodk profile capture HOST --for draws --out before.xprof` (2 s with draw records and CPU samples). Open it
in VS Code and read the draw table. Draw records add about 1.7 µs per draw on a 1.4.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/draw_calls/profile_before.png)

- Healthy: grouped draws with a few calls per site and state groups sent only when they change.
- A problem: 20 or more immediate-mode draws a frame, or a state group sent by 80% or more of draws.
- `draws.bySite` names the call site and the groups it sends; `parts` adds up to the draw's CPU time.
- Trap: xemu counts draws and bytes, but its CPU microseconds are the host's; findings ignore those timings.

## Try it
[draw_calls](../../../samples/perf_profiler/draw_calls/README.md): immediate-mode strips and resent state fill
the frame until the title batches them in buffer objects.
[nv2a_pipeline](../../../samples/perf_profiler/nv2a_pipeline/README.md) shows combiner set-ups and NV2A findings.

## What to change
- Put static geometry in vertex buffer objects; use display lists or `glDrawRangeElements`.
- Group batches by material and state; send each state group once.
- See [PERFORMANCE.md](../../../PERFORMANCE.md) sections 5 to 7.

## Needs and limits
Draw records need OpenGL draws and a current OXOS debugger for samples. Works in xemu for counts and state;
`--draws` also records NV2A pipeline facts for `--frame` and the findings.

## For scripts and agents
`draws` has `count`, `perFrame`, `averageMicroseconds`, `elementsPerDraw`, `parts` (µs a draw),
`stagedKilobytesPerFrame`, `groupsSent` (share by group), `bySpan` and `bySite` (draws/frame, µs/frame, µs/draw,
sent shares, site).
Thresholds: immediate draws 20 a frame and 0.5 share or 0.5 ms a frame; state group share 0.8; combiner set-ups
4 a frame and 0.5 of draws; staged arrays 64 KB a frame or 0.5 ms a frame. Units: µs, KB, milliseconds.
