// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Memory the heap gives back is free again: after rounds of blocks below dlmalloc's mapping threshold, all freed and
// trimmed, every byte is either free or still the heap's, and the free memory does not fall from round to round
// (dlmalloc joins mappings that lie end to end into one segment and returns it with one munmap); one munmap over two
// adjacent mappings releases both; and a munmap of part of a mapping decommits only that part (the free memory rises by
// exactly those pages). Each check prints "heap_release: PASS ..." or "heap_release: FAIL ..." to the debug output.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <sys/mman.h>
#include <chrono>
#include <thread>
#include <vector>
#include <xodk.hpp>

#include "test_status.hpp"

namespace status = tests::status;
using xodk::runtime::memory::GetAvailableMemoryBytes;

namespace {

int passed = 0;
int failed = 0;

// Slack for the heap's bookkeeping and the kernel's own pages (page tables, the allocation records).
constexpr long long HEAP_KEEPS_BYTES = 512 * 1024;

constexpr size_t MAPPING_BYTES = 64 * 1024;

void Report(bool good, const char *check, const char *detail)
{
    if (good)
        passed++;
    else
        failed++;
    status::Report(good ? status::Verdict::PASS : status::Verdict::FAIL, "heap_release: %s %s %s\n", good ? "PASS" : "FAIL", check, detail);
}

long long FreeBytes()
{
    return static_cast<long long>(GetAvailableMemoryBytes());
}


// The bytes the heap holds from the system: its blocks in use and its free space.
long long HeapBytes()
{
    struct mallinfo heap = mallinfo();
    return static_cast<long long>(heap.uordblks + heap.fordblks);
}

void TestHeapRounds()
{
    long long before = FreeBytes() + HeapBytes();
    long long firstRound = 0;
    long long lastRound = 0;
    long long worstMissing = 0;
    for (int round = 0; round < 4; round++) {
        std::vector<void *> blocks;
        for (int index = 0; index < 300; index++) {
            void *block = std::malloc(30000);
            if (block != nullptr)
                std::memset(block, 1, 30000);
            blocks.push_back(block);
        }
        for (void *block : blocks)
            std::free(block);
        malloc_trim(0);
        long long now = FreeBytes();
        long long held = HeapBytes();
        // what the heap gave back but the system did not get
        long long missing = before - (now + held);
        if (missing > worstMissing)
            worstMissing = missing;
        if (round == 0)
            firstRound = now;
        lastRound = now;
        status::Report(status::Verdict::INFO, "heap_release: INFO round %d: %lld KB free, the heap holds %lld KB\n", round, now / 1024, held / 1024);
    }
    char detail[128];
    std::snprintf(detail, sizeof(detail), "(%lld KB neither free nor the heap's at the worst; %lld KB free after the first round, %lld after the last)",
                  worstMissing / 1024, firstRound / 1024, lastRound / 1024);
    Report(worstMissing <= HEAP_KEEPS_BYTES && firstRound - lastRound <= HEAP_KEEPS_BYTES, "freed heap segments go back", detail);
}

void TestAdjacentMappings()
{
    // Mappings until two lie end to end (the kernel usually places the next one right after the last).
    std::vector<uint8_t *> mappings;
    uint8_t *first = nullptr;
    uint8_t *second = nullptr;
    for (int attempt = 0; attempt < 16 && first == nullptr; attempt++) {
        void *mapping = mmap(nullptr, MAPPING_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping == MAP_FAILED)
            break;
        auto *bytes = static_cast<uint8_t *>(mapping);
        for (uint8_t *other : mappings) {
            if (other + MAPPING_BYTES == bytes) {
                first = other;
                second = bytes;
            } else if (bytes + MAPPING_BYTES == other) {
                first = bytes;
                second = other;
            }
        }
        mappings.push_back(bytes);
    }
    if (first == nullptr) {
        status::Report(status::Verdict::INFO, "heap_release: INFO no two adjacent mappings in 16, the joined munmap is not checked\n");
    } else {
        std::memset(first, 2, MAPPING_BYTES * 2);
        long long before = FreeBytes();
        bool unmapped = munmap(first, MAPPING_BYTES * 2) == 0;
        long long given = FreeBytes() - before;
        char detail[96];
        std::snprintf(detail, sizeof(detail), "(munmap %s, %lld KB given back of %zu)", unmapped ? "succeeded" : "failed", given / 1024,
                      MAPPING_BYTES * 2 / 1024);
        Report(unmapped && given == static_cast<long long>(MAPPING_BYTES * 2), "one munmap releases two adjacent mappings", detail);
    }
    for (uint8_t *mapping : mappings) {
        if (mapping != first && mapping != second)
            munmap(mapping, MAPPING_BYTES);
    }
}

void TestPartialMapping()
{
    void *mapping = mmap(nullptr, MAPPING_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping == MAP_FAILED) {
        Report(false, "a partial munmap decommits its part", "(no mapping)");
        return;
    }
    auto *bytes = static_cast<uint8_t *>(mapping);
    std::memset(bytes, 3, MAPPING_BYTES);
    long long before = FreeBytes();
    bool unmapped = munmap(bytes + MAPPING_BYTES / 2, MAPPING_BYTES / 2) == 0;
    long long tail = FreeBytes() - before;
    bool headReadable = bytes[0] == 3 && bytes[MAPPING_BYTES / 2 - 1] == 3;
    before = FreeBytes();
    munmap(bytes, MAPPING_BYTES / 2);
    long long head = FreeBytes() - before;
    char detail[128];
    std::snprintf(detail, sizeof(detail), "(munmap %s, tail %lld KB and then head %lld KB given back of %zu each, head %s)",
                  unmapped ? "succeeded" : "failed", tail / 1024, head / 1024, MAPPING_BYTES / 2 / 1024, headReadable ? "kept" : "lost");
    Report(unmapped && headReadable && tail == static_cast<long long>(MAPPING_BYTES / 2) && head == static_cast<long long>(MAPPING_BYTES / 2),
           "a partial munmap decommits its part", detail);
}

}  // namespace

int main()
{
    status::Start("heap_release", 3);
    status::Begin("heap segments");
    TestHeapRounds();
    status::Begin("adjacent mappings");
    TestAdjacentMappings();
    status::Begin("part of a mapping");
    TestPartialMapping();
    std::printf("heap_release: done, %d passed, %d failed\n", passed, failed);
    status::Finish();
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}
