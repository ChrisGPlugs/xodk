gl_occlusion_queries
====================

![screenshot](screenshot.png)

Occlusion queries (ARB_occlusion_query) used two ways, their answers read a frame or more late so the CPU never waits.
- **Glare:** a low sun sets behind a stone wall while pillars circle it. Two queries count the sun disc's pixels on
  screen (depth test passing all, nothing written) and visible (against the scene); their ratio sets how bright the glow,
  streak, lens ghosts and veil are.
- **Occlusion culling:** 48 rings (1296 lit triangles each) stand behind the wall. After the wall, ground and pillars,
  each ring's bounding box is drawn inside a query with colour and depth writes off; a ring whose last answer counted no
  pixels is skipped. The boxes sit in one buffer object, 12 triangles each.
- **Never waiting:** `GL_QUERY_RESULT_AVAILABLE` first, `GL_QUERY_RESULT` only once it says yes. A query whose answer
  has not come is not started again and its last answer stands, so a ring coming out from behind the wall can appear a
  frame or two late.
- **On screen:** rings drawn and culled, answers not in yet, the sun's pixel counts, and the time culling saves: every
  two seconds two frames wait for the GPU on purpose (`glFinish`) to time the box queries with the rings they let
  through, then all 48 rings. xemu emulates each query slowly, so only a console's figures count.

- **The panel:** the figures, a switch for the culling and one for the outlines, and the buttons' hints are XODK UI's
  widgets drawn over the OpenGL frame (`ui::OpenOverlay`).

**Controls:** A turns the culling on and off, Y shows or hides the boxes' outlines (green drawn, red culled, seen through
the wall), BACK (or Escape) ends the title. A line of figures goes to the debug output once a second.

Written for XODK.
