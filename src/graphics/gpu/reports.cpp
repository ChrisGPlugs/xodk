// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Reports (<xodk/graphics/gpu.hpp>): the slots NV097_GET_REPORT writes the 3D engine's pixel count into, one uncached
// page the report DMA object covers (start_and_stop.cpp binds it as the 3D class's report object). A slot is 16 bytes: a
// 64-bit time stamp, the count, a word the GPU writes 0 into (nxdk_pgraph_tests' zpass tests). The GPU never writes a
// time stamp of 0, so 0 marks a slot not written yet.

#include "graphics/gpu/driver.h"

namespace xodk::graphics::gpu {

namespace {

volatile uint32_t *SlotWords(uint32_t slot)
{
    return driver.reportBuffer + ReportOffset(slot) / 4;
}

}  // namespace

uint32_t ReportOffset(uint32_t slot)
{
    return (slot % REPORT_SLOTS) * REPORT_SLOT_BYTES;
}

void ClearReport(uint32_t slot)
{
    if (driver.reportBuffer == nullptr)
        return;
    volatile uint32_t *words = SlotWords(slot);
    for (int word = 0; word < 4; word++)
        words[word] = 0;
}

bool IsReportWritten(uint32_t slot)
{
    if (driver.reportBuffer == nullptr)
        return true;
    volatile uint32_t *words = SlotWords(slot);
    return words[0] != 0 || words[1] != 0;
}

uint32_t ReadReport(uint32_t slot)
{
    if (driver.reportBuffer == nullptr)
        return 0;
    // The count is the slot's third word, after the time stamp.
    return SlotWords(slot)[2];
}

}  // namespace xodk::graphics::gpu
