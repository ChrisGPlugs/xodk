// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// A transfer's disk side on a thread of its own, so the disk works while the network does: an upload's blocks are
// written while the next one is received, a download's next blocks are read while one is sent. Measured on a console
// with the same design in OXOS (2026-11-23 and 24): one after the other, 800 MB took 70 s to receive and 29 s to write,
// and went down at 8.9 MB/s; overlapped, 11.8 MB/s up and 10.7 down on the 100 Mbit port.

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

namespace dash {

// The blocks one transfer cycles through: BLOCK_BYTES each (the largest single disk transfer), BLOCK_COUNT of them.
inline constexpr size_t BLOCK_BYTES = 256 * 1024;
inline constexpr size_t BLOCK_COUNT = 6;

// A ring of blocks between a producer thread and a consumer thread, each block handed over with its length.
class BlockRing {
public:
    // Allocates the blocks; false when there is no memory for them.
    [[nodiscard]] bool Allocate();

    // The producer: the next free block, after waiting for one; null once the ring is closed.
    [[nodiscard]] char *TakeFree();
    // The producer: the block TakeFree gave, filled with length bytes (0: the end), handed to the consumer.
    void Fill(size_t length);

    // The consumer: the next filled block and its length, after waiting for one; null once the ring is closed.
    [[nodiscard]] char *TakeFilled(size_t *length);
    // The consumer: the block TakeFilled gave, free again.
    void Release();

    // Wakes both sides for good: every wait from now on returns null.
    void Close();

private:
    std::mutex lock;
    std::condition_variable changed;
    std::array<std::unique_ptr<char[]>, BLOCK_COUNT> blocks;
    std::array<size_t, BLOCK_COUNT> lengths{};
    size_t filledCount = 0;      // blocks filled and not yet released
    bool consumerHolds = false;  // the consumer took a filled block and has not released it
    size_t produceAt = 0;        // the block the producer fills next
    size_t consumeAt = 0;        // the block the consumer takes next
    bool closed = false;         // Close was called
};

// An upload's writes: the session receives into free blocks, the writer thread writes them to the file in order.
class DiskWriter {
public:
    ~DiskWriter();

    // Starts writing to descriptor (positioned where the upload starts); false when there is no memory.
    [[nodiscard]] bool Start(int descriptor);

    // The next free block, after waiting for one; null once a write has failed.
    [[nodiscard]] char *TakeBlock();
    // Queues the block TakeBlock gave, holding length (more than 0) bytes.
    void QueueBlock(size_t length);
    // Hands the block TakeBlock gave back unused.
    void ReturnBlock();

    // Waits until every queued block is written and the writer has ended; the first failed write's errno, else 0.
    [[nodiscard]] int Finish();

private:
    void WriteBlocks();

    BlockRing ring;
    int descriptor = -1;
    std::thread writer;
    bool blockTaken = false;     // TakeBlock gave a block not yet queued or returned
    std::atomic<int> error = 0;  // the first failed write's errno
};

// A download's reads: the reader thread reads the file ahead into free blocks, the session sends them in order.
class DiskReader {
public:
    ~DiskReader();

    // Starts reading descriptor from where it is positioned; false when there is no memory.
    [[nodiscard]] bool Start(int descriptor);

    // The next block read, after waiting for it, and its bytes in length: 0 at the end of the file. Null when a read
    // failed (Error says why). A block goes back with ReturnBlock once sent.
    [[nodiscard]] char *TakeBlock(size_t *length);
    void ReturnBlock();

    // The failed read's errno, 0 when none failed.
    [[nodiscard]] int Error() const;

private:
    void ReadBlocks();

    BlockRing ring;
    int descriptor = -1;
    std::thread reader;
    std::atomic<int> error = 0;  // set by the reader before it hands over its last block
};

}  // namespace dash
