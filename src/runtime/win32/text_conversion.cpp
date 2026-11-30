// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Converting between UTF-16 and narrow text (MultiByteToWideChar, WideCharToMultiByte), as Microsoft's documentation of
// the two calls describes them for CP_UTF8. The console's narrow text, file names included, is UTF-8, so CP_ACP and
// CP_OEMCP are UTF-8 as well: a narrow path and its wide form name the same file.

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <windows.h>

namespace {

constexpr char32_t REPLACEMENT_CHARACTER = 0xFFFD;
constexpr char32_t LAST_CODE_POINT = 0x10FFFF;
constexpr char32_t FIRST_SURROGATE = 0xD800;
constexpr char32_t FIRST_LOW_SURROGATE = 0xDC00;
constexpr char32_t LAST_SURROGATE = 0xDFFF;

// Whether codePage is one these calls convert: all three are UTF-8 on the console.
bool IsUTF8CodePage(UINT codePage)
{
    return codePage == CP_ACP || codePage == CP_OEMCP || codePage == CP_UTF8;
}

// Where converted units go: counted only while buffer is null (the caller asks for the size), written otherwise.
template <typename Unit>
class Output {
public:
    Output(Unit *buffer, int capacity) : buffer(buffer), capacity(capacity) {}

    // Adds units; false when they do not fit in the buffer.
    [[nodiscard]] bool Add(const Unit *units, int count)
    {
        if (buffer != nullptr) {
            if (count > capacity - length)
                return false;
            memcpy(buffer + length, units, count * sizeof(Unit));
        }
        length += count;
        return true;
    }

    [[nodiscard]] int Length() const
    {
        return length;
    }

private:
    Unit *buffer;
    int capacity;
    int length = 0;
};

// The code point of the UTF-8 sequence at text (length bytes left), stored through codePoint; returns the sequence's
// length, or 0 when the bytes there are not UTF-8 (a stray continuation byte, an overlong form, a surrogate, a value past
// U+10FFFF or a sequence cut short), in which case codePoint is not set.
int DecodeUTF8(const unsigned char *text, int length, char32_t *codePoint)
{
    unsigned char lead = text[0];
    if (lead < 0x80) {
        *codePoint = lead;
        return 1;
    }
    int count = 0;
    char32_t value = 0;
    char32_t smallest = 0;
    if ((lead & 0xE0) == 0xC0) {
        count = 2;
        value = lead & 0x1F;
        smallest = 0x80;
    } else if ((lead & 0xF0) == 0xE0) {
        count = 3;
        value = lead & 0x0F;
        smallest = 0x800;
    } else if ((lead & 0xF8) == 0xF0) {
        count = 4;
        value = lead & 0x07;
        smallest = 0x10000;
    } else {
        return 0;
    }
    if (count > length)
        return 0;
    for (int index = 1; index < count; index++) {
        if ((text[index] & 0xC0) != 0x80)
            return 0;
        value = (value << 6) | (text[index] & 0x3F);
    }
    if (value < smallest || value > LAST_CODE_POINT || (value >= FIRST_SURROGATE && value <= LAST_SURROGATE))
        return 0;
    *codePoint = value;
    return count;
}

// codePoint's UTF-8 bytes in bytes (4 bytes); returns how many.
int EncodeUTF8(char32_t codePoint, char *bytes)
{
    if (codePoint < 0x80) {
        bytes[0] = static_cast<char>(codePoint);
        return 1;
    }
    if (codePoint < 0x800) {
        bytes[0] = static_cast<char>(0xC0 | (codePoint >> 6));
        bytes[1] = static_cast<char>(0x80 | (codePoint & 0x3F));
        return 2;
    }
    if (codePoint < 0x10000) {
        bytes[0] = static_cast<char>(0xE0 | (codePoint >> 12));
        bytes[1] = static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        bytes[2] = static_cast<char>(0x80 | (codePoint & 0x3F));
        return 3;
    }
    bytes[0] = static_cast<char>(0xF0 | (codePoint >> 18));
    bytes[1] = static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
    bytes[2] = static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
    bytes[3] = static_cast<char>(0x80 | (codePoint & 0x3F));
    return 4;
}

// codePoint's UTF-16 units in units (2 units); returns how many.
int EncodeUTF16(char32_t codePoint, WCHAR *units)
{
    if (codePoint < 0x10000) {
        units[0] = static_cast<WCHAR>(codePoint);
        return 1;
    }
    codePoint -= 0x10000;
    units[0] = static_cast<WCHAR>(FIRST_SURROGATE + (codePoint >> 10));
    units[1] = static_cast<WCHAR>(FIRST_LOW_SURROGATE + (codePoint & 0x3FF));
    return 2;
}

// Records error as the last error and returns 0, the failure value of both calls.
int Fail(DWORD error)
{
    SetLastError(error);
    return 0;
}

}  // namespace

// A length of -1 converts up to and including the terminator. With MB_ERR_INVALID_CHARS, bytes that are not UTF-8 fail
// the call with ERROR_NO_UNICODE_TRANSLATION; without it each such byte becomes U+FFFD.
extern "C" int MultiByteToWideChar(UINT codePage, DWORD flags, LPCSTR text, int length, LPWSTR wideText, int wideLength)
{
    if (!IsUTF8CodePage(codePage) || text == nullptr || length == 0 || length < -1 || wideLength < 0)
        return Fail(ERROR_INVALID_PARAMETER);
    if ((flags & ~MB_ERR_INVALID_CHARS) != 0)
        return Fail(ERROR_INVALID_FLAGS);
    if (length == -1)
        length = static_cast<int>(strlen(text)) + 1;
    Output<WCHAR> output(wideLength == 0 ? nullptr : wideText, wideLength);
    const auto *bytes = reinterpret_cast<const unsigned char *>(text);
    int index = 0;
    while (index < length) {
        char32_t codePoint = REPLACEMENT_CHARACTER;
        int count = DecodeUTF8(bytes + index, length - index, &codePoint);
        if (count == 0) {
            if ((flags & MB_ERR_INVALID_CHARS) != 0)
                return Fail(ERROR_NO_UNICODE_TRANSLATION);
            count = 1;
        }
        WCHAR units[2];
        if (!output.Add(units, EncodeUTF16(codePoint, units)))
            return Fail(ERROR_INSUFFICIENT_BUFFER);
        index += count;
    }
    return output.Length();
}

// A length of -1 converts up to and including the terminator. An unpaired surrogate fails the call with
// ERROR_NO_UNICODE_TRANSLATION under WC_ERR_INVALID_CHARS, and otherwise becomes U+FFFD and sets *usedDefault.
extern "C" int WideCharToMultiByte(UINT codePage, DWORD flags, LPCWSTR wideText, int wideLength, LPSTR text, int length,
                                   LPCSTR defaultCharacter, LPBOOL usedDefault)
{
    if (!IsUTF8CodePage(codePage) || wideText == nullptr || wideLength == 0 || wideLength < -1 || length < 0 || defaultCharacter != nullptr)
        return Fail(ERROR_INVALID_PARAMETER);
    if ((flags & ~WC_ERR_INVALID_CHARS) != 0)
        return Fail(ERROR_INVALID_FLAGS);
    if (wideLength == -1)
        wideLength = static_cast<int>(wcslen(wideText)) + 1;
    if (usedDefault != nullptr)
        *usedDefault = FALSE;
    Output<char> output(length == 0 ? nullptr : text, length);
    int index = 0;
    while (index < wideLength) {
        char32_t unit = static_cast<char16_t>(wideText[index]);
        char32_t codePoint = unit;
        int count = 1;
        if (unit >= FIRST_SURROGATE && unit <= LAST_SURROGATE) {
            char32_t next = index + 1 < wideLength ? static_cast<char16_t>(wideText[index + 1]) : 0;
            if (unit < FIRST_LOW_SURROGATE && next >= FIRST_LOW_SURROGATE && next <= LAST_SURROGATE) {
                codePoint = 0x10000 + ((unit - FIRST_SURROGATE) << 10) + (next - FIRST_LOW_SURROGATE);
                count = 2;
            } else {
                if ((flags & WC_ERR_INVALID_CHARS) != 0)
                    return Fail(ERROR_NO_UNICODE_TRANSLATION);
                codePoint = REPLACEMENT_CHARACTER;
                if (usedDefault != nullptr)
                    *usedDefault = TRUE;
            }
        }
        char bytes[4];
        if (!output.Add(bytes, EncodeUTF8(codePoint, bytes)))
            return Fail(ERROR_INSUFFICIENT_BUFFER);
        index += count;
    }
    return output.Length();
}

extern "C" BOOL AreFileApisANSI(VOID)
{
    return TRUE;
}
