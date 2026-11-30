gl_lighting
===========

![screenshot](screenshot.png)

OpenGL 1.5's fixed-function lighting and fog: a torus turns above a floor, lit by a white directional light and an orange
point light circling it that falls off with distance (`glLightf` attenuation).
- The torus (client arrays of positions and normals) adds a white specular after its diffuse (`GL_SEPARATE_SPECULAR_COLOR`).
- The floor (immediate mode) is a grid of small quads, so the point light's pool shows (lighting is per vertex), and fades
  into blue-grey linear fog.
- The light's marker is an unlit point (`glPointSize`).

**Controls:** BACK (or Escape) ends the title. The frame rate goes to the debug output once a second.

Written for XODK.
