gl_envmap
=========

![screenshot](screenshot.png)

A chrome torus reflecting a sky, and a bloom.
- **Reflection:** the sky is a cube map (ARB_texture_cube_map) made at start-up, a sunset over a checkered plain, drawn
  behind everything; the torus samples it with `GL_REFLECTION_MAP` coordinates, turned into the world by the texture matrix.
- **Bloom:** the scene is drawn into a texture through a framebuffer object (EXT_framebuffer_object), its bright parts kept
  with a `GL_COMBINE` subtract, shrunk, blurred across and down, and added over the scene: the base of every full-screen
  effect.

**Controls:** the left stick turns the camera (it turns by itself when the stick rests), A turns the bloom on and off, X
shows the blurred light alone, BACK ends the title. The frame rate goes to the debug output once a second.

Written for XODK.
