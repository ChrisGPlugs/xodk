// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The random generator TLS runs on (random.h). The console has no random-number hardware, so the seed comes from:
// - the processor's timing jitter (the strong source): the time-stamp counter read around a walk over a buffer larger
//   than the cache, many times; interrupts (timer, NIC, USB, GPU, audio), memory refresh and bus contention make the
//   gaps vary. The gaps go through SHA-256, counting at most one bit of entropy per 16 gaps, and a health check
//   refuses a source whose gaps barely vary (a stuck counter);
// - the seed file (an earlier run's generator output, so entropy accumulates across runs), mixed in as the
//   personalisation string with the console's serial number, MAC address and clocks, which tell consoles apart but
//   are not secret.
// After seeding, a new seed file is written. The generator is Mbed TLS's CTR_DRBG (AES-256, NIST SP 800-90A), which
// reseeds from the jitter source every 10 000 requests.

#include "network/tls/random.h"

#include "network/tls/mbedtls_platform.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <xodk/console/saves.hpp>
#include <xodk/network/network.hpp>
#include <xodk/network/tls.hpp>
#include "runtime/kernel/kernel.h"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/sha256.h>
#include <psa/crypto.h>

namespace xodk::network::tls {

namespace {

// --- The timing jitter source

// Gaps gathered for one 32-byte output: at one bit per 16 gaps, 256 bits.
constexpr size_t JITTER_GAPS = 4096;
// Reads of the walk buffer between two time stamps.
constexpr int WALK_STEPS = 8;
// Larger than the Pentium III's 128 KB second-level cache, so the walk reaches memory.
constexpr size_t WALK_BYTES = 256 * 1024;
// The health check: fewer different gap values than this among the gaps means the source is not working.
constexpr size_t FEWEST_DISTINCT_GAPS = 32;
constexpr size_t JITTER_OUTPUT_BYTES = 32;

uint64_t ReadTimeStamp()
{
    uint32_t low = 0;
    uint32_t high = 0;
    __asm__ __volatile__("rdtsc" : "=a"(low), "=d"(high));
    return (static_cast<uint64_t>(high) << 32) | low;
}

// Mbed TLS's entropy source callback: 32 bytes of SHA-256 over JITTER_GAPS timing gaps.
int CollectTimingJitter(void *, unsigned char *output, size_t length, size_t *produced)
{
    *produced = 0;
    auto *walk = static_cast<uint8_t *>(std::malloc(WALK_BYTES));
    if (walk == nullptr)
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    mbedtls_sha256_starts(&hash, 0);
    // Which of 256 low-byte values the gaps took: the health check.
    uint8_t seen[256 / 8] = {};
    uint64_t previous = ReadTimeStamp();
    uint32_t position = static_cast<uint32_t>(previous);
    for (size_t gap = 0; gap < JITTER_GAPS; gap++) {
        for (int step = 0; step < WALK_STEPS; step++) {
            // A linear congruential walk: each read's address depends on the last read, so the processor cannot
            // run ahead of it.
            position = position * 1664525u + 1013904223u + walk[position % WALK_BYTES];
            walk[(position >> 7) % WALK_BYTES] ^= static_cast<uint8_t>(position);
        }
        uint64_t now = ReadTimeStamp();
        auto delta = static_cast<uint32_t>(now - previous);
        previous = now;
        seen[(delta & 0xFF) / 8] |= static_cast<uint8_t>(1u << (delta & 7));
        mbedtls_sha256_update(&hash, reinterpret_cast<const unsigned char *>(&delta), sizeof(delta));
    }
    uint64_t interruptTime = KeQueryInterruptTime();
    mbedtls_sha256_update(&hash, reinterpret_cast<const unsigned char *>(&interruptTime), sizeof(interruptTime));
    unsigned char digest[JITTER_OUTPUT_BYTES];
    mbedtls_sha256_finish(&hash, digest);
    mbedtls_sha256_free(&hash);
    std::free(walk);

    size_t distinct = 0;
    for (uint8_t bits : seen)
        distinct += static_cast<size_t>(__builtin_popcount(bits));
    if (distinct < FEWEST_DISTINCT_GAPS)
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    *produced = length < sizeof(digest) ? length : sizeof(digest);
    std::memcpy(output, digest, *produced);
    mbedtls_platform_zeroize(digest, sizeof(digest));
    return 0;
}

// --- The generator

constexpr size_t SEED_FILE_BYTES = 64;
constexpr const char *SEED_FILE_NAME = "xodk_random_seed.bin";

mbedtls_entropy_context entropy;
mbedtls_ctr_drbg_context generator;
std::once_flag seeding;
std::atomic<bool> seeded = false;
// The seed file's path: empty for the title's folder (found when seeding), "-" for none.
std::string seedFilePath;
RandomInfo info{};

// The seed file's path, made from the title's save folder when the title did not set one; empty for none.
std::string SeedFilePath()
{
    if (seedFilePath == "-")
        return {};
    if (!seedFilePath.empty())
        return seedFilePath;
    std::string folder;
    if (console::saves::PrepareTitleFolder(&folder) != console::saves::SaveResult::SUCCESS)
        return {};
    return folder + SEED_FILE_NAME;
}

// The personalisation string: the earlier seed, then what tells this console and this moment apart.
size_t MakePersonalisation(const std::string &seedPath, unsigned char *buffer, size_t size)
{
    size_t length = 0;
    if (!seedPath.empty()) {
        if (FILE *file = std::fopen(seedPath.c_str(), "rb"); file != nullptr) {
            size_t read = std::fread(buffer, 1, SEED_FILE_BYTES, file);
            std::fclose(file);
            if (read == SEED_FILE_BYTES) {
                length = read;
                info.seedFileRead = true;
            }
        }
    }
    struct {
        uint8_t serialNumber[12];
        uint8_t macAddress[6];
        uint64_t timeStamp;
        uint64_t interruptTime;
        LARGE_INTEGER systemTime;
        DWORD tickCount;
    } console{};
    ULONG type = 0;
    ExQueryNonVolatileSetting(XC_FACTORY_SERIAL_NUMBER, &type, console.serialNumber, sizeof(console.serialNumber), nullptr);
    std::memcpy(console.macAddress, GetAddresses().macAddress.data(), sizeof(console.macAddress));
    console.timeStamp = ReadTimeStamp();
    console.interruptTime = KeQueryInterruptTime();
    KeQuerySystemTime(&console.systemTime);
    console.tickCount = KeTickCount;
    size_t copied = sizeof(console) < size - length ? sizeof(console) : size - length;
    std::memcpy(buffer + length, &console, copied);
    return length + copied;
}

// Writes a fresh seed for the next run; the generator's output, so it says nothing about what it gives TLS.
void WriteSeedFile(const std::string &seedPath)
{
    if (seedPath.empty())
        return;
    unsigned char seed[SEED_FILE_BYTES];
    if (mbedtls_ctr_drbg_random(&generator, seed, sizeof(seed)) != 0)
        return;
    if (FILE *file = std::fopen(seedPath.c_str(), "wb"); file != nullptr) {
        info.seedFileWritten = std::fwrite(seed, 1, sizeof(seed), file) == sizeof(seed);
        info.seedFileWritten = std::fclose(file) == 0 && info.seedFileWritten;
    }
    mbedtls_platform_zeroize(seed, sizeof(seed));
}

void Seed()
{
    auto started = std::chrono::steady_clock::now();
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&generator);
    if (mbedtls_entropy_add_source(&entropy, CollectTimingJitter, nullptr, JITTER_OUTPUT_BYTES, MBEDTLS_ENTROPY_SOURCE_STRONG) != 0)
        return;
    std::string seedPath = SeedFilePath();
    unsigned char personalisation[MBEDTLS_CTR_DRBG_MAX_SEED_INPUT - MBEDTLS_CTR_DRBG_ENTROPY_LEN];
    size_t length = MakePersonalisation(seedPath, personalisation, sizeof(personalisation));
    int result = mbedtls_ctr_drbg_seed(&generator, mbedtls_entropy_func, &entropy, personalisation, length);
    mbedtls_platform_zeroize(personalisation, sizeof(personalisation));
    if (result != 0)
        return;
    info.seedingMilliseconds = static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    WriteSeedFile(seedPath);
    info.seeded = true;
    seeded = true;
}

}  // namespace

// --- The generator's users

bool StartRandom()
{
    std::call_once(seeding, Seed);
    return seeded;
}

int GenerateRandomBytes(void *, unsigned char *output, size_t length)
{
    if (!StartRandom())
        return MBEDTLS_ERR_CTR_DRBG_ENTROPY_SOURCE_FAILED;
    return mbedtls_ctr_drbg_random(&generator, output, length);
}

void SetRandomSeedFile(const char *path)
{
    seedFilePath = path == nullptr ? "-" : path;
}

Result GenerateRandom(std::span<std::byte> output)
{
    if (!StartMbedTls())
        return Result::NO_RANDOMNESS;
    // CTR_DRBG gives at most MBEDTLS_CTR_DRBG_MAX_REQUEST bytes a call.
    while (!output.empty()) {
        size_t count = output.size() < MBEDTLS_CTR_DRBG_MAX_REQUEST ? output.size() : MBEDTLS_CTR_DRBG_MAX_REQUEST;
        if (GenerateRandomBytes(nullptr, reinterpret_cast<unsigned char *>(output.data()), count) != 0)
            return Result::NO_RANDOMNESS;
        output = output.subspan(count);
    }
    return Result::SUCCESS;
}

RandomInfo GetRandomInfo()
{
    return info;
}

}  // namespace xodk::network::tls

// PSA's random generator (MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG): the same CTR_DRBG. PSA runs only after StartMbedTls.
extern "C" psa_status_t mbedtls_psa_external_get_random(mbedtls_psa_external_random_context_t *, uint8_t *output, size_t size,
                                                        size_t *length)
{
    *length = 0;
    while (*length < size) {
        size_t count = size - *length < MBEDTLS_CTR_DRBG_MAX_REQUEST ? size - *length : MBEDTLS_CTR_DRBG_MAX_REQUEST;
        if (xodk::network::tls::GenerateRandomBytes(nullptr, output + *length, count) != 0)
            return PSA_ERROR_INSUFFICIENT_ENTROPY;
        *length += count;
    }
    return PSA_SUCCESS;
}
