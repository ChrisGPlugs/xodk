gl_particles
============

![screenshot](screenshot.png)

Particles as point sprites (ARB_point_sprite): a fountain of sparks that bounce and cool from white to red, over rising smoke.
- **One vertex a particle:** `GL_POINTS` from client arrays of positions and colours.
- **Sprites:** `GL_COORD_REPLACE` on unit 0 runs a soft dot texture across each point (the NV2A replaces units 0 and 3 only).
- **Size:** `glPointParameterfv(GL_POINT_DISTANCE_ATTENUATION)` shrinks points with distance, up to 63 pixels.
- **Blending:** sparks add their light, smoke blends; neither writes depth.

**Controls:** BACK (or Escape) ends the title. The frame rate goes to the debug output once a second.

Written for XODK.
