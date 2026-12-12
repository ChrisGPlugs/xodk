threads
=======

![screenshot](screenshot.png)

Loading on a worker thread while the main thread keeps drawing, as the neon_alley tech demo does.
- A low-priority `std::thread` makes sixteen images, slow work standing in for decoding a title's files.
- The main thread draws a spinner that never stops, a progress bar, and each image as it arrives.
- Progress and the stop request are `std::atomic`s (no lock); finished images are handed over in a `std::mutex`-guarded
  queue.
- Only the main thread touches SDL's renderer: it turns the pixels into textures between frames, as the GPU's state belongs
  to one thread.
- The heading, the progress bar (amber once stopped) and the button hints are XODK UI's widgets over SDL's frame
  (`ui::OpenOverlay`); the images and the spinner stay SDL's.

**Controls:** A loads again, B stops the loading part way, BACK ends the title.

Written for XODK.
