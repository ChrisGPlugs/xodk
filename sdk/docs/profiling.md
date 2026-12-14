# Profiling a title

XODK's profiler shows where a title's time goes, frame by frame, on a console running at speed: the title's own spans,
the SDK's frames and waits, the GPU's time for each frame and pass, counters and marks. The title records into a ring of
its own memory; `xodk profile` on the PC reads the ring through the console's debugger (OXOS's `oxos_gdb`) and reports
it. Judge timings on a console: xemu runs the recorder too, but its times are the PC's (and its GPU writes no times).

## In the title

`<xodk/profile/profile.hpp>` (in `<xodk.hpp>`; C: `<xodk/profile/profile.h>`):

```cpp
#include <xodk.hpp>

namespace profile = xodk::profile;

void RunFrame()
{
    {
        XODK_PROFILE_SCOPE("simulate");        // a span on this thread's track, to the end of the block
        Simulate();
    }
    {
        XODK_PROFILE_SCOPE("draw world");
        DrawWorld();
    }
    profile::Count("enemies", enemies.size());  // a value over time
    if (player.hit)
        profile::Mark("hit", player.health);    // a moment
    SDL_GL_SwapWindow(window);                  // the SDK ends the frame and records the swap's wait
}
```

- **Off by default.** Until recording starts, each probe is one test of a flag (4 cycles for a span's two probes on a
  1.4). Recording, a span costs about 500 cycles (0.7 microseconds): each event is a new 32-byte line of a ring far
  larger than the cache, written to memory with streaming stores so the title's own data stays cached. 100 spans a frame
  cost about 0.07 ms. Spans are fine around functions, passes and batches; not around each triangle or vertex.
- **Starting:** `xodk profile capture` asks a running title to record at its next frame, so most titles never call
  anything but their spans. A title can also call `profile::Start()` itself (to record its start-up, say) and
  `profile::Stop()`. `profile::GetStatistics()` counts the events and frames recorded.
- **The ring:** 2 MB by default (`profile::Settings::ringBytes`, or `--ring-bytes` with the capture), 65 536 events of
  32 bytes; the oldest are overwritten first, so a capture holds the last seconds (a few thousand events a second at
  60 fps with a handful of spans a frame: about 10 s). Made when recording first starts; nothing before.
- **Names are string literals:** the ring keeps their addresses, and the PC reads the text from the console's memory.
- **Threads:** each event records its thread; spans from a worker thread go on that thread's track.
- **Frames:** OpenGL's swap (`SDL_GL_SwapWindow`), the canvas's and SDL's renderer's present end the frame; a title
  that shows frames another way calls `profile::EndFrame()` after each.

What the SDK records by itself while recording:

| Event | Where |
|---|---|
| each frame, with free memory and the GPU heap's use | OpenGL's swap, the canvas, SDL's renderer |
| the swap's wait (for the vertical blank and a free back buffer) | the same |
| waits for push buffer room | every client of the GPU |
| waits for staging-ring room (client arrays copied faster than the GPU reads them) | OpenGL's draws |
| the GPU's time for each frame and each pass | the frame statistics (`<xodk/graphics/gl/frame_statistics.hpp>`, with `gl::BeginPass`) |

## On the PC

```sh
bin/xodk profile capture HOST --seconds 5 --symbols build/bin/main.exe
bin/xodk profile report profile-20261214-170512.xprof
bin/xodk profile report profile-20261214-170512.xprof --json
```

- `capture HOST` finds the recorder in the running title through the symbols of its `main.exe` (the title being
  profiled, from its `build/bin/`), asks it to record (unless it does already), waits `--seconds`, reads the ring
  (the title pauses once, under two seconds for 2 MB) and writes a `.xprof` file (JSON: the events, their names, the
  clock, the title and console). `--keep-recording` leaves the title recording; a capture that started the recording
  stops it otherwise.
- `report FILE` prints the frames (average, longest, the slowest with their times), the GPU's frames and passes, each
  span's calls, total and self time a frame (self: without its child spans), the waits, counters and marks.
  `--json` gives the same for scripts and agents.
- VS Code's extension opens `.xprof` files in its own timeline view (coming next).

## What a capture costs and shows on a console

On a 1.4 at 640 x 480 (`tests/profile`): a 5-second capture read 300 frames and 3 004 events over the network in one
pause of the title, with the GPU's time for each frame and pass, the span, the swap's wait, the counters and the
marks. Recording a span costs about 500 cycles, nothing measurable when off.

## Limits

- The recorder needs OXOS's debugger to be read (`oxos_gdb`); without one, profile with the frame statistics' lines.
- The GPU's per-pass times come from the frame statistics: a title that times no passes shows the GPU's frame time
  only.
- Call stacks (where in the code a span's time goes) come later, with a sampler in OXOS's debugger.
