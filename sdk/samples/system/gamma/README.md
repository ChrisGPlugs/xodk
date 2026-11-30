gamma
=====

![screenshot](screenshot.png)

What the GPU's gamma ramp does to the picture on its way to the TV, without touching a pixel. Red, green and blue gradients
are drawn once; then the ramp cycles through curves, one a second (linear, gamma corrections, tone maps, inverse, single
channels), and fades: a mix towards a colour, and a cinematic fade between two sets of black and white levels, each out and
back over two seconds, linearly or smoothly, one step per vertical blank. The debug screen names each. No controls.

- A ramp fade costs no drawing, so heavy overdraw keeps its frame time; but it covers the whole picture, HUD included, and
  is set by the CPU, best in the vertical blank.
- A curve other than a straight line leaves fewer colours: tone mapping is of little use with 8 bits a channel.

Merges nxdk's [gamma](https://github.com/XboxDev/nxdk/tree/master/samples/gamma) and
[gamma-fade](https://github.com/XboxDev/nxdk/tree/master/samples/gamma-fade) samples by Jannik Vogel (2020), whose notes
the points above sum up, rewritten on XODK's C++ API. nxdk's samples are MIT, as nxdk (THIRD_PARTY.md); so is XODK's
version.
