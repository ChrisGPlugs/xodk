# Video files

`xodk::media::video` (`xodk/media/video.hpp`) plays `.mpg` files.

## Formats

| | Played | Not played |
|---|---|---|
| container | MPEG-1 or MPEG-2 program streams | |
| video | MPEG-1; MPEG-2 main profile 4:2:0, progressive or interlaced (frame and field pictures, shown woven) | MPEG-2 4:2:2 or 4:4:4, scalable MPEG-2 |
| sound | MP1, MP2, MP3 | AC-3, DTS, LPCM |

An unplayable file: `Open` returns `MPEG2_NOT_SUPPORTED` and the debug output names the reason.

## Two ways to use it

- **Full screen with sound, in one call**, timed to the sound.
  - Seeks while it plays through `PlayOptions::control`: stop, seek to or by a time; it is given the position and duration.
- **Decoded frame by frame** and drawn by the title with the GPU's colour conversion.
  - Seeks with `Seek`. A program stream has no index: the place is found from its time stamps in a few reads.
  - Decoding resumes at the next intra picture, within about a group of pictures of the time asked for.

Sample: `samples/media/video_player`.
