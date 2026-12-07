gl_stencil
==========

![screenshot](screenshot.png)

The stencil buffer and user clip planes in one room: a torus and a box move under a lamp, and a mirror hangs on the back
wall. The window asks for 8 stencil bits (`SDL_GL_STENCIL_SIZE`), which gives a Z24S8 depth-stencil buffer.
- **Shadow volumes:** each frame the CPU finds each mesh's silhouette as the lamp sees it and extrudes it away from the
  lamp. The room is drawn in ambient light, the volumes count into the stencil buffer (colour and depth writes off), and
  the lamp's light is added where the count is 0.
  - **Z-pass** counts the volume faces in front of each pixel: no caps, but wrong once the near plane or a clip plane cuts
    a volume.
  - **Z-fail** counts those behind it: the volume needs its caps (the lit triangles, and their copies pushed away), and it
    stays right however the volume is cut. It is the default.
  - The NV2A has one stencil state, so each face set is its own pass (cull front, then back), increments first.
- **The mirror:** its quad sets stencil bit 7; the room is drawn again through a reflection about the mirror's plane, only
  where that bit is set, with its own shadows counted above the bit. A clip plane (`glClipPlane`) cuts away what lies
  behind the mirror: switch it off and a pillar outside the room shows in front of the reflection. Depth and stencil are
  then cleared together and the room is drawn as seen, the glass's depth first.
- **Complexity view:** every fragment the frame draws, counted with `GL_INCR` and the depth test off (the geometry twice,
  for its ambient and lamp passes, and both faces of the volumes), then each pixel coloured by its count, dark blue for 1
  to white for 8 or more.
- **Z-cull:** the NV2A rejects hidden pixels early only while the stencil test's fail operation is `GL_KEEP`
  ([`PERFORMANCE.md`](../../../PERFORMANCE.md), section 4). Every pass here keeps it: the volumes use the depth-fail or
  depth-pass operations, the mirror's mark `GL_REPLACE` on depth pass, and the counted passes test with `GL_EQUAL` or
  `GL_ALWAYS`.

After the first frames it checks that the floor in the torus's shadow is darker than a lit spot and that the mirror shows
the room, and prints PASS or FAIL to the debug output.

**Controls:** A switches the complexity view, X between z-pass and z-fail, Y the clip plane; BACK (or Escape) ends the
title. The frame rate goes to the debug output once a second.

Written for XODK. Font: Roboto (Copyright 2011 The Roboto Project Authors,
[OFL-1.1](https://github.com/googlefonts/roboto-classic)), built into the XBE.
