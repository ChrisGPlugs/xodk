video_on_mesh
=============

![screenshot](screenshot.png)

An MPEG clip as the texture of 3D objects in OpenGL: a television's screen, a spinning cube and a waving flag all show it,
looping with its sound.
- **Decoding:** `video::NextFrame` decodes the clip picture by picture.
- **Texture:** `video::DrawFrameToTexture` converts each new picture to RGB on the GPU into one OpenGL texture of the
  picture's size (BGRA, linear since its sides are not powers of two); every object draws with it.
- **Sound and timing:** `video::StartSound` plays the clip's sound on the player's own voice; `video::GetSoundSeconds` is
  the clock the pictures follow, and `video::Rewind` at the end starts picture and sound again together.
- **Flag:** a grid waved on the CPU each frame, drawn from client arrays and lit per vertex from both sides.
- **Clip:** made by the build with ffmpeg from its own formulas (a plasma with rings and a circling ball, a plucked
  arpeggio), 8 seconds of 320 x 240 MPEG-1 with MP2 sound. Without ffmpeg it still builds and shows a checkerboard.

**Controls:** BACK (or Escape) ends the title. The frame rate and the clip's pictures a second go to the debug output once
a second.

The screenshot shows 8 seconds of *Big Buck Bunny* (© 2008 Blender Foundation, [peach.blender.org](https://peach.blender.org),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/)) scaled to 320 x 240 MPEG-1 as the clip; the film is not part of
the sample.

Written for XODK.
