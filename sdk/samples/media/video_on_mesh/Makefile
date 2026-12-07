XODK_TITLE := Video on Mesh
XODK_TITLE_ID := XO-071
XODK_SOURCES := main.cpp
include ../../../xodk.mk

# The clip, made with ffmpeg from its own formulas into the disc's root: 8 seconds of 320 x 240 MPEG-1 video at 30 frames
# a second (a slow plasma, rings spreading from a yellow ball that circles; every wave repeats within the 8 seconds, so
# the clip loops without a seam) with MP2 sound (a plucked arpeggio over four chords, two seconds each), in an MPEG
# program stream. Without ffmpeg the title still builds, and shows a grey checkerboard instead.
FFMPEG ?= ffmpeg
VIDEO_ON_MESH_CLIP := $(XBOX_DIR)/clip.mpg
ifneq ($(shell command -v $(FFMPEG) 2>/dev/null),)
all: $(VIDEO_ON_MESH_CLIP)
$(ISO): $(VIDEO_ON_MESH_CLIP)
else
$(warning video_on_mesh: ffmpeg was not found, so the clip is not made; the title shows a checkerboard instead)
endif

MAKE_CLIP = @mkdir -p $(@D) && echo "[ CLIP ] $(@F)" && $(FFMPEG) -hide_banner -loglevel error -y

# The picture: QUARTER_TURN is a quarter of a full turn in radians, so every term repeats within 8 seconds.
QUARTER_TURN := PI/4
BALL_DISTANCE := hypot(X-160-100*cos(T*$(QUARTER_TURN)*2),Y-120-70*sin(T*$(QUARTER_TURN)*4))
RINGS := (0.5+0.5*sin($(BALL_DISTANCE)/5-T*$(QUARTER_TURN)*16))*exp(-$(BALL_DISTANCE)/70)
IN_BALL := lt($(BALL_DISTANCE),20)
RED := if($(IN_BALL),250,40+35*sin(X/31+T*$(QUARTER_TURN)*2)+150*$(RINGS))
GREEN := if($(IN_BALL),235,60+35*sin(Y/23-T*$(QUARTER_TURN)*2+X/57)+110*$(RINGS))
BLUE := if($(IN_BALL),120,120+60*sin((X+Y)/41+T*$(QUARTER_TURN)*4)+60*$(RINGS))
PICTURE := color=black:size=320x240:rate=30,format=rgb24,geq=r='$(RED)':g='$(GREEN)':b='$(BLUE)'

# The sound: a note every quarter second (the chord's root, fifth, octave and tenth) over a bass, the chords A, F, C, G.
CHORD := mod(floor(t/2),4)
STEP := mod(floor(t*4),4)
ROOT := (3*eq($(CHORD),2)-4*eq($(CHORD),1)-2*eq($(CHORD),3))
INTERVAL := (7*eq($(STEP),1)+12*eq($(STEP),2)+16*eq($(STEP),3))
SINCE_NOTE := mod(t,0.25)
PLUCK := 0.3*sin(2*PI*220*pow(2,($(ROOT)+$(INTERVAL))/12)*t)*exp(-9*$(SINCE_NOTE))*(1-exp(-300*$(SINCE_NOTE)))
BASS := 0.18*sin(2*PI*110*pow(2,$(ROOT)/12)*t)
SOUND := aevalsrc=exprs='$(PLUCK)+$(BASS)':s=48000

$(XBOX_DIR)/clip.mpg: Makefile
	$(MAKE_CLIP) -f lavfi -i "$(PICTURE)" -f lavfi -i "$(SOUND)" -t 8 \
	    -pix_fmt yuv420p -c:v mpeg1video -b:v 2M -c:a mp2 -b:a 128k -ac 1 -f mpeg $@
