// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// A mock of a debugger's frame interface, written from OXOS's clean-room description of the debug kit's network sharing
// and not from XODK's driver: the interface object in the processor block's slot (KPRCB +0x24C), its nine thiscall
// methods (5 and 6 in assembly, so that the callee-pop convention is the spec's and not the compiler's), and calls of
// the title's four callbacks. It records the control methods it is called with, keeps the frames the title sends until
// the test completes them, and can answer ARP and echo UDP for lwIP on a thread of its own.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tests::nic_shared_card {

// The kinds of frame callback 1 takes.
inline constexpr uint32_t KIND_TO_TITLE = 0x600;
inline constexpr uint32_t KIND_BROADCAST = 0x601;

// The MAC address the mock gives the title (method 1).
inline constexpr std::array<uint8_t, 6> MOCK_TITLE_MAC = {0x00, 0x50, 0xF2, 0x12, 0x34, 0x56};

// What the mock puts in the slot.
enum class MockKind : uint8_t {
    VERSION_2,          // the version field present, version 2: method 8 exists
    NO_VERSION_FIELD,   // the word before the version is not the version mark (a debug monitor of XDK 4400)
    WRONG_SIGNATURE,    // not a frame interface
};

// A frame the title handed to method 5.
struct SentFrame {
    std::vector<uint8_t> bytes;
    void *context;
};

// Whether the slot held 0 before any Install (a real debugger's interface is never replaced).
[[nodiscard]] bool SlotWasEmpty();

// Puts a fresh mock in the slot; method 1 answers openResult.
void Install(MockKind kind, int32_t openResult);

// Puts 0 back in the slot.
void Remove();

// The control methods called since Install, in order ("1 2 8 3"); methods 5 and 6 are left out.
[[nodiscard]] std::string MethodLog();

// The queue lengths method 1 was called with, and whether any call came with ECX not the interface object.
[[nodiscard]] uint32_t OpenedReceiveQueue();
[[nodiscard]] uint32_t OpenedTransmitQueue();
[[nodiscard]] bool WrongObjectSeen();

// Method 6's answer, and whether method 5 completes each frame (callback 0) from inside the call.
void SetRoom(bool room);
void SetCompleteInside(bool inside);

// Whether method 2 gave a callback object (and method 3 has not taken it away).
[[nodiscard]] bool CallbacksStarted();

// The frames sent since the last call, oldest first.
[[nodiscard]] std::vector<SentFrame> TakeSentFrames();

// The title's callbacks: 0 (a frame is done with), 1 (a received frame), 2 (room again).
void Complete(void *context);
void Deliver(uint32_t kind, const uint8_t *payload, uint32_t length, uint32_t etherType);
void SignalRoom();

// The responder: a thread that completes every sent frame, answers ARP requests for address with MOCK_PEER_MAC and
// sends back every UDP datagram to port 7 of address. Stop waits for the thread.
inline constexpr std::array<uint8_t, 6> MOCK_PEER_MAC = {0x02, 0x00, 0x00, 0x00, 0x00, 0x07};
void StartResponder(std::array<uint8_t, 4> address);
void StopResponder();

}  // namespace tests::nic_shared_card
