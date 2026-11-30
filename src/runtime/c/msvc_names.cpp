// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The MSVC CRT names of XODK's C runtime that are more than a macro (the wrapper headers in include/ declare them):
// locale objects and the functions that take one, the "C" locale's character class table, and wcrtomb_s.
//
// A _locale_t is a pointer, as on Windows; it carries one of picolibc's locales, which are small integers, plus one, so
// that a null _locale_t means no locale. picolibc knows the "C" and "C.UTF-8" locales; a name it does not know gives
// no locale, as an unknown name does on Windows. Built with _GNU_SOURCE (src/runtime/runtime.mk): picolibc declares its
// POSIX *_l functions only then.

#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>

// --- Locale objects

namespace {

locale_t Unwrap(_locale_t locale)
{
    return static_cast<locale_t>(reinterpret_cast<uintptr_t>(locale) - 1);
}

_locale_t Wrap(locale_t locale)
{
    return reinterpret_cast<_locale_t>(static_cast<uintptr_t>(locale) + 1);
}

// The mask of the categories an MSVC category number names.
int CategoryMask(int category)
{
    if (category == LC_ALL)
        return LC_ALL_MASK;
    return 1 << category;
}

// Makes locale the calling thread's for the scope of the object (for functions picolibc has no *_l form of).
class ThreadLocale {
public:
    explicit ThreadLocale(_locale_t locale) : previous_(uselocale(Unwrap(locale))) {}
    ~ThreadLocale()
    {
        uselocale(previous_);
    }

private:
    locale_t previous_;
};

}  // namespace

extern "C" _locale_t _create_locale(int category, const char *name)
{
    locale_t created = newlocale(CategoryMask(category), name, 0);
    if (created == 0)
        return nullptr;
    return Wrap(created);
}

extern "C" void _free_locale(_locale_t locale)
{
    if (locale != nullptr)
        freelocale(Unwrap(locale));
}

extern "C" _locale_t _get_current_locale(void)
{
    return Wrap(duplocale(uselocale(0)));
}

// setlocale always changes the calling thread's locale in picolibc, as _ENABLE_PER_THREAD_LOCALE asks; the previous
// setting reported is that one.
extern "C" int _configthreadlocale(int)
{
    return _ENABLE_PER_THREAD_LOCALE;
}

// --- Characters

extern "C" int _isdigit_l(int c, _locale_t locale)
{
    return isdigit_l(c, Unwrap(locale));
}

extern "C" int _islower_l(int c, _locale_t locale)
{
    return islower_l(c, Unwrap(locale));
}

extern "C" int _isupper_l(int c, _locale_t locale)
{
    return isupper_l(c, Unwrap(locale));
}

extern "C" int _isxdigit_l(int c, _locale_t locale)
{
    return isxdigit_l(c, Unwrap(locale));
}

extern "C" int _tolower_l(int c, _locale_t locale)
{
    return tolower_l(c, Unwrap(locale));
}

extern "C" int _toupper_l(int c, _locale_t locale)
{
    return toupper_l(c, Unwrap(locale));
}

#define XODK_WIDE_CLASS(name)                                                                                          \
    extern "C" int _isw##name##_l(wint_t c, _locale_t locale)                                                          \
    {                                                                                                                  \
        return isw##name##_l(c, Unwrap(locale));                                                                       \
    }
XODK_WIDE_CLASS(alpha)
XODK_WIDE_CLASS(cntrl)
XODK_WIDE_CLASS(digit)
XODK_WIDE_CLASS(lower)
XODK_WIDE_CLASS(print)
XODK_WIDE_CLASS(punct)
XODK_WIDE_CLASS(space)
XODK_WIDE_CLASS(upper)
XODK_WIDE_CLASS(xdigit)
#undef XODK_WIDE_CLASS

extern "C" int _iswctype_l(wint_t c, wctype_t type, _locale_t locale)
{
    return iswctype_l(c, type, Unwrap(locale));
}

extern "C" wint_t _towlower_l(wint_t c, _locale_t locale)
{
    return towlower_l(c, Unwrap(locale));
}

extern "C" wint_t _towupper_l(wint_t c, _locale_t locale)
{
    return towupper_l(c, Unwrap(locale));
}

// --- The character class table

namespace {

// The MSVC class bits of one byte value in the "C" locale.
constexpr unsigned short ClassOf(int c)
{
    unsigned short bits = 0;
    if (c >= 'A' && c <= 'Z')
        bits |= _UPPER | 0x0100;
    if (c >= 'a' && c <= 'z')
        bits |= _LOWER | 0x0100;
    if (c >= '0' && c <= '9')
        bits |= _DIGIT;
    if (c == ' ' || (c >= '\t' && c <= '\r'))
        bits |= _SPACE;
    if (c >= '!' && c <= '~' && !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
        bits |= _PUNCT;
    if (c < 0x20 || c == 0x7F)
        bits |= _CONTROL;
    if (c == ' ' || c == '\t')
        bits |= _BLANK;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))
        bits |= _HEX;
    return bits;
}

struct ClassTable {
    unsigned short bits[256];
};

constexpr ClassTable MakeClassTable()
{
    ClassTable table{};
    for (int c = 0; c < 128; c++)
        table.bits[c] = ClassOf(c);
    return table;
}

constexpr ClassTable CLASS_TABLE = MakeClassTable();

}  // namespace

extern "C" const unsigned short *__pctype_func(void)
{
    return CLASS_TABLE.bits;
}

// --- Strings and numbers

extern "C" int _strcoll_l(const char *first, const char *second, _locale_t locale)
{
    return strcoll_l(first, second, Unwrap(locale));
}

extern "C" size_t _strxfrm_l(char *destination, const char *source, size_t length, _locale_t locale)
{
    return strxfrm_l(destination, source, length, Unwrap(locale));
}

extern "C" int _wcscoll_l(const wchar_t *first, const wchar_t *second, _locale_t locale)
{
    return wcscoll_l(first, second, Unwrap(locale));
}

extern "C" size_t _wcsxfrm_l(wchar_t *destination, const wchar_t *source, size_t length, _locale_t locale)
{
    return wcsxfrm_l(destination, source, length, Unwrap(locale));
}

extern "C" double _strtod_l(const char *text, char **end, _locale_t locale)
{
    return strtod_l(text, end, Unwrap(locale));
}

extern "C" float _strtof_l(const char *text, char **end, _locale_t locale)
{
    return strtof_l(text, end, Unwrap(locale));
}

extern "C" long double _strtold_l(const char *text, char **end, _locale_t locale)
{
    return strtold_l(text, end, Unwrap(locale));
}

extern "C" long long _strtoi64_l(const char *text, char **end, int base, _locale_t locale)
{
    return strtoll_l(text, end, base, Unwrap(locale));
}

extern "C" unsigned long long _strtoui64_l(const char *text, char **end, int base, _locale_t locale)
{
    return strtoull_l(text, end, base, Unwrap(locale));
}

extern "C" size_t _strftime_l(char *text, size_t size, const char *format, const struct tm *time, _locale_t locale)
{
    return strftime_l(text, size, format, time, Unwrap(locale));
}

extern "C" int _mbtowc_l(wchar_t *character, const char *text, size_t length, _locale_t locale)
{
    ThreadLocale scope(locale);
    return mbtowc(character, text, length);
}

extern "C" int ___mb_cur_max_l_func(_locale_t locale)
{
    ThreadLocale scope(locale);
    return static_cast<int>(MB_CUR_MAX);
}

extern "C" int _sscanf_l(const char *text, const char *format, _locale_t locale, ...)
{
    va_list arguments;
    va_start(arguments, locale);
    ThreadLocale scope(locale);
    int result = vsscanf(text, format, arguments);
    va_end(arguments);
    return result;
}

// --- Bounded conversions

namespace {

// The longest multibyte character any locale picolibc knows writes (UTF-8 needs 4).
constexpr size_t LONGEST_MULTIBYTE_CHARACTER = 8;

}  // namespace

extern "C" errno_t wcrtomb_s(size_t *written, char *destination, size_t size, wchar_t character, mbstate_t *state)
{
    char converted[LONGEST_MULTIBYTE_CHARACTER];
    size_t length = wcrtomb(destination == nullptr ? nullptr : converted, character, state);
    if (length == static_cast<size_t>(-1)) {
        if (written != nullptr)
            *written = static_cast<size_t>(-1);
        return EILSEQ;
    }
    if (destination != nullptr) {
        if (length > size)
            return ERANGE;
        memcpy(destination, converted, length);
    }
    if (written != nullptr)
        *written = length;
    return 0;
}

// --- Random numbers

namespace {

// splitmix64's finaliser: spreads the bits of a counter over the whole word.
unsigned long long Mix(unsigned long long value)
{
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}

// Advances with every call, so that two calls in the same clock tick still differ.
unsigned long long randomState;

}  // namespace

extern "C" errno_t rand_s(unsigned int *number)
{
    if (number == nullptr)
        return EINVAL;
    unsigned long long stamp = __builtin_ia32_rdtsc();
    unsigned long long state = __atomic_add_fetch(&randomState, Mix(stamp), __ATOMIC_RELAXED);
    *number = static_cast<unsigned int>(Mix(state ^ stamp) >> 16);
    return 0;
}
