gl_skinning
===========

![screenshot](screenshot.png)

Matrix-palette skinning in an ARB vertex program: eight tentacles sway on the sea floor, a wave running up each one.
- **Static mesh:** one tapering tube in buffer objects, sent once; the CPU never touches a vertex.
- **Bones:** four a tentacle, each vertex blended between two (weights and bone numbers in generic attributes 1 and 6).
- **Palette:** each frame, the bones' matrices go in as 12 `program.local` parameters; `ARL` picks a vertex's bones.
- **Lighting:** per vertex on the blended normal, coloured from base to tip.

**Controls:** BACK (or Escape) ends the title. The frame rate goes to the debug output once a second.

Written for XODK.
