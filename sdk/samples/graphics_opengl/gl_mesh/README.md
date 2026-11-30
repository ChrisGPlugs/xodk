gl_mesh
=======

![screenshot](screenshot.png)

The gpu_mesh sample in OpenGL 1.5: the textured "XODK" tumbles, lit per vertex by one white point light with a specular
highlight (fixed function) and textured with `GL_MODULATE`. Vertices and indices live in buffer objects (`glBufferData`
once, `glDrawElements` every frame); the 256 x 256 texture has mipmaps (`GL_GENERATE_MIPMAP`), its texel coordinates
scaled to 0 to 1 by the texture matrix. The overlay shows the frame count and rate. For the first ten seconds the model
holds the gpu_mesh sample's pose, so captures of the two compare.

**Controls:** A (or Space) holds the pose again or lets it go, BACK (or Escape) ends the title.

Written for XODK. It draws the gpu_mesh sample's `verts.h` and `texture.h` (graphics_gpu/gpu_mesh), XODK's own model and texture.
