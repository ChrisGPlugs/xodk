// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// XODK_MEMORY_128MB: a title built with it gets all of a 128 MB console's memory. It takes the heap in 1 MB blocks
// until the allocator refuses or LOOKED_FOR_BYTES are taken, and checks it got more than 64 MB. On a 64 MB console (or
// without the setting, the XBE keeping the title to 64 MB) it cannot, and says so.

#include "test_status.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <xodk.hpp>

namespace status = tests::status;

namespace {

constexpr size_t MEGABYTE = 1024 * 1024;
constexpr size_t LOOKED_FOR_BYTES = 96 * MEGABYTE;
constexpr size_t RETAIL_BYTES = 64 * MEGABYTE;

}  // namespace

int main()
{
    status::Start("memory_128mb", 1);
    status::Begin("the heap past 64 MB");
    size_t total = xodk::runtime::memory::GetTotalMemoryBytes();
    status::Report(status::Verdict::INFO, "memory_128mb: %zu MB on the console, %zu MB free\n", total / MEGABYTE,
                   xodk::runtime::memory::GetAvailableMemoryBytes() / MEGABYTE);
    std::vector<void *> blocks;
    while (blocks.size() * MEGABYTE < LOOKED_FOR_BYTES) {
        void *block = std::malloc(MEGABYTE);
        if (block == nullptr)
            break;
        blocks.push_back(block);
    }
    size_t taken = blocks.size() * MEGABYTE;
    for (void *block : blocks)
        std::free(block);
    if (total <= RETAIL_BYTES) {
        status::Report(status::Verdict::INFO, "memory_128mb: a 64 MB console: %zu MB taken, nothing past 64 MB to check\n", taken / MEGABYTE);
    } else {
        status::Report(taken > RETAIL_BYTES ? status::Verdict::PASS : status::Verdict::FAIL, "memory_128mb: the heap took %zu MB of a 128 MB console\n",
                       taken / MEGABYTE);
    }
    status::Finish();
    std::printf("memory_128mb: done\n");
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}
