// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The crypto area on the build machine (src/crypto): SHA-256 gives FIPS 180-4's example digests, the same digest
// however the data is split into pieces, a file's digest as Python's hashlib computes it, and digests as hex text both
// ways; the C API reaches the same code. Each check prints "crypto_host: PASS name" or "crypto_host: FAIL name" with what
// it got; the exit status is the number of failures.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>
#include <xodk/crypto/hash.h>
#include <xodk/crypto/hash.hpp>

using namespace xodk::crypto;

namespace {

int failures = 0;

void Check(const std::string &name, const std::string &got, const std::string &wanted)
{
    if (got == wanted) {
        std::printf("crypto_host: PASS %s\n", name.c_str());
        return;
    }
    failures++;
    std::printf("crypto_host: FAIL %s\n--- got:\n%s\n--- wanted:\n%s\n", name.c_str(), got.c_str(), wanted.c_str());
}

void Check(const std::string &name, bool passed)
{
    Check(name, passed ? "yes" : "no", "yes");
}

// Test data that is not a repeat of a short pattern: a linear congruential sequence.
std::vector<std::byte> MakeData(size_t size)
{
    std::vector<std::byte> data(size);
    uint32_t value = 12345;
    for (std::byte &item : data) {
        value = value * 1103515245 + 12345;
        item = static_cast<std::byte>(value >> 16);
    }
    return data;
}

// --- SHA-256

void TestKnownDigests()
{
    // FIPS 180-4's examples (NIST's "Examples with Intermediate Values", SHA-256).
    Check("SHA-256 of nothing", hash::FormatDigestHex(hash::HashBytesSHA256("")),
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    Check("SHA-256 of abc", hash::FormatDigestHex(hash::HashBytesSHA256("abc")),
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    Check("SHA-256 of two blocks", hash::FormatDigestHex(hash::HashBytesSHA256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    hash::SHA256Hash million;
    std::string thousand(1000, 'a');
    for (int count = 0; count < 1000; count++)
        million.AddBytes(std::as_bytes(std::span(thousand)));
    Check("SHA-256 of a million a's in pieces", hash::FormatDigestHex(million.FinishDigest()),
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    million.AddBytes(std::as_bytes(std::span(std::string_view("abc"))));
    Check("a hash starts over after FinishDigest", hash::FormatDigestHex(million.FinishDigest()),
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

void TestPieces()
{
    std::vector<std::byte> data = MakeData(100000);
    hash::SHA256Digest whole = hash::HashBytesSHA256(data);
    bool same = true;
    for (size_t pieceSize : {1u, 63u, 64u, 65u, 4096u, 99999u}) {
        hash::SHA256Hash pieces;
        for (size_t start = 0; start < data.size(); start += pieceSize)
            pieces.AddBytes(std::span(data).subspan(start, std::min(pieceSize, data.size() - start)));
        same = same && pieces.FinishDigest() == whole;
    }
    Check("the same digest however the data is split", same);
    hash::SHA256Hash copied;
    copied.AddBytes(std::span(data).first(500));
    hash::SHA256Hash copy = copied;
    copy.AddBytes(std::span(data).subspan(500));
    Check("a copied hash carries on", copy.FinishDigest() == whole);
}

void TestFile()
{
    std::filesystem::path folder = std::filesystem::temp_directory_path() / ("xodk_crypto_host_" + std::to_string(getpid()));
    std::filesystem::create_directories(folder);
    std::filesystem::path path = folder / "data.bin";
    std::vector<std::byte> data = MakeData(3 * 1024 * 1024 + 17);
    std::FILE *file = std::fopen(path.string().c_str(), "wb");
    bool written = file != nullptr && std::fwrite(data.data(), 1, data.size(), file) == data.size();
    if (file != nullptr)
        std::fclose(file);
    Check("the test file is written", written);

    hash::SHA256Digest digest;
    hash::Result result = hash::HashFileSHA256(path.string().c_str(), &digest);
    Check("HashFileSHA256 reads the file", hash::DescribeResult(result), "success");
    Check("a file's digest is its bytes' digest", digest == hash::HashBytesSHA256(data));
    std::string command = "python3 -I -c \"import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())\" " + path.string();
    std::string python;
    if (std::FILE *pipe = popen(command.c_str(), "r"); pipe != nullptr) {
        char line[128] = {};
        if (std::fgets(line, sizeof(line), pipe) != nullptr)
            python = std::string(line).substr(0, 64);
        pclose(pipe);
    }
    Check("a file's digest is Python hashlib's", hash::FormatDigestHex(digest), python);
    result = hash::HashFileSHA256((folder / "missing.bin").string().c_str(), &digest);
    Check("a missing file", hash::DescribeResult(result), hash::DescribeResult(hash::Result::FILE_NOT_FOUND));
    Check("a missing file's digest is zeros", digest == hash::SHA256Digest{});
    std::filesystem::remove_all(folder);
}

// --- Digests as text

void TestHex()
{
    constexpr std::string_view ABC = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    hash::SHA256Digest digest;
    Check("hex reads back", hash::ParseDigestHex(ABC, &digest) && digest == hash::HashBytesSHA256("abc"));
    Check("GitHub's sha256: prefix", hash::ParseDigestHex("sha256:" + std::string(ABC), &digest) && digest == hash::HashBytesSHA256("abc"));
    std::string upper(ABC);
    for (char &character : upper)
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    Check("upper-case hex", hash::ParseDigestHex(upper, &digest) && digest == hash::HashBytesSHA256("abc"));
    hash::SHA256Digest untouched = digest;
    Check("too short", !hash::ParseDigestHex(ABC.substr(1), &digest) && digest == untouched);
    Check("too long", !hash::ParseDigestHex(std::string(ABC) + "0", &digest) && digest == untouched);
    Check("not hex", !hash::ParseDigestHex("x" + std::string(ABC.substr(1)), &digest) && digest == untouched);
    Check("another algorithm's prefix", !hash::ParseDigestHex("sha512:" + std::string(ABC), &digest));
}

// --- The C API

void TestCApi()
{
    uint8_t digest[XODK_HASH_SHA256_DIGEST_BYTES];
    char text[XODK_HASH_SHA256_HEX_CHARACTERS];
    xodk_hash_bytes_sha256("abc", 3, digest);
    xodk_hash_format_digest_hex(digest, text);
    Check("C: SHA-256 of abc", text, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    xodk_hash_sha256 *pieces = xodk_hash_sha256_create();
    xodk_hash_sha256_add_bytes(pieces, "ab", 2);
    xodk_hash_sha256_add_bytes(pieces, "c", 1);
    uint8_t piecesDigest[XODK_HASH_SHA256_DIGEST_BYTES];
    xodk_hash_sha256_finish_digest(pieces, piecesDigest);
    xodk_hash_sha256_destroy(pieces);
    Check("C: in pieces", std::equal(digest, digest + sizeof(digest), piecesDigest));
    uint8_t parsed[XODK_HASH_SHA256_DIGEST_BYTES] = {};
    Check("C: hex reads back", xodk_hash_parse_digest_hex(text, parsed) && std::equal(digest, digest + sizeof(digest), parsed));
    Check("C: a missing file", xodk_hash_describe_result(xodk_hash_file_sha256("/nonexistent/xodk.bin", digest)),
          hash::DescribeResult(hash::Result::FILE_NOT_FOUND));
}

}  // namespace

int main()
{
    TestKnownDigests();
    TestPieces();
    TestFile();
    TestHex();
    TestCApi();
    std::printf("crypto_host: %d failed\n", failures);
    return failures;
}
