gl_triangle
===========

![screenshot](screenshot.png)

OpenGL 1.5's two ways of sending vertices, side by side: a turning triangle in immediate mode (`glBegin`, `glColor3f`,
`glVertex3f`, `glEnd`) on the left, from client arrays (`glVertexPointer`, `glColorPointer`, `glDrawArrays`) on the right.
Each half has its own viewport, `glFrustum` projection and `glTranslatef`/`glRotatef` model-view; the depth test hides a
grey square where the triangle passes in front. SDL makes the window and the OpenGL context.

**Controls:** BACK (or Escape) ends the title. The frame rate goes to the debug output once a second.

Written for XODK, in place of nxdk-gles11's OpenGL ES 1.1 triangle sample (Ryzee119), whose code it does not use.
