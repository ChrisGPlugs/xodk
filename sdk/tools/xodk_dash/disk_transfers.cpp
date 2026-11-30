// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Uploads' and downloads' disk work on threads of their own (disk_transfers.hpp), on the C library's descriptors: each
// read and write is one kernel call for the whole block.

#include "disk_transfers.hpp"

#include <SDL3/SDL.h>
#include <cerrno>
#include <new>
#include <unistd.h>

namespace dash {

// --- The ring of blocks

bool BlockRing::Allocate()
{
    for (std::unique_ptr<char[]> &block : blocks) {
        block.reset(new (std::nothrow) char[BLOCK_BYTES]);
        if (block == nullptr)
            return false;
    }
    return true;
}

char *BlockRing::TakeFree()
{
    std::unique_lock guard(lock);
    changed.wait(guard, [this] {
        return closed || filledCount < BLOCK_COUNT;
    });
    if (closed)
        return nullptr;
    return blocks[produceAt].get();
}

void BlockRing::Fill(size_t length)
{
    {
        std::lock_guard guard(lock);
        lengths[produceAt] = length;
        produceAt = (produceAt + 1) % BLOCK_COUNT;
        filledCount++;
    }
    changed.notify_all();
}

char *BlockRing::TakeFilled(size_t *length)
{
    std::unique_lock guard(lock);
    changed.wait(guard, [this] {
        return closed || filledCount > (consumerHolds ? 1u : 0u);
    });
    if (closed)
        return nullptr;
    consumerHolds = true;
    *length = lengths[consumeAt];
    return blocks[consumeAt].get();
}

void BlockRing::Release()
{
    {
        std::lock_guard guard(lock);
        consumeAt = (consumeAt + 1) % BLOCK_COUNT;
        filledCount--;
        consumerHolds = false;
    }
    changed.notify_all();
}

void BlockRing::Close()
{
    {
        std::lock_guard guard(lock);
        closed = true;
    }
    changed.notify_all();
}

// --- Uploads

DiskWriter::~DiskWriter()
{
    if (writer.joinable()) {
        ring.Close();
        writer.join();
    }
}

bool DiskWriter::Start(int file)
{
    descriptor = file;
    if (!ring.Allocate())
        return false;
    writer = std::thread(&DiskWriter::WriteBlocks, this);
    return true;
}

char *DiskWriter::TakeBlock()
{
    char *block = ring.TakeFree();
    if (block == nullptr || error.load() != 0)
        return nullptr;
    blockTaken = true;
    return block;
}

void DiskWriter::QueueBlock(size_t length)
{
    blockTaken = false;
    ring.Fill(length);
}

void DiskWriter::ReturnBlock()
{
    // The block stays the next free one: nothing was handed over.
    blockTaken = false;
}

int DiskWriter::Finish()
{
    // The end: an empty block after the queued ones (TakeFree waits for room for it).
    if (blockTaken || ring.TakeFree() != nullptr)
        ring.Fill(0);
    blockTaken = false;
    writer.join();
    return error.load();
}

// The writer thread: the queued blocks in order until the empty one; after a failed write the rest are only released.
// Above the session's priority, so the disk does not wait for the session's time slice when a write ends (OXOS on a
// console, 2026-11-23: at the same priority a busy session doubled the time spent writing).
void DiskWriter::WriteBlocks()
{
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    for (;;) {
        size_t length = 0;
        char *block = ring.TakeFilled(&length);
        if (block == nullptr || length == 0)
            return;
        size_t written = 0;
        while (error.load() == 0 && written < length) {
            ssize_t count = write(descriptor, block + written, length - written);
            if (count <= 0)
                error = count < 0 ? errno : ENOSPC;
            else
                written += static_cast<size_t>(count);
        }
        ring.Release();
    }
}

// --- Downloads

DiskReader::~DiskReader()
{
    if (reader.joinable()) {
        ring.Close();
        reader.join();
    }
}

bool DiskReader::Start(int file)
{
    descriptor = file;
    if (!ring.Allocate())
        return false;
    reader = std::thread(&DiskReader::ReadBlocks, this);
    return true;
}

char *DiskReader::TakeBlock(size_t *length)
{
    char *block = ring.TakeFilled(length);
    if (block != nullptr && *length == 0 && error.load() != 0)
        return nullptr;
    return block;
}

void DiskReader::ReturnBlock()
{
    ring.Release();
}

int DiskReader::Error() const
{
    return error.load();
}

// The reader thread: blocks in order until the end of the file or a failed read, either of which hands over an empty
// block; it stops early when the ring is closed (a download that ended before the file did).
void DiskReader::ReadBlocks()
{
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    for (;;) {
        char *block = ring.TakeFree();
        if (block == nullptr)
            return;
        ssize_t count = read(descriptor, block, BLOCK_BYTES);
        if (count < 0)
            error = errno;
        size_t length = count > 0 ? static_cast<size_t>(count) : 0;
        ring.Fill(length);
        if (length == 0)
            return;
    }
}

}  // namespace dash
