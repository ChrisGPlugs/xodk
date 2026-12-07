gl_frame_pacing
===============

![screenshot](screenshot.png)

Holding a steady 60 or 30 frames a second, and finding what keeps a frame from it ([`PERFORMANCE.md`](../../../PERFORMANCE.md),
sections 1 and 3). Two loads the pad changes: full-screen blended nebula layers (GPU fill) and a swarm of objects the CPU
moves and writes into a buffer object each frame, drawn in one call (CPU work).
- **On screen:** the CPU's time for a frame, the GPU's, the swap's wait for the vertical blank (spare time), the CPU's
  waits for the GPU (the sync below, push buffer room from `gpu::GetPushBufferStatistics`), vertical blanks missed and
  what bounds the frame; a graph of the last frames (a bar each, red when it missed its blank; CPU and GPU lines).
- **GPU time from fences:** `gpu::InsertFence` before and after the frame's draws; a thread above the drawing thread's
  priority checks them every millisecond (`gpu::HasPassed`, a memory read) and notes when each passed.
- **Steady rate:** swap interval 1 for 60 fps, 2 for a steady 30 (50 and 25 at 50 Hz) instead of a rate jumping between
  them. XODK's OpenGL triple-buffers, so the CPU builds a frame while the GPU draws the one before.
- **Sync modes (A):**
  - three buffer objects used in turn, each written once the NV_fence set after the swap of the frame that last drew
    from it has passed (`glFinishFenceNV`): the write never waits;
  - one buffer object rewritten each frame: `glMapBuffer` waits until the GPU has drawn the last frame from it;
  - `glFinish` each frame: the CPU waits for the frame it has just submitted, so CPU and GPU take turns.
- The HUD's text goes into two textures in turn for the same reason, as grey with alpha (half of RGBA).

xemu draws on the PC's GPU and is bound by its own vertical blank: measure on a console.

**Controls:** D-pad up and down change the layers, left and right the objects; A changes the sync mode, Y switches 60 and
30 fps, BACK (or Escape) ends the title. A line a second goes to the debug output.

Written for XODK. Font: Roboto (Copyright 2011 The Roboto Project Authors,
[OFL-1.1](https://github.com/googlefonts/roboto-classic)), built into the XBE.
