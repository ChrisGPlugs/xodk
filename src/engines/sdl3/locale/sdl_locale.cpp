// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's preferred locales: the one the console's language and TV standard make (xodk::console::settings).

extern "C" {
#include "SDL_internal.h"
#include <../src/locale/SDL_syslocale.h>
}

#include <xodk/console/settings.hpp>

#ifdef SDL_LOCALE_XODK

// SDL has zeroed buffer; the locale is written as "language_COUNTRY".
extern "C" bool SDL_SYS_GetPreferredLocales(char *buffer, size_t bufferBytes)
{
    SDL_strlcpy(buffer, xodk::console::settings::GetLocaleName(), bufferBytes);
    return true;
}

#endif  // SDL_LOCALE_XODK
