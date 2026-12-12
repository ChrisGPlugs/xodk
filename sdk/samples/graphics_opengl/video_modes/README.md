video_modes
===========

![screenshot](screenshot.png)

The video modes the console offers and what each costs.
- SDL lists every mode the AV pack and the dashboard's video settings allow (480i or 480p, 720p, 1080i; 50 Hz too on PAL);
  the display's XODK properties give widescreen and the AV pack, `xodk::console::settings` the video standard.
- Switching a mode, or 32-bit (A8R8G8B8, Z24S8) and 16-bit (R5G6B5, Z16) colour, makes the window and context again.
- On screen: the framebuffers' memory (`xodk::graphics::gpu::GetFramebufferBytes`), the frame time and the GPU's time for a
  frame with twelve blended full-screen layers, the work 16-bit colour speeds up.
- Circles stay round in every mode (the projection follows the TV's shape); gradients show 16-bit banding, which the
  console's dithering hides and xemu does not.

The HD modes need an HD AV pack and the dashboard's HD settings.

**Controls:** D-pad up and down choose a mode, A switches to it, X switches the colour depth, BACK ends the title. The
text, the list of modes and the button hints are XODK UI's widgets over the OpenGL frame (`ui::OpenOverlay`), closed
before each switch and opened again over the new mode.

Written for XODK.
