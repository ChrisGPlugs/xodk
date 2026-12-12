gl_fill_rate_lab
================

![screenshot](screenshot.png)

The NV2A's speed features from [`PERFORMANCE.md`](../../../PERFORMANCE.md), switched live over one fill-heavy scene, with
the GPU's time for each setting on screen. Sixteen large textured panels overlap about ten deep at 720p (640 x 480 without
the HD modes), with a backdrop behind them.
- **Draw order:** front to back, the GPU rejects hidden pixels before texturing them (Z-cull), the backdrop drawn last;
  or back to front.
- **Z-cull:** on, or off with `xodk::graphics::gl::SetDepthCullingEnabled(false)`, for measuring what it saves (titles
  leave it on).
- **Depth buffer:** 24-bit (Z24S8) or 16-bit (Z16, never culled).
- **Colour:** 32-bit or 16-bit (R5G6B5), half the bytes for each pixel.
- **Multisampling:** off, 2x or 4x. Without the memory for it, the settings stay as they were and the screen says why.
- **Colour tiles:** the window's colour buffers in the GPU's tiles (`gpu::SetColorTilesEnabled`) or not; multisampled
  colour is never tiled.
- **Vertex data:** floats (36 bytes a vertex) or shorts and bytes the GPU reads as they are (16 bytes), in buffer objects.
- **Measured:** the scene from an idle GPU to `glFinish` after its last draw (not the widgets or the swap), averaged over
  half a second; the last settings tried stay listed with their times, and the debug output gets a line a second.
- Depth buffer, colour, multisampling and colour tiles make the window and the context again.
- The figures, the settings (a list with switches and choices between arrows) and the buttons' hints are XODK UI's
  widgets drawn over the OpenGL frame (`ui::OpenOverlay`); they close with the context and open again over the new one.

**xemu ignores tiles and Z-cull** and draws on the PC's GPU: its times say nothing. Compare settings on a console.

**Controls:** D-pad up and down choose a setting, left, right or A change it, BACK ends the title.

Written for XODK.
