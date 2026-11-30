audio_midi
==========

![screenshot](screenshot.png)

A MIDI file played through SDL_mixer, whose MIDI decoder in XODK is TinySoundFont: it renders the file with a SoundFont's
instruments, named in the properties the file is loaded with. The track loops; the debug screen shows where it is.

**Controls:** A pauses and resumes, B starts again, BACK ends the title.

A rewrite on SDL_mixer of the midi_player example of Ryan Wendland's (Ryzee119)
[nxdk-audio](https://github.com/Ryzee119/nxdk-audio) (2026, MIT), which drove the APU's voices from TinySoundFont itself.
MIDI file: Invention 10 (BWV 781), sequenced by Michael Bednarek, public domain
([Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Invention_10_(BWV_781).mid)), as nxdk-audio ships it.
SoundFont: TimGM6mb by Tim Brechbill (2004) and David Bolton (2010), GPL-2.0, from Debian's timgm6mb-soundfont 1.3-5; a
data file on the disc loaded at run time, not linked into the title.
