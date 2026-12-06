// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SHA-256 (FIPS 180-4) of bytes, of a file, or of data that arrives in pieces (a download, a file read in parts), with
// its digest as hex text the way release pages and checksum files write it. Mbed TLS's SHA-256 inside, its names
// private. The C API is <xodk/crypto/hash.h>.
//
//     hash::SHA256Digest expected;
//     if (!hash::ParseDigestHex("sha256:9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08", &expected))
//         return;
//     hash::SHA256Digest digest;
//     if (hash::HashFileSHA256("E:\\XODK\\update.zip", &digest) == hash::Result::SUCCESS && digest == expected)
//         std::printf("update.zip is whole\n");
//
// Built for the PC as well, for the host tests.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace xodk::crypto::hash {

// --- Results

enum class Result : uint8_t {
    SUCCESS,
    FILE_NOT_FOUND,  // the file or its folder is not there
    READ_FAILED,     // the file is there but could not be read
};

[[nodiscard]] const char *DescribeResult(Result result);

// --- SHA-256

inline constexpr size_t SHA256_DIGEST_BYTES = 32;

using SHA256Digest = std::array<std::byte, SHA256_DIGEST_BYTES>;

// A SHA-256 hash fed in pieces: AddBytes as the data arrives, then FinishDigest. After FinishDigest it starts over, ready
// for new data. Copies and moves (it holds no pointers).
class SHA256Hash {
public:
    SHA256Hash();

    // Adds data to what the hash has seen.
    void AddBytes(std::span<const std::byte> data);

    // The digest of everything added since the start (or the last FinishDigest); then starts over.
    [[nodiscard]] SHA256Digest FinishDigest();

private:
    // Mbed TLS's SHA-256 state (mbedtls_sha256_context: a 64-byte block, the counts and the SHA-224 flag), held here so
    // the header needs none of Mbed TLS's; hash.cpp checks that it fits.
    static constexpr size_t STATE_BYTES = 112;
    alignas(8) std::array<std::byte, STATE_BYTES> state;
};

// The SHA-256 digest of data.
[[nodiscard]] SHA256Digest HashBytesSHA256(std::span<const std::byte> data);

[[nodiscard]] SHA256Digest HashBytesSHA256(std::string_view text);

// The SHA-256 digest of the whole file at path, read in pieces (any size; little memory).
[[nodiscard]] Result HashFileSHA256(const char *path, SHA256Digest *digest);

// --- Digests as text

// The digest as lower-case hex: 64 characters for SHA-256.
[[nodiscard]] std::string FormatDigestHex(const SHA256Digest &digest);

// Reads a digest from hex text (either case), with or without the "sha256:" in front that GitHub's release API writes;
// false when the text is not 64 hex digits.
[[nodiscard]] bool ParseDigestHex(std::string_view text, SHA256Digest *digest);

}  // namespace xodk::crypto::hash
