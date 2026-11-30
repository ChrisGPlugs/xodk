# Building a title against this source tree, for working on XODK itself: builds the SDK as it ships (make sdk, into
# build/sdk/xodk) and then includes that SDK's own xodk.mk, so a sample builds here exactly as a user's title builds
# against the unzipped SDK. Users never include this file: theirs is the xodk.mk at the top of the SDK.

XODK_SOURCE_TREE := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))

# Everything built goes under the tree's build/ folder, at the title's own path (sdk/samples/graphics_gpu/gpu_mesh builds in
# build/sdk/samples/graphics_gpu/gpu_mesh), as OXOS builds its apps; nothing is left beside the sources.
BUILD := $(XODK_SOURCE_TREE)/build/$(patsubst $(XODK_SOURCE_TREE)/%,%,$(CURDIR))

include $(XODK_SOURCE_TREE)/build/sdk/xodk/xodk.mk

# Make brings an included makefile up to date before reading it: building the SDK here refreshes its xodk.mk, and make
# reads the files again only when that changed it.
$(XODK_SOURCE_TREE)/build/sdk/xodk/xodk.mk: xodk_sdk ;
.PHONY: xodk_sdk
xodk_sdk:
	$(QUIET)$(MAKE) --no-print-directory -C $(XODK_SOURCE_TREE) sdk
