# Audio

## What it tells you
The APU's voices, stream buffering and DSP load, plus the CPU cost of software mixing and any time a stream runs
dry. It answers why audio takes frame time or clicks.

## When to reach for it
The findings `software_mixing_cost` or `stream_underruns` point here, or a worker thread sample share is high
with audio spans.

## Capture
`bin/xodk profile capture HOST --for quick --out before.xprof` records audio counters, marks and spans. Open it
in VS Code and read the Audio row, thread track and spans. Audio counters are always recorded; the cost is the
counters' share of the ring.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/audio_thread/profile_before.png)

- Healthy: voices stay inside the pool's limit, the stream buffer stays above a few milliseconds, and no dry
  marks appear.
- A problem: `audio.dryMarks` above zero or buffered milliseconds below 5 is `stream_underruns`; an `audio: SDL
  mix` span taking 4 ms or more a frame is `software_mixing_cost`.
- `audio` gives min, max, average and last for voices, buffered ms and DSP load (`dspLoadPermille`).
- Trap: a dry mark is recorded once per stream event, not per missed sample.

## Try it
[audio_thread](../../../samples/perf_profiler/audio_thread/README.md): SDL's software mixer takes frame time on a
worker thread until the title replaces the per-sample math and voice count.

## What to change
- Use APU voices or a voice pool instead of a software mixer; see `docs/audio.md` and
  [PERFORMANCE.md](../../../PERFORMANCE.md) section 10.
- Replace libm calls per sample with tables or stepped values.
- Feed streams earlier or raise their buffer.

## Needs and limits
Audio counters, marks and spans work on a console and in xemu for counts; times on xemu are the host's. DSP
load is available only where the hardware reports it.

## For scripts and agents
`audio` holds `voicesInUse`, `voicesTotal`, `streamBufferedMilliseconds`, `dryMarks`, `dspLoadPermille`, each a
describe object (`min`, `max`, `average`, `last`, `samples`). Spans have `selfMilliseconds`; marks count events
by name. Thresholds: mixing span 4 ms a frame; underruns 1 dry mark or under 5 ms buffered. Units: ms, count.
