video_player
============

![screenshot](screenshot.png)

MPEG clips full screen with sound through `xodk::media::video`: MPEG-1 or MPEG-2 video (main profile, 4:2:0, progressive
or interlaced) with MP2 or MP3 sound, the picture turned into RGB on the GPU. It lists the `.mpg` files in `D:\clips` and
plays the one chosen, letterboxed, cropped or stretched; afterwards it shows decode, upload and present times, frames per
second, frames skipped and the picture's drift from the sound. The menu is XODK UI's widgets (`ui::Open`: a list, a
switch for the sound, button hints), read with gamepad button events; a clip plays over them on the same GPU.

- **Clips:** the build makes six with ffmpeg from its own test patterns and tones (without ffmpeg it still builds and says
  it has none): colour bars, a 720p test pattern, a Mandelbrot zoom with MP3 sound, a sync test flashing and beeping once a
  second, and in MPEG-2 interlaced colour bars and a 720p test pattern.
- **Not played:** MPEG-2 in 4:2:2 or 4:4:4, scalable MPEG-2, AC-3, DTS or LPCM sound (the screen says so).

**Controls:** D-pad up and down choose a clip, A plays it, B stops it, X switches letterbox, crop and stretch, Y turns the
sound on or off, START ends the title. While a clip plays, the L and R triggers seek back and forward 5 minutes and the
D-pad left and right 1 minute (`video::PlayOptions::control`); each seek prints the new position to the debug output.

- **Your own clips:** put `.mpg` files into `build/xbox/clips/` before `make iso`. To convert a film:
  `ffmpeg -i film.avi -c:v mpeg2video -b:v 8M -bf 2 -c:a mp2 -b:a 224k -f vob film.mpg`.

The screenshot shows *Big Buck Bunny* (© 2008 Blender Foundation, [peach.blender.org](https://peach.blender.org),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/)) converted to 720p MPEG-2 that way; the film is not part of the
sample.

Written for XODK.
