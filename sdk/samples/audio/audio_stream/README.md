audio_stream
============

![screenshot](screenshot.png)

Streaming on the APU: an Xbox ADPCM WAV file (`assets/adpcm_stereo.wav`, built into the XBE) loops without a gap through a
2D stream voice of `xodk::audio::apu` with two buffers. When one has played, the APU's callback counts it and the main loop
refills and queues it again. SDL's WAV loader does not take Xbox ADPCM, so the title reads the RIFF chunks itself; the debug
screen shows the file's format.

**Controls:** START ends the title.

A rewrite on XODK's C++ APU API of the stream_test example of Ryan Wendland's (Ryzee119)
[nxdk-audio](https://github.com/Ryzee119/nxdk-audio) (2026, MIT). The WAV file comes from there too, credited to the
public-domain sound test files of [mauvecloud.net](https://mauvecloud.net/sounds/).
