neon_alley
==========

![screenshot](screenshot.png)

XODK's tech demo: a rain-slicked alley at night, made at start-up from nothing but code and a font.
- **Content:** textures (cobblestones, bricks, metal, their normal maps, a normalization cube map, raindrop ripples, neon
  signs from SDL_ttf's glyphs and stroked tubes, the banners' prints) made on a loading thread behind a neon splash; street
  and walls in vertex buffers, props in display lists.
- **Effects:** per-pixel lighting from ARB_vertex_program and all eight NV_register_combiners stages; shadow maps from the
  lamp and the lightning; rippling puddle reflections; occlusion queries dimming the lights' halos; banners and rain in
  vertex programs; steam and mist; lightning with thunder; a "Built with XODK" sign that ignites the first time it is seen.
- **Sound:** synthesised as it plays; music streamed from the disc through SDL_mixer.
- **Video:** 720p by default (or 480p with 4x multisampling, or 1080i), 16-bit colour; 720p and 1080i need an HD AV pack
  and the dashboard's HD settings.

**Controls:** the left stick flies (the right trigger speeds it up), the right stick looks, A steps through the render
modes from wireframe to full beauty, B pauses the animation, D-pad right calls a lightning strike, START opens the options
(video mode, volumes, effects; saved with `xodk::console::saves`), BACK ends the title. The options are XODK UI's
widgets over the OpenGL frame (`ui::OpenOverlay`: a list with switches, sliders and selectors, and hints) in the HUD's
colours and font, set through the theme.

Written for XODK. Music: "Cyberpunk Moonlight Sonata" by Joth
([OpenGameArt](https://opengameart.org/content/cyberpunk-moonlight-sonata), CC0-1.0), in the disc's `music` folder. Font:
Roboto (Copyright 2011 The Roboto Project Authors, [OFL-1.1](https://github.com/googlefonts/roboto-classic)), built into
the XBE.
