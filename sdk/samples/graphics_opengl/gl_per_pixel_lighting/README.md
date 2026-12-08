gl_per_pixel_lighting
=====================

![screenshot](screenshot.png)

Diffuse and specular light for every pixel from a normal map: a tiled torus over a tiled floor, a warm light circling them.
- **Vertex program** (ARB_vertex_program): the light's vector and the half vector in each vertex's tangent space, the
  light's falloff in the primary alpha.
- **Register combiners** (NV_register_combiners2, all eight stages with per-stage constants): N.L and N.H from the normal
  map, the specular power 16 by squaring four times, gloss from the normal map's alpha.
- A normalization cube map makes the light's vector a unit vector per pixel.
- 720p (when the console offers it), R5G6B5 colour with Z24S8 depth.

**Controls:** BACK ends the title. The frame time and each pass's GPU time (`gl::BeginPass`) go to the debug output
once a second.

Written for XODK. [`docs/effects.md`](../../../docs/effects.md) has the technique and its costs.
