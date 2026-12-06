// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SHA-256 (<xodk/crypto/hash.hpp>) on Mbed TLS's (third_party/mbedtls/library/sha256.c), and its digests as hex text.

#include <xodk/crypto/hash.hpp>

#include <cstdio>
#include <mbedtls/sha256.h>
#include <new>

namespace xodk::crypto::hash {

// --- Results

const char *DescribeResult(Result result)
{
    switch (result) {
    case Result::SUCCESS:
        return "success";
    case Result::FILE_NOT_FOUND:
        return "the file is not there";
    case Result::READ_FAILED:
        return "the file could not be read";
    }
    return "unknown result";
}

// --- SHA-256

namespace {

// How much of a file HashFileSHA256 reads at a time.
constexpr size_t FILE_PIECE_BYTES = 16 * 1024;

// The Mbed TLS context in a SHA256Hash's state.
mbedtls_sha256_context *ContextOf(std::byte *state)
{
    return std::launder(reinterpret_cast<mbedtls_sha256_context *>(state));
}

}  // namespace

SHA256Hash::SHA256Hash()
{
    static_assert(sizeof(mbedtls_sha256_context) <= STATE_BYTES && alignof(mbedtls_sha256_context) <= 8);
    auto *context = new (state.data()) mbedtls_sha256_context;
    mbedtls_sha256_init(context);
    mbedtls_sha256_starts(context, 0);
}

void SHA256Hash::AddBytes(std::span<const std::byte> data)
{
    mbedtls_sha256_update(ContextOf(state.data()), reinterpret_cast<const unsigned char *>(data.data()), data.size());
}

SHA256Digest SHA256Hash::FinishDigest()
{
    SHA256Digest digest;
    mbedtls_sha256_finish(ContextOf(state.data()), reinterpret_cast<unsigned char *>(digest.data()));
    mbedtls_sha256_starts(ContextOf(state.data()), 0);
    return digest;
}

SHA256Digest HashBytesSHA256(std::span<const std::byte> data)
{
    SHA256Hash hash;
    hash.AddBytes(data);
    return hash.FinishDigest();
}

SHA256Digest HashBytesSHA256(std::string_view text)
{
    return HashBytesSHA256(std::as_bytes(std::span(text)));
}

Result HashFileSHA256(const char *path, SHA256Digest *digest)
{
    *digest = SHA256Digest{};
    std::FILE *file = std::fopen(path, "rb");
    if (file == nullptr)
        return Result::FILE_NOT_FOUND;
    SHA256Hash hash;
    std::array<std::byte, FILE_PIECE_BYTES> piece;
    size_t count = 0;
    while ((count = std::fread(piece.data(), 1, piece.size(), file)) > 0)
        hash.AddBytes(std::span(piece.data(), count));
    bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed)
        return Result::READ_FAILED;
    *digest = hash.FinishDigest();
    return Result::SUCCESS;
}

// --- Digests as text

namespace {

constexpr std::string_view HEX_DIGITS = "0123456789abcdef";
constexpr std::string_view SHA256_PREFIX = "sha256:";

// The value of one hex digit, or -1.
int HexDigitValue(char digit)
{
    if (digit >= '0' && digit <= '9')
        return digit - '0';
    if (digit >= 'a' && digit <= 'f')
        return digit - 'a' + 10;
    if (digit >= 'A' && digit <= 'F')
        return digit - 'A' + 10;
    return -1;
}

}  // namespace

std::string FormatDigestHex(const SHA256Digest &digest)
{
    std::string text;
    text.reserve(digest.size() * 2);
    for (std::byte value : digest) {
        text += HEX_DIGITS[std::to_integer<uint8_t>(value) >> 4];
        text += HEX_DIGITS[std::to_integer<uint8_t>(value) & 0xF];
    }
    return text;
}

bool ParseDigestHex(std::string_view text, SHA256Digest *digest)
{
    if (text.starts_with(SHA256_PREFIX))
        text.remove_prefix(SHA256_PREFIX.size());
    if (text.size() != digest->size() * 2)
        return false;
    SHA256Digest parsed;
    for (size_t index = 0; index < parsed.size(); index++) {
        int high = HexDigitValue(text[index * 2]);
        int low = HexDigitValue(text[index * 2 + 1]);
        if (high < 0 || low < 0)
            return false;
        parsed[index] = static_cast<std::byte>(high << 4 | low);
    }
    *digest = parsed;
    return true;
}

}  // namespace xodk::crypto::hash
