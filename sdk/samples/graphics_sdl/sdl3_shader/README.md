sdl3_shader
===========

![screenshot](screenshot.png)

SDL3 and `xodk::graphics::shader` on one screen: SDL's renderer draws a scene into a render target; the title calls
`SDL_FlushRenderer` and draws that texture itself as a waving flag (vs.1.1: a triangle wave with `frc` and `m4x4`; ps.1.1:
colour on the crests, sepia in the troughs with `dp3`, `lrp`); then SDL draws text over it. The texture's address, pitch
and format come from the NV2A renderer's properties (`XODK.texture.gpu_address`, `XODK.texture.gpu_pitch`,
`XODK.texture.gpu_format`); the renderer sends its state again when it next draws. At frame 60 it reads pixels back and
prints PASS or FAIL to the debug output. No controls.

Written for XODK.
