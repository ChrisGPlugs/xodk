gl_water
========

![screenshot](screenshot.png)

A rippling lake mirroring the sky and the pillars standing in it.
- **Reflection:** the scene mirrored in the water's plane, drawn into a 512 x 256 BGRA texture through a framebuffer
  object, with the winding turned round, a clip plane at the water and the sun set under the mirrored matrix.
- **Ripples:** a texture shader's offset read (NV_texture_shader, `GL_OFFSET_TEXTURE_2D_NV`): signed offsets
  (`GL_DSDT8_NV`) on unit 0 move unit 1's read of the reflection.
- **Vertex program:** the screen place of each vertex of a fine grid (the NV2A has no projective offset read) and a
  Fresnel term; the combiners mix the reflection with the deep water's colour by it.
- 720p (when the console offers it), R5G6B5 colour with Z24S8 depth.

**Controls:** BACK ends the title. The frame time and each pass's GPU time (`gl::BeginPass`) go to the debug output
once a second.

Written for XODK. [`docs/effects.md`](../../../docs/effects.md) has the technique and its costs.
