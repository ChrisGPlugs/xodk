# The math area: vectors, matrices and quaternions in the NV2A's conventions
# (include/xodk/math), built on cglm, which titles never see. Its own area rather than part of graphics: audio's 3D
# positions and a title's own logic use it as much as the GPU does. libxodk_math.a, merged into libxodk.a.

MATH_SOURCES := \
    src/math/math.cpp \
    src/math/c_api.cpp

MATH_ARCHIVE := $(LIBRARIES)/libxodk_math.a
MATH_OBJECTS := $(call xodk_objects,$(MATH_SOURCES))
# Rebuilt when this file's flags change.
$(MATH_OBJECTS): $(XODK)/src/math/math.mk
$(MATH_ARCHIVE): $(MATH_OBJECTS)
XODK_ARCHIVES += $(MATH_ARCHIVE)

# The area's public headers (beside their code) and where they go in the SDK's include folder.
XODK_PUBLIC_HEADERS += \
    src/math/math.h:xodk/math/math.h \
    src/math/math.hpp:xodk/math/math.hpp
