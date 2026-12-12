sdl_game
========

![screenshot](screenshot.png)

A small, complete 2D title to start from: catch falling gems for points, dodge rocks, which cost a life. Laid out to be
copied: a state machine (title screen, play, pause menu, game over), a fixed 1/60 s timestep, sprites made at start-up from
pixel functions into SDL textures, score and lives with SDL_ttf, and SDL_mixer playing synthesised sound effects and music
streamed from the disc. The button hints and the pause menu are XODK UI's widgets over SDL's frame (`ui::OpenOverlay`,
`ui::DrawHints`, `ui::DrawMenu`).

**Controls:** the left stick or the D-pad moves the catcher, A starts, START pauses (the D-pad and A choose in the menu),
BACK on the title screen ends the title.

Written for XODK. Music: "Cyberpunk Moonlight Sonata" by Joth
([OpenGameArt](https://opengameart.org/content/cyberpunk-moonlight-sonata), CC0-1.0), in the disc's `music` folder. Font:
Roboto (Copyright 2011 The Roboto Project Authors, [OFL-1.1](https://github.com/googlefonts/roboto-classic)), built into
the XBE.
