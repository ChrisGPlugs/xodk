gl_post_effects
===============

![screenshot](screenshot.png)

Full-screen effects after the scene: a colonnade at dusk with a fire between its rows is drawn through a framebuffer object
into a colour texture and a depth texture, then:
- **Depth of field:** the picture is shrunk to a sixteenth in one pass (four taps on four units, averaged by the register
  combiners), blurred across and down at that size, and mixed with the sharp one on the way to the screen. The combiners
  read each pixel's depth from the depth texture (sampled without a compare, its top 8 bits come as alpha) and turn its
  distance from the focus into the blurred picture's share.
- **Heat haze:** a quad over the fire reads the picture through an `NV_texture_shader` offset stage
  (`GL_OFFSET_TEXTURE_2D_NV`, the NV2A's bump-environment read): unit 0 holds scrolling `GL_DSDT8_NV` offsets, unit 1 reads
  the picture moved by them (in texels: the picture's sides are not powers of two), unit 2 a mask that fades the edges.
- **GPU cost:** each pass is timed on one frame in eight (`glFinish` around it) and shown on screen. Nothing is read back
  by the CPU; render targets are made at start-up, as BGRA.

**Controls:** A cycles the effects (none, depth of field, heat haze, both), the left stick or the D-pad moves the focus,
X shows the blur amount each pixel gets, BACK ends the title. The effects, the focus, the frame rate and the pass times
are in a panel of XODK UI's widgets (switches, a slider, hints) over the OpenGL frame (`ui::OpenOverlay`); the frame
rate and the pass times go to the debug output once a second too.

Written for XODK.
