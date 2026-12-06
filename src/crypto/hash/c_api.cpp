// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of hashes (<xodk/crypto/hash.h>): each function is one call into its C++ twin (docs/cpp_style.md section 8).

#include <cstring>
#include <new>
#include <span>
#include <string>
#include <xodk/crypto/hash.h>
#include <xodk/crypto/hash.hpp>

using namespace xodk::crypto;

struct xodk_hash_sha256 : hash::SHA256Hash {};

static_assert(XODK_HASH_READ_FAILED == static_cast<int>(hash::Result::READ_FAILED));
static_assert(XODK_HASH_SHA256_DIGEST_BYTES == hash::SHA256_DIGEST_BYTES);
static_assert(XODK_HASH_SHA256_HEX_CHARACTERS == hash::SHA256_DIGEST_BYTES * 2 + 1);

extern "C" const char *xodk_hash_describe_result(xodk_hash_result result)
{
    return hash::DescribeResult(static_cast<hash::Result>(result));
}

extern "C" xodk_hash_sha256 *xodk_hash_sha256_create(void)
{
    return new (std::nothrow) xodk_hash_sha256;
}

extern "C" void xodk_hash_sha256_destroy(xodk_hash_sha256 *hash)
{
    delete hash;
}

extern "C" void xodk_hash_sha256_add_bytes(xodk_hash_sha256 *hash, const void *data, size_t size)
{
    hash->AddBytes(std::span(static_cast<const std::byte *>(data), size));
}

extern "C" void xodk_hash_sha256_finish_digest(xodk_hash_sha256 *hash, uint8_t digest[XODK_HASH_SHA256_DIGEST_BYTES])
{
    hash::SHA256Digest finished = hash->FinishDigest();
    std::memcpy(digest, finished.data(), finished.size());
}

extern "C" void xodk_hash_bytes_sha256(const void *data, size_t size, uint8_t digest[XODK_HASH_SHA256_DIGEST_BYTES])
{
    hash::SHA256Digest finished = hash::HashBytesSHA256(std::span(static_cast<const std::byte *>(data), size));
    std::memcpy(digest, finished.data(), finished.size());
}

extern "C" xodk_hash_result xodk_hash_file_sha256(const char *path, uint8_t digest[XODK_HASH_SHA256_DIGEST_BYTES])
{
    hash::SHA256Digest finished;
    hash::Result result = hash::HashFileSHA256(path, &finished);
    std::memcpy(digest, finished.data(), finished.size());
    return static_cast<xodk_hash_result>(result);
}

extern "C" void xodk_hash_format_digest_hex(const uint8_t digest[XODK_HASH_SHA256_DIGEST_BYTES], char text[XODK_HASH_SHA256_HEX_CHARACTERS])
{
    hash::SHA256Digest value;
    std::memcpy(value.data(), digest, value.size());
    std::string hex = hash::FormatDigestHex(value);
    std::memcpy(text, hex.c_str(), hex.size() + 1);
}

extern "C" bool xodk_hash_parse_digest_hex(const char *text, uint8_t digest[XODK_HASH_SHA256_DIGEST_BYTES])
{
    hash::SHA256Digest value;
    if (!hash::ParseDigestHex(text, &value))
        return false;
    std::memcpy(digest, value.data(), value.size());
    return true;
}
