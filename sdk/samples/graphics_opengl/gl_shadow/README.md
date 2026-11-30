gl_shadow
=========

![screenshot](screenshot.png)

Shadow mapping with framebuffer objects and depth textures (EXT_framebuffer_object, ARB_depth_texture, ARB_shadow): a
torus and four pillars cast shadows on a floor and on each other under a circling light. Three passes a frame:
1. the depth from the light into a 512 x 512 depth texture, through a framebuffer object with no colour buffer
   (`glPolygonOffset` keeps surfaces from shadowing themselves);
2. the scene from the camera in ambient light;
3. the light's colour added through the shadow map (`GL_COMPARE_R_TO_TEXTURE`: 1 where the light reaches, 0 in shadow).

Matrices from `xodk::math`. After the first frames it checks that the floor in the torus's shadow is darker than a lit spot
and prints PASS or FAIL to the debug output.

**Controls:** BACK (or Escape) ends the title.

Written for XODK.
