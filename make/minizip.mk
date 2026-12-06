# minizip (third_party/zlib/contrib/minizip, unchanged; zlib licence), zlib's zip reader and writer under
# xodk::runtime::files::zip (src/runtime/files/zip/zip.cpp), built into libxodk_runtime.a on zlib's libz.a. Encryption is
# left out (NOCRYPT, NOUNCRYPT: zip support refuses encrypted entries), and its file functions use fopen, ftello and
# fseeko (MINIZIP_FOPEN_NO_64). Its names (unz, zip, call_z, fill_) are made private (make/rules.mk) in its objects and
# in zip.cpp's, so a title may link its own minizip.

MINIZIP := third_party/zlib/contrib/minizip
MINIZIP_SOURCES := $(addprefix $(MINIZIP)/,ioapi.c unzip.c zip.c)
MINIZIP_OBJECTS := $(call xodk_objects,$(MINIZIP_SOURCES))
# The switches zip.cpp must see as well, since they change what the headers declare.
MINIZIP_FLAGS := -isystem $(XODK)/$(MINIZIP) -isystem $(XODK)/third_party/zlib -DHAVE_UNISTD_H -DNOCRYPT -DNOUNCRYPT -DMINIZIP_FOPEN_NO_64
# Its global names, made private in every object that defines or calls them.
MINIZIP_PRIVATE_PREFIXES := unz zip call_z fill_
# Rebuilt when this file's flags change.
$(MINIZIP_OBJECTS): $(XODK)/make/minizip.mk
$(MINIZIP_OBJECTS): EXTRA_FLAGS := $(MINIZIP_FLAGS) -Wno-deprecated-non-prototype -Wno-unused-value
$(MINIZIP_OBJECTS): PRIVATE_SYMBOL_PREFIXES := $(MINIZIP_PRIVATE_PREFIXES)
