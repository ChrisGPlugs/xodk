// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The GP DSP's scratch memory: a page table the APU reads (register 0x2040,
// its last valid entry in 0x20D4), each entry one 4 KiB page of system memory. Scratch offset 0 holds the program the
// GP's boot loader reads (two pages); the effects' delay lines are allocated after it, a run of pages each, mapped as
// they are needed. The table's entries up to the limit register are always valid: a page is entered before the limit
// is raised past it, and the limit is never lowered while the GP runs.

#include "audio/apu/driver.h"

#include <algorithm>
#include <bitset>
#include <cstring>

namespace xodk::audio::apu {

namespace {

// 2048 entries: 8 MiB of scratch, inside the 16 MiB a DMA command block's 24-bit offsets reach.
constexpr uint32_t SCRATCH_PAGES = 2048;
constexpr uint32_t PROGRAM_PAGES = 2;

volatile PrdEntry *pageTable = nullptr;
// The pages (virtual addresses) by entry; the first mappedPages are entered in the table.
void *pages[SCRATCH_PAGES];
uint32_t mappedPages = 0;
// The pages an allocation holds (the program's two included).
std::bitset<SCRATCH_PAGES> usedPages;

uint32_t PhysicalAddressOf(const volatile void *pointer)
{
    return static_cast<uint32_t>(MmGetPhysicalAddress(const_cast<void *>(pointer)));
}

void *AllocatePage()
{
    return MmAllocateContiguousMemoryEx(PAGE_SIZE, 0, 0xFFFFFFFF, PAGE_SIZE, PAGE_READWRITE);
}

// Enters pages up to (not including) count in the table, then raises the limit; false when memory runs out.
bool MapPagesUpTo(uint32_t count)
{
    while (mappedPages < count) {
        void *page = AllocatePage();
        if (page == nullptr)
            return false;
        memset(page, 0, PAGE_SIZE);
        pages[mappedPages] = page;
        pageTable[mappedPages].physicalAddress = PhysicalAddressOf(page);
        pageTable[mappedPages].lengthAndFormat = PAGE_SIZE;
        mappedPages++;
        WriteRegister(GP_PROGRAM_ENTRY_LIMIT, mappedPages - 1);
    }
    return true;
}

// Calls copy(page memory, bytes) for each page piece of the range offset .. offset + bytes.
template <typename Copy>
void ForEachPiece(uint32_t offset, uint32_t bytes, Copy copy)
{
    uint32_t done = 0;
    while (done < bytes) {
        uint32_t position = offset + done;
        uint32_t page = position / PAGE_SIZE;
        uint32_t inPage = position % PAGE_SIZE;
        uint32_t piece = std::min(bytes - done, PAGE_SIZE - inPage);
        if (page >= mappedPages)
            return;
        copy(static_cast<uint8_t *>(pages[page]) + inPage, done, piece);
        done += piece;
    }
}

}  // namespace

bool StartScratch()
{
    pageTable = static_cast<volatile PrdEntry *>(MmAllocateContiguousMemoryEx(SCRATCH_PAGES * sizeof(PrdEntry), 0, 0xFFFFFFFF, 0x4000, PAGE_READWRITE));
    if (pageTable == nullptr)
        return false;
    memset(const_cast<PrdEntry *>(pageTable), 0, SCRATCH_PAGES * sizeof(PrdEntry));
    mappedPages = 0;
    usedPages.reset();
    WriteRegister(GP_PROGRAM_ENTRIES_ADDRESS, PhysicalAddressOf(pageTable));
    if (!MapPagesUpTo(PROGRAM_PAGES))
        return false;
    usedPages.set(0);
    usedPages.set(1);
    return true;
}

void StopScratch()
{
    for (uint32_t page = 0; page < mappedPages; page++)
        MmFreeContiguousMemory(pages[page]);
    mappedPages = 0;
    usedPages.reset();
    if (pageTable != nullptr)
        MmFreeContiguousMemory(const_cast<PrdEntry *>(pageTable));
    pageTable = nullptr;
}

uint32_t AllocateScratch(uint32_t bytes)
{
    uint32_t count = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    if (count == 0 || count > SCRATCH_PAGES - PROGRAM_PAGES)
        return 0;
    for (uint32_t first = PROGRAM_PAGES; first + count <= SCRATCH_PAGES; first++) {
        uint32_t run = 0;
        while (run < count && !usedPages.test(first + run))
            run++;
        if (run < count) {
            first += run;
            continue;
        }
        if (!MapPagesUpTo(first + count))
            return 0;
        for (uint32_t page = first; page < first + count; page++) {
            usedPages.set(page);
            memset(pages[page], 0, PAGE_SIZE);
        }
        return first * PAGE_SIZE;
    }
    return 0;
}

void FreeScratch(uint32_t offset, uint32_t bytes)
{
    uint32_t first = offset / PAGE_SIZE;
    uint32_t count = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    for (uint32_t page = first; page < first + count && page < SCRATCH_PAGES; page++) {
        if (page >= PROGRAM_PAGES)
            usedPages.reset(page);
    }
}

void WriteScratch(uint32_t offset, const void *data, uint32_t bytes)
{
    ForEachPiece(offset, bytes, [data](uint8_t *memory, uint32_t done, uint32_t piece) {
        memcpy(memory, static_cast<const uint8_t *>(data) + done, piece);
    });
}

void ReadScratch(uint32_t offset, void *data, uint32_t bytes)
{
    ForEachPiece(offset, bytes, [data](uint8_t *memory, uint32_t done, uint32_t piece) {
        memcpy(static_cast<uint8_t *>(data) + done, memory, piece);
    });
}

}  // namespace xodk::audio::apu
