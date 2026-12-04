XODK_TITLE := XODK Dash
XODK_TITLE_ID := XO-100
XODK_SOURCES := main.cpp activity.cpp canvas.cpp pad.cpp address_settings.cpp console_status.cpp debugger_line.cpp extensions.cpp dash_settings.cpp \
    dash_settings_text.cpp disk_transfers.cpp file_system.cpp ftp_server.cpp screen.cpp settings_file.cpp titles.cpp
# The logo (PNG files the source tree's make dash_logo draws) is built into the XBE with #embed (C23, which clang takes in
# C++ as an extension).
XODK_CXXFLAGS_EXTRA := -Wno-c23-extensions
# The settings file goes beside the XBE (D:\xodk_dash.ini).
XODK_DISC_FILES := xodk_dash.ini
include ../../xodk.mk
