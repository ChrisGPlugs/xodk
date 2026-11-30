saves
=====

![screenshot](screenshot.png)

Saves the dashboard knows, through `xodk::console::saves`: a player profile (name, level, score) kept in saves, each a
folder in `E:\UDATA\<title ID>\` with a `SaveMeta.xbx` naming it, so the dashboard's memory screen lists it under the
title's name and can delete it. The profile is a small text file in the save, written and read with C stdio. Text is drawn
with SDL_ttf; deleting asks first in an SDL message box.

**Controls:** D-pad up and down choose a save, left and right change the score; WHITE and BLACK change the level, START
the player's name; X makes a new save of the profile, Y writes it over the chosen save, A loads the chosen save, B deletes
it; BACK ends the title.

Written for XODK. Font: Roboto (Copyright 2011 The Roboto Project Authors,
[OFL-1.1](https://github.com/googlefonts/roboto-classic)), built into the XBE.
