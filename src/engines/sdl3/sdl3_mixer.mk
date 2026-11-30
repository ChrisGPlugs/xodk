# SDL3_mixer (third_party/SDL_mixer, unchanged), built with plain make into libSDL3_mixer.a, with only the decoders in
# its own tree and no outside libraries: WAV, AIFF, AU, VOC, raw PCM, FLAC (dr_flac), MP3 (dr_mp3) and Ogg Vorbis
# (stb_vorbis); and MIDI through XODK's decoder on TinySoundFont (mixer/sdl_mixer_soundfont.cpp), which takes the
# place of FluidSynth's: DECODER_MIDI_FLUIDSYNTH puts it in SDL_mixer's decoder table, and FluidSynth's own decoder is
# not built. libFLAC, libvorbis, Opus, mpg123, WavPack, libxmp, libgme and FluidSynth are outside libraries (libgme and
# FluidSynth are LGPL) and are off; so is TiMidity, which TinySoundFont replaces.

SDL_MIXER := third_party/SDL_mixer
TINYSOUNDFONT := third_party/TinySoundFont
SDL_MIXER_SOURCES := $(addprefix $(SDL_MIXER)/src/, \
    SDL_mixer.c SDL_mixer_metadata_tags.c SDL_mixer_spatialization.c \
    decoder_aiff.c decoder_au.c decoder_drflac.c decoder_drmp3.c decoder_raw.c decoder_sinewave.c decoder_stb_vorbis.c \
    decoder_voc.c decoder_wav.c) \
    $(SDL3_BACKENDS)/mixer/sdl_mixer_soundfont.cpp

SDL_MIXER_ARCHIVE := $(LIBRARIES)/libSDL3_mixer.a
SDL_MIXER_OBJECTS := $(call xodk_objects,$(SDL_MIXER_SOURCES))
# Rebuilt when this file's flags change.
$(SDL_MIXER_OBJECTS): $(XODK)/$(SDL3_BACKENDS)/sdl3_mixer.mk
$(SDL_MIXER_OBJECTS): EXTRA_FLAGS := $(SDL_FLAGS) -I$(XODK)/$(SDL_MIXER)/include -I$(XODK)/$(SDL_MIXER)/src \
    -isystem $(XODK)/$(TINYSOUNDFONT) -DDECODER_WAV -DDECODER_AIFF -DDECODER_AU -DDECODER_VOC -DDECODER_FLAC_DRFLAC \
    -DDECODER_MP3_DRMP3 -DDECODER_OGGVORBIS_STB -DDECODER_MIDI_FLUIDSYNTH
# The single-file decoders inside SDL_mixer keep their names to themselves (make/rules.mk), so a title may link its own
# copies (stb_vorbis here is SDL_mixer's patched one, with SDL's streams in its API).
$(call xodk_objects,$(SDL_MIXER)/src/decoder_stb_vorbis.c): PRIVATE_SYMBOL_PREFIXES := stb_vorbis_
$(call xodk_objects,$(SDL_MIXER)/src/decoder_drflac.c): PRIVATE_SYMBOL_PREFIXES := drflac_
$(call xodk_objects,$(SDL_MIXER)/src/decoder_drmp3.c): PRIVATE_SYMBOL_PREFIXES := drmp3
# The decoder written in C++ needs libc++'s headers.
$(filter %.cpp.o,$(SDL_MIXER_OBJECTS)): | $(LIBCXX_HEADERS)
$(SDL_MIXER_ARCHIVE): $(SDL_MIXER_OBJECTS)
XODK_ARCHIVES += $(SDL_MIXER_ARCHIVE)
