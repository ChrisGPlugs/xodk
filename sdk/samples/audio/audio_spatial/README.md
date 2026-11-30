audio_spatial
=============

![screenshot](screenshot.png)

3D sound through the APU's HRTF filters: white noise on a 3D voice of `xodk::audio::apu`, placed around the listener. Each
change goes into the other of two HRTF entries (`SetHrtfFilterFromAngles`, `SetHrtfTarget`), so the voice switches between
complete filters. Listen with headphones.

**Controls:** the right stick moves the sound smoothly, the D-pad in 10-degree steps (left and right the azimuth, up and
down the elevation); START ends the title.

A rewrite on XODK's C++ APU API of the spatial_test example of Ryan Wendland's (Ryzee119)
[nxdk-audio](https://github.com/Ryzee119/nxdk-audio) (2026, MIT). HRTF filters: the SONICOM measurements as nxdk-audio
converts them (CC-BY-4.0, THIRD_PARTY.md).
