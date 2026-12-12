audio_effects
=============

![screenshot](screenshot.png)

The APU's DSP effects (`<xodk/audio/effects.hpp>`): the I3DL2 reverb with the guideline's thirty presets (or off), and one
effect on the master chain (chorus, compressor, distortion, echo, flanger, gargle or parametric equalizer, `AddEffect`).
Music streams through SDL_mixer (OGG Vorbis from the disc); four sounds synthesised at start-up play on `xodk::audio::apu`
voices and send to the reverb (`SetVoiceSend`). On screen: the GP DSP's load (`GetEffectStatistics`: cycles a frame
against the budget of about 88 800, frames processed and skipped) and the speaker mode. The screen is XODK UI's widgets
(`ui::Open`: a list with selectors and sliders, a progress bar for the DSP's load, button hints) read with gamepad button
events; SDL plays only the music.

**Controls:** A, B, X and Y play the sounds; the D-pad up and down picks a row (reverb environment, reverb send, master
effect, music volume), left and right changes it; START changes the speaker mode (stereo, mono, matrix surround; it
starts as the console's setting); BACK ends the title.

In xemu the effects are heard only with "Use DSP" on (`[audio] use_dsp = true`).

Written for XODK. Music: "Cyberpunk Moonlight Sonata" by Joth
([OpenGameArt](https://opengameart.org/content/cyberpunk-moonlight-sonata), CC0-1.0), in the disc's `music` folder.
