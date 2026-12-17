# The profile view

Open any `.xprof` file in VS Code to read it visually. The view is a read-only editor: the numbers come from the
same report as `bin/xodk profile report`, so the verdict, findings and tables match the text report. The page starts
with the answer, then the timeline, then the detail tables.

## Summary panel

The top of the view shows the verdict line, the trust line, any capture-quality findings and the performance
findings ranked by the milliseconds a frame they cost. Each finding lists its call site and its fix. The summary
is the first thing to read in a capture; the panels below confirm it.

## Timeline

![Timeline with frame rows, GPU row, span tracks, waits and counters](../images/profile_view_timeline.png)

The timeline has a frame row (one bar a frame, red when over budget), a GPU row and per-pass GPU bars, each
thread's span tracks, waits, counters, marks and the log row. Wheel or W/S zooms, drag or A/D pans, double-click
or 0 shows the full capture, N/P jumps to the next or previous slowest frame. Hovering an item shows its numbers.
Clicking a slowest frame jumps to it and marks its spans, waits and marks.

## Tables

![Span, wait and draw tables in the profile view](../images/profile_view_tables.png)

The tables list slowest frames, spans by self time, waits, GPU passes, draw calls by call site, counters and file
calls. **Tables follow zoom** summarizes the visible timeline range. **Compare with…** picks another capture and
shows the two side by side with the change, the open capture as before and the picked one as after; **Flame diff**
colours the flame graph by the change in self samples a frame.

## CPU sampling

![Flame graph, call tree and source lines](../images/profile_view_calls.png)

With CPU samples the view draws a flame graph per thread, a call tree, source lines with inclusive and self time,
and a span durations histogram with selectable buckets. Clicking a function opens **Disassemble a function**: the
instructions with their samples and counter deltas, source lines and inlined functions, with **only instructions
with samples** filtering the table.

## Threads, counters and audio

![Run lanes, waits and the Audio row](../images/profile_view_audio_run_lanes.png)

With switch records the view shows exact run lanes per thread and splits each span into running and not running
time. Blocking waits appear as their own rows and tables. With hardware counters the function, span and source-line
tables gain counter columns, the timeline gains a counter row and a table sorts by the first event; **Compare
with…** includes per-frame and per-span counter rows. The Audio row plots voices, stream buffering and DSP load
with dry marks.

## Memory

![Memory map legend and pie chart](../images/profile_view_memory.png)

The memory map shows the physical-memory blocks at the latest snapshot as a one-column legend beside a pie chart,
with the numbers under it. The change since the first snapshot is included. Allocation call sites, churn and the
largest resources appear in their tables.

## GPU frame and NV2A

The GPU frame panel lists the captured frame's passes, most expensive draws and call sites with pixels and GPU
time, overdraw and frame replay pictures (step with [ and ], click a picture to follow its draw). With draw
records, the **Findings** table lists the NV2A pipeline facts (dead stages, unused textures, long set-ups,
anisotropy, depth culling, unmeasured draws and mesh facts) with call sites, pixels and GPU time, followed by
render targets, combiner set-ups, programs, sampling and geometry tables. **Profile What-if** measures GPU
switches in a panel of its own; the profile view's summary panel carries the same findings as the report.

## Keys

| Key | Action |
|---|---|
| W / S, wheel | Zoom the timeline in or out. |
| A / D, drag | Pan the timeline. |
| 0, double-click | Show the whole capture. |
| N / P | Next or previous slowest frame. |
| [ / ] | Previous or next frame replay picture. |
| / | Focus the search box. |

## Neighbouring views

**Profile Live** follows a running title's frame summaries without stopping it and draws a rolling graph with the
budget line; **Pause and capture** stops the stream and opens what the ring holds. The live graph reads the frame
summary ring, so it needs a current OXOS debugger. The What-if panel and **Compare with…** run the same backend as
the commands; see [what_if](features/what_if.md) and [compare_and_check](features/compare_and_check.md).
