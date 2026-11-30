# SDL3_net (third_party/SDL_net, unchanged), built with plain make into libSDL3_net.a on lwIP's BSD socket layer.
# SDL_net.c takes its POSIX path; the socket headers it includes are XODK's (net/include, all on net/sdl_net_sockets.h),
# which map the calls onto lwIP and add what lwIP lacks (net/sdl_net_support.cpp). Its NET_Init is renamed, and XODK's
# NET_Init starts the network before calling it. No network-change monitor (lwIP has none to listen to): the warning
# SDL_net gives for that is silenced.

SDL_NET := third_party/SDL_net
SDL_NET_SUPPORT := $(SDL3_BACKENDS)/net
SDL_NET_SOURCES := $(SDL_NET)/src/SDL_net.c $(SDL_NET_SUPPORT)/sdl_net_support.cpp

SDL_NET_ARCHIVE := $(LIBRARIES)/libSDL3_net.a
SDL_NET_OBJECTS := $(call xodk_objects,$(SDL_NET_SOURCES))
# Rebuilt when this file's flags or lwIP's options change.
$(SDL_NET_OBJECTS): $(XODK)/$(SDL3_BACKENDS)/sdl3_net.mk $(LWIP_OPTIONS)
$(SDL_NET_OBJECTS): EXTRA_FLAGS := -I$(XODK)/$(SDL_NET_SUPPORT)/include -I$(XODK)/$(SDL_NET_SUPPORT) $(SDL_FLAGS) \
    -I$(XODK)/$(SDL_NET)/include
$(call xodk_objects,$(SDL_NET)/src/SDL_net.c): EXTRA_CFLAGS := -DHAVE_GETIFADDRS -DNET_Init=xodk_sdl_net_initialize_library \
    -Wno-\#warnings
$(filter %.cpp.o,$(SDL_NET_OBJECTS)): | $(LIBCXX_HEADERS)
$(SDL_NET_ARCHIVE): $(SDL_NET_OBJECTS)
XODK_ARCHIVES += $(SDL_NET_ARCHIVE)
