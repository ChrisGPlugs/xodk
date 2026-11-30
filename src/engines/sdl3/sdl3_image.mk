# SDL3_image (third_party/SDL_image, unchanged), built with plain make into libSDL3_image.a, with only the code in its own
# tree and no outside libraries. Loading: PNG (SDL's own PNG code), JPEG (stb_image), BMP, ICO, CUR, ANI, GIF, QOI, TGA,
# SVG (nanosvg), XPM, PCX, LBM, PNM, XCF and XV. Saving: PNG, JPEG (tiny_jpeg), BMP, ICO, CUR, ANI, GIF and TGA. AVIF,
# JPEG XL, TIFF and WebP need outside libraries and are off. Every loader file is built: those whose LOAD_* define is
# not set become "not supported" stubs, which IMG.c still links against.

SDL_IMAGE := third_party/SDL_image
SDL_IMAGE_SOURCES := $(filter-out %/IMG_WIC.c,$(wildcard $(SDL_IMAGE)/src/*.c))

SDL_IMAGE_ARCHIVE := $(LIBRARIES)/libSDL3_image.a
SDL_IMAGE_OBJECTS := $(call xodk_objects,$(SDL_IMAGE_SOURCES))
# Rebuilt when this file's flags change.
$(SDL_IMAGE_OBJECTS): $(XODK)/$(SDL3_BACKENDS)/sdl3_image.mk
$(SDL_IMAGE_OBJECTS): EXTRA_FLAGS := $(SDL_FLAGS) -I$(XODK)/$(SDL_IMAGE)/include -DUSE_STBIMAGE -DLOAD_PNG -DSAVE_PNG=1 \
    -DLOAD_JPG -DSAVE_JPG=1 -DLOAD_BMP -DLOAD_GIF -DLOAD_QOI -DLOAD_TGA -DLOAD_ANI -DLOAD_SVG -DLOAD_XPM -DLOAD_PCX -DLOAD_LBM \
    -DLOAD_PNM -DLOAD_XCF -DLOAD_XV
# The single-file codecs inside SDL_image keep their names to themselves (make/rules.mk), so a title may link its own
# copies.
$(call xodk_objects,$(SDL_IMAGE)/src/IMG_jpg.c): PRIVATE_SYMBOL_PREFIXES := tje_
$(call xodk_objects,$(SDL_IMAGE)/src/IMG_qoi.c): PRIVATE_SYMBOL_PREFIXES := qoi_
$(SDL_IMAGE_ARCHIVE): $(SDL_IMAGE_OBJECTS)
XODK_ARCHIVES += $(SDL_IMAGE_ARCHIVE)
