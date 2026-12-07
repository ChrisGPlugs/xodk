XODK_TITLE := Video frame by frame test
XODK_TITLE_ID := XO-958
XODK_SOURCES := main.cpp
include ../console_test.mk

# The test's clips, made with ffmpeg from its test patterns and tones into the disc's clips folder: colour bars at
# 640 x 480 (a linear texture's size) and 256 x 256 (a swizzled one's), six seconds with MP2 sound, and a clip
# without sound.
FFMPEG ?= ffmpeg
FRAME_TEST_CLIPS := $(addprefix $(XBOX_DIR)/clips/,bars_640x480.mpg bars_256x256.mpg silent_320x240.mpg)
ifeq ($(shell command -v $(FFMPEG) 2>/dev/null),)
$(error video_frame_by_frame: the clips are made with ffmpeg, which was not found)
endif
all: $(FRAME_TEST_CLIPS)
$(ISO): $(FRAME_TEST_CLIPS)

MAKE_CLIP = @mkdir -p $(@D) && echo "[ CLIP ] $(@F)" && $(FFMPEG) -hide_banner -loglevel error -y
MPEG1_VIDEO := -pix_fmt yuv420p -c:v mpeg1video
MP2_SOUND := -c:a mp2 -b:a 192k -ac 2

$(XBOX_DIR)/clips/bars_640x480.mpg: Makefile
	$(MAKE_CLIP) -f lavfi -i smptebars=size=640x480:rate=30 -f lavfi -i sine=frequency=440:sample_rate=48000 -t 6 \
	    $(MPEG1_VIDEO) -b:v 4M $(MP2_SOUND) -f mpeg $@
$(XBOX_DIR)/clips/bars_256x256.mpg: Makefile
	$(MAKE_CLIP) -f lavfi -i smptebars=size=256x256:rate=30 -f lavfi -i sine=frequency=660:sample_rate=48000 -t 2 \
	    $(MPEG1_VIDEO) -b:v 2M $(MP2_SOUND) -f mpeg $@
$(XBOX_DIR)/clips/silent_320x240.mpg: Makefile
	$(MAKE_CLIP) -f lavfi -i testsrc=size=320x240:rate=30 -t 1 $(MPEG1_VIDEO) -b:v 1M -f mpeg $@
