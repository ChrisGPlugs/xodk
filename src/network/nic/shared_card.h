// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The network card shared with a debugger: when a debugger on the console (OXOS's oxos_gdb, a debug kit's debug
// monitor) owns the card, it offers a frame interface in the processor block, and the NIC driver (nic.cpp) sends and
// receives whole ethernet frames through it instead of programming the card, so the title keeps its network while the
// debugger stays connected. Behaviour from OXOS's clean-room network-debugging design (github.com/kooscode/oxos).

#pragma once

#include <cstddef>
#include <cstdint>
#include <xodk/network/nic.hpp>

namespace xodk::network::nic {

// What the processor block's frame interface slot (KPRCB +0x24C) holds when the network starts.
enum class DebuggerInterface : uint8_t {
    NONE,          // 0: nobody else has the card; the driver programs it
    OFFERED,       // a frame interface with its signature: frames go through it
    UNRECOGNISED,  // something without the signature: the driver programs the card, as titles of XDK 3911 and 4361 do
};

[[nodiscard]] DebuggerInterface FindDebuggerInterface();

enum class SharedCardStart : uint8_t {
    STARTED,
    OUT_OF_MEMORY,
    REFUSED,  // the debugger refused the title and gave it the card (method 0): the driver programs it
};

// Starts the title's side of the frame interface: the title's MAC address (the debugger's choice) into macAddress, the
// received frames to received from now on. receiveBufferCount buffers of RECEIVE_BUFFER_BYTES hold received frames until
// ReleaseSharedReceiveBuffer; up to transmitQueueSize frames wait to be sent.
[[nodiscard]] SharedCardStart StartSharedCard(size_t receiveBufferCount, ReceiveCallback received, size_t transmitQueueSize, uint8_t *macAddress);

// Waits until everything sent went out, stops the debugger's callbacks and frees the buffers.
void StopSharedCard();

// While paused, received frames are dropped and sent ones wait.
void PauseSharedCard();
void ResumeSharedCard();

// The NIC API's transmit and receive calls on the shared card (nic.hpp has their contracts). A packet is copied into a
// frame of its own when it is submitted, so its buffers' callbacks run before SubmitSharedTransmit returns.
[[nodiscard]] bool ReserveSharedTransmit(size_t count);
void SubmitSharedTransmit(const TransmitBuffer *buffers, size_t count);
void ReleaseSharedReceiveBuffer(void *buffer);

}  // namespace xodk::network::nic
