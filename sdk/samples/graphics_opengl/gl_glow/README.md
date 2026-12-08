gl_glow
=======

![screenshot](screenshot.png)

Neon bars that glow, gathered small and added once.
- The neon bars alone go into a quarter-size BGRA texture (the pillars first as depth only, so they hide the glow).
- Blurred across into an eighth-size texture, then down: four bilinear taps a pass, averaged by the register combiners.
- One quad adds the wide blur and the quarter-size core over the 16-bit screen in a single pass.
- 720p (when the console offers it), R5G6B5 colour with Z24S8 depth.

**Controls:** A turns the glow off and on, BACK ends the title. The frame statistics, with each pass's GPU time
(`gl::BeginPass`), go to the debug output once a second.

Written for XODK. [`docs/effects.md`](../../../docs/effects.md) has the technique and its costs.
