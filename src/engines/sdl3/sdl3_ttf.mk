# SDL3_ttf (third_party/SDL_ttf, unchanged) with FreeType (third_party/freetype, pinned to the commit SDL_ttf pins), built
# with plain make into libSDL3_ttf.a. HarfBuzz and PlutoSVG are off: no complex-script shaping, no SVG or colour glyphs.

SDL_TTF := third_party/SDL_ttf
FREETYPE := third_party/freetype

# FreeType's default source set (its CMakeLists.txt BASE_SRCS), with the generic ftsystem and ftdebug.
FREETYPE_SOURCES := $(addprefix $(FREETYPE)/src/, \
    autofit/autofit.c base/ftbase.c base/ftbbox.c base/ftbdf.c base/ftbitmap.c base/ftcid.c base/ftdebug.c \
    base/ftfstype.c base/ftgasp.c base/ftglyph.c base/ftgxval.c base/ftinit.c base/ftmm.c base/ftotval.c base/ftpatent.c \
    base/ftpfr.c base/ftstroke.c base/ftsynth.c base/ftsystem.c base/fttype1.c base/ftwinfnt.c bdf/bdf.c bzip2/ftbzip2.c \
    cache/ftcache.c cff/cff.c cid/type1cid.c gzip/ftgzip.c lzw/ftlzw.c pcf/pcf.c pfr/pfr.c psaux/psaux.c \
    pshinter/pshinter.c psnames/psnames.c raster/raster.c sdf/sdf.c sfnt/sfnt.c smooth/smooth.c svg/svg.c \
    truetype/truetype.c type1/type1.c type42/type42.c winfonts/winfnt.c)

SDL_TTF_SOURCES := $(addprefix $(SDL_TTF)/src/, \
    SDL_ttf.c SDL_hashtable.c SDL_hashtable_ttf.c SDL_renderer_textengine.c SDL_surface_textengine.c SDL_gpu_textengine.c)

SDL_TTF_ARCHIVE := $(LIBRARIES)/libSDL3_ttf.a
FREETYPE_OBJECTS := $(call xodk_objects,$(FREETYPE_SOURCES))
SDL_TTF_OBJECTS := $(call xodk_objects,$(SDL_TTF_SOURCES))
# Rebuilt when this file's flags change.
$(FREETYPE_OBJECTS) $(SDL_TTF_OBJECTS): $(XODK)/$(SDL3_BACKENDS)/sdl3_ttf.mk
$(FREETYPE_OBJECTS): EXTRA_FLAGS := -I$(XODK)/$(FREETYPE)/include -DFT2_BUILD_LIBRARY -w
$(SDL_TTF_OBJECTS): EXTRA_FLAGS := $(SDL_FLAGS) -I$(XODK)/$(SDL_TTF)/include -I$(XODK)/$(FREETYPE)/include \
    -DTTF_USE_HARFBUZZ=0 -DTTF_USE_PLUTOSVG=0
$(SDL_TTF_ARCHIVE): $(FREETYPE_OBJECTS) $(SDL_TTF_OBJECTS)
XODK_ARCHIVES += $(SDL_TTF_ARCHIVE)
