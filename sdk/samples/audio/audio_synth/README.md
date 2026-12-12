audio_synth
===========

![screenshot](screenshot.png)

A small polyphonic synthesizer on the APU's hardware voices (`xodk::audio::apu`), with no mixing on the CPU. Four
single-cycle waveforms (saw, square, sine, noise) are made at start-up and loop in hardware. Each note takes a voice of its
own, tuned with `SetPitch`, shaped by the voice's amplitude envelope (`SetAmplitudeEnvelope`: attack, decay, sustain,
release) and sent dry, to the I3DL2 reverb or to an echo on a submix (`SetVoiceSend`, `AddEffect`).

On screen: the envelope the next note gets, the waveform, the eight notes, and a dot for each voice sounding on its
envelope. When a released note's voice stops (the hardware ends it once its release has run out), the time it took is
shown beside the release that was set. The drawings are SDL's renderer; the headings, the envelope's settings on sliders
and the button hints are XODK UI's widgets over them (`ui::OpenOverlay`).

- A voice's envelope can only be changed while it is stopped, so a change applies to the next note; notes already
  sounding keep theirs.
- The attack rises in a straight line; the decay and release fall at a steady rate in decibels, the time set covering
  about 60 dB, and the decay stops at the sustain level. The graph draws them that way.
- Not shown yet: the voice filter and the filter envelope. `SetFilter` takes the hardware's raw coefficients, with no
  cutoff or resonance in real units, and the filter envelope has no amount to move the cutoff or the pitch.

**Controls:** A, B, X, Y, white, black and the left and right triggers play a scale of eight notes. Left stick: attack
(left and right) and decay (up and down). Right stick: sustain (left and right) and release (up and down). D-pad left and
right: the waveform; up and down: the octave. START: dry, reverb or echo. BACK ends the title.

In xemu the reverb and echo are heard only with "Use DSP" on (`[audio] use_dsp = true`).

Written for XODK.
