gl_bump
=======

![screenshot](screenshot.png)

Dot3 bump mapping with NV_register_combiners: a cube of bumpy tiles turns under a circling white light, each pixel lit by
its own normal. Unit 0 holds a normal map, unit 1 the tiles' colours (both made at start-up). The light's direction goes in
as the vertex colour, turned into each face's tangent frame on the CPU; general combiner 0 takes the dot product with the
normal map, combiner 1 multiplies the colours by it and adds a little ambient, the final combiner passes it on.

**Controls:** BACK (or Escape) ends the title. The frame rate goes to the debug output once a second.

Written for XODK.
