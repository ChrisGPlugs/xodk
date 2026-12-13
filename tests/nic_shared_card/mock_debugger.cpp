// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The mock debugger's frame interface (mock_debugger.hpp). The title calls methods 5 and 6 at DISPATCH_LEVEL, where
// nothing may wait: the sent frames go into a fixed ring of slots (one writer at a time, the title's calls being
// serialised by the IRQL; one reader, the test or the responder), and no lock or allocation is taken there.

#include "mock_debugger.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

namespace tests::nic_shared_card {

namespace {

// --- The interface

constexpr uint32_t FRAME_INTERFACE_SIGNATURE = 0x58424436;
constexpr uint32_t VERSION_FIELD_PRESENT = 0x58424456;
constexpr uint32_t PROCESSOR_BLOCK_IN_CONTROL_REGION = 0x20;
constexpr uint32_t FRAME_INTERFACE_SLOT = 0x24C;
constexpr size_t METHOD_COUNT = 9;
constexpr size_t MAX_FRAME_BYTES = 1514;

struct MockInterface {
    const void *const *methods;
    uint32_t signature;
    uint32_t versionFieldPresent;
    uint32_t version;
};

// The title's callback object: a pointer to its table of four thiscall functions.
struct TitleCallbacks {
    const void *const *table;
};

using FrameSentCallback = void(__attribute__((thiscall)) *)(TitleCallbacks *self, void *context);
using FrameReceivedCallback = void(__attribute__((thiscall)) *)(TitleCallbacks *self, uint32_t kind, const uint8_t *payload, uint32_t length,
                                                                 uint32_t etherType);
using RoomAgainCallback = void(__attribute__((thiscall)) *)(TitleCallbacks *self);

MockInterface mock;
TitleCallbacks *volatile titleCallbacks;
bool slotChecked = false;
bool slotWasEmpty = false;

// The control methods called, as text.
std::array<char, 128> methodLog;
std::atomic<size_t> methodLogLength;
uint32_t openReceiveQueue;
uint32_t openTransmitQueue;
int32_t openAnswer;
std::atomic<bool> wrongObject;
std::atomic<bool> room;
std::atomic<bool> completeInside;

// The sent frames' ring.
struct FrameSlot {
    uint8_t bytes[MAX_FRAME_BYTES];
    uint32_t length;
    void *context;
};

constexpr size_t FRAME_SLOTS = 64;
FrameSlot frameSlots[FRAME_SLOTS];
std::atomic<size_t> framesWritten;
std::atomic<size_t> framesRead;

MockInterface *volatile *Slot()
{
    uint8_t *processorBlock;
    __asm__ __volatile__("movl %%fs:%c1, %0" : "=r"(processorBlock) : "i"(PROCESSOR_BLOCK_IN_CONTROL_REGION));
    return reinterpret_cast<MockInterface *volatile *>(processorBlock + FRAME_INTERFACE_SLOT);
}

void Log(int method)
{
    size_t at = methodLogLength.fetch_add(2);
    if (at + 2 >= methodLog.size())
        return;
    methodLog[at] = static_cast<char>('0' + method);
    methodLog[at + 1] = ' ';
}

void CheckObject(MockInterface *self)
{
    if (self != &mock)
        wrongObject = true;
}

// --- The methods the compiler writes (thiscall)

void GiveUpCard(MockInterface *self) __attribute__((thiscall));
void GiveUpCard(MockInterface *self)
{
    CheckObject(self);
    Log(0);
}

int32_t Open(MockInterface *self, uint32_t receiveQueue, uint32_t transmitQueue, uint8_t *macAddress, uint32_t *linkUp) __attribute__((thiscall));
int32_t Open(MockInterface *self, uint32_t receiveQueue, uint32_t transmitQueue, uint8_t *macAddress, uint32_t *linkUp)
{
    CheckObject(self);
    Log(1);
    openReceiveQueue = receiveQueue;
    openTransmitQueue = transmitQueue;
    if (*linkUp != 0)
        wrongObject = true;
    std::memcpy(macAddress, MOCK_TITLE_MAC.data(), MOCK_TITLE_MAC.size());
    *linkUp = 1;
    return openAnswer;
}

void StartCallbacks(MockInterface *self, TitleCallbacks *callbacks) __attribute__((thiscall));
void StartCallbacks(MockInterface *self, TitleCallbacks *callbacks)
{
    CheckObject(self);
    Log(2);
    titleCallbacks = callbacks;
}

void StopCallbacks(MockInterface *self) __attribute__((thiscall));
void StopCallbacks(MockInterface *self)
{
    CheckObject(self);
    Log(3);
    titleCallbacks = nullptr;
}

void DescribeDebugger(MockInterface *self, void *) __attribute__((thiscall));
void DescribeDebugger(MockInterface *self, void *)
{
    CheckObject(self);
    Log(4);
}

void ChangeAddress(MockInterface *self, const uint8_t *, uint8_t *) __attribute__((thiscall));
void ChangeAddress(MockInterface *self, const uint8_t *, uint8_t *)
{
    CheckObject(self);
    Log(7);
}

// Method 8 returns once the frames sent were taken by the test or the responder. It may be called at DISPATCH_LEVEL (the
// title's shutdown notification), where nothing may sleep, so it spins, bounded.
constexpr int FLUSH_SPINS = 50 * 1000 * 1000;

void Flush(MockInterface *self) __attribute__((thiscall));
void Flush(MockInterface *self)
{
    CheckObject(self);
    Log(8);
    for (int spin = 0; spin < FLUSH_SPINS && framesRead.load() != framesWritten.load(); spin++) {
        // Waits for the responder to take the frames.
    }
}

}  // namespace

// --- Methods 5 and 6, in assembly: the arguments taken off the stack by the callee (ret 12), ECX the object

extern "C" void MockSend(MockInterface *self, void *context, const uint8_t *frame, uint32_t length)
{
    CheckObject(self);
    size_t written = framesWritten.load();
    if (written - framesRead.load() < FRAME_SLOTS && length <= MAX_FRAME_BYTES) {
        FrameSlot &slot = frameSlots[written % FRAME_SLOTS];
        std::memcpy(slot.bytes, frame, length);
        slot.length = length;
        slot.context = context;
        framesWritten = written + 1;
    }
    if (completeInside)
        Complete(context);
}

extern "C" uint32_t MockHasRoom(MockInterface *self)
{
    CheckObject(self);
    return room ? 1 : 0;
}

extern "C" __attribute__((naked)) void MockSendEntry()
{
    __asm__ __volatile__(
        "pushl 12(%esp)\n\t"
        "pushl 12(%esp)\n\t"
        "pushl 12(%esp)\n\t"
        "pushl %ecx\n\t"
        "call _MockSend\n\t"
        "addl $16, %esp\n\t"
        "ret $12\n\t");
}

extern "C" __attribute__((naked)) void MockHasRoomEntry()
{
    __asm__ __volatile__(
        "pushl %ecx\n\t"
        "call _MockHasRoom\n\t"
        "addl $4, %esp\n\t"
        "ret\n\t");
}

namespace {

const void *const METHODS[METHOD_COUNT] = {
    reinterpret_cast<const void *>(GiveUpCard),       reinterpret_cast<const void *>(Open),
    reinterpret_cast<const void *>(StartCallbacks),   reinterpret_cast<const void *>(StopCallbacks),
    reinterpret_cast<const void *>(DescribeDebugger), reinterpret_cast<const void *>(MockSendEntry),
    reinterpret_cast<const void *>(MockHasRoomEntry), reinterpret_cast<const void *>(ChangeAddress),
    reinterpret_cast<const void *>(Flush),
};

}  // namespace

// --- Installing

bool SlotWasEmpty()
{
    if (!slotChecked) {
        slotWasEmpty = *Slot() == nullptr;
        slotChecked = true;
    }
    return slotWasEmpty;
}

void Install(MockKind kind, int32_t openResult)
{
    static_cast<void>(SlotWasEmpty());
    mock.methods = METHODS;
    mock.signature = kind == MockKind::WRONG_SIGNATURE ? 0x12345678 : FRAME_INTERFACE_SIGNATURE;
    // A debug monitor of XDK 4400 keeps its MAC address where the version mark would be.
    mock.versionFieldPresent = kind == MockKind::NO_VERSION_FIELD ? 0xF2500000 : VERSION_FIELD_PRESENT;
    mock.version = 2;
    openAnswer = openResult;
    titleCallbacks = nullptr;
    methodLogLength = 0;
    methodLog.fill(0);
    wrongObject = false;
    room = true;
    completeInside = false;
    framesRead = framesWritten.load();
    *Slot() = &mock;
}

void Remove()
{
    *Slot() = nullptr;
}

std::string MethodLog()
{
    std::string log(methodLog.data(), std::min(methodLogLength.load(), methodLog.size()));
    while (!log.empty() && (log.back() == ' ' || log.back() == '\0'))
        log.pop_back();
    return log;
}

uint32_t OpenedReceiveQueue()
{
    return openReceiveQueue;
}

uint32_t OpenedTransmitQueue()
{
    return openTransmitQueue;
}

bool WrongObjectSeen()
{
    return wrongObject;
}

void SetRoom(bool hasRoom)
{
    room = hasRoom;
}

void SetCompleteInside(bool inside)
{
    completeInside = inside;
}

bool CallbacksStarted()
{
    return titleCallbacks != nullptr;
}

std::vector<SentFrame> TakeSentFrames()
{
    std::vector<SentFrame> taken;
    while (framesRead.load() != framesWritten.load()) {
        const FrameSlot &slot = frameSlots[framesRead.load() % FRAME_SLOTS];
        taken.push_back(SentFrame{std::vector<uint8_t>(slot.bytes, slot.bytes + slot.length), slot.context});
        framesRead++;
    }
    return taken;
}

// --- Calling the title

// Each does nothing once method 3 took the callbacks away.
void Complete(void *context)
{
    if (titleCallbacks == nullptr)
        return;
    reinterpret_cast<FrameSentCallback>(const_cast<void *>(titleCallbacks->table[0]))(titleCallbacks, context);
}

void Deliver(uint32_t kind, const uint8_t *payload, uint32_t length, uint32_t etherType)
{
    if (titleCallbacks == nullptr)
        return;
    reinterpret_cast<FrameReceivedCallback>(const_cast<void *>(titleCallbacks->table[1]))(titleCallbacks, kind, payload, length, etherType);
}

void SignalRoom()
{
    if (titleCallbacks == nullptr)
        return;
    reinterpret_cast<RoomAgainCallback>(const_cast<void *>(titleCallbacks->table[2]))(titleCallbacks);
}

// --- The responder

namespace {

constexpr size_t ETHERNET_HEADER_BYTES = 14;
constexpr uint8_t ARP_TYPE_BYTES[2] = {0x08, 0x06};
constexpr uint8_t IPV4_TYPE_BYTES[2] = {0x08, 0x00};
constexpr size_t ARP_BYTES = 28;
constexpr uint16_t ECHO_PORT = 7;
constexpr uint8_t UDP_PROTOCOL = 17;

std::thread responder;
std::atomic<bool> responderRunning;
std::array<uint8_t, 4> responderAddress;

// The EtherType as callback 1 takes it: the frame's two bytes read little-endian.
uint32_t EtherTypeArgument(const uint8_t bytes[2])
{
    return static_cast<uint32_t>(bytes[0] | (bytes[1] << 8));
}

uint16_t Checksum(const uint8_t *bytes, size_t length)
{
    uint32_t sum = 0;
    for (size_t index = 0; index + 1 < length; index += 2)
        sum += static_cast<uint32_t>((bytes[index] << 8) | bytes[index + 1]);
    while (sum > 0xFFFF)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return static_cast<uint16_t>(~sum);
}

// An ARP request for the responder's address gets a reply from MOCK_PEER_MAC.
void AnswerArp(const std::vector<uint8_t> &frame)
{
    const uint8_t *request = frame.data() + ETHERNET_HEADER_BYTES;
    if (frame.size() < ETHERNET_HEADER_BYTES + ARP_BYTES || request[7] != 1 || std::memcmp(request + 24, responderAddress.data(), 4) != 0)
        return;
    uint8_t reply[ARP_BYTES];
    std::memcpy(reply, request, 6);
    reply[6] = 0;
    reply[7] = 2;
    std::memcpy(reply + 8, MOCK_PEER_MAC.data(), 6);
    std::memcpy(reply + 14, responderAddress.data(), 4);
    std::memcpy(reply + 18, request + 8, 10);
    Deliver(KIND_TO_TITLE, reply, sizeof(reply), EtherTypeArgument(ARP_TYPE_BYTES));
}

// A UDP datagram to the responder's port 7 goes back with the addresses and ports swapped (no UDP checksum, which IPv4
// allows).
void EchoUdp(const std::vector<uint8_t> &frame)
{
    if (frame.size() < ETHERNET_HEADER_BYTES + 28)
        return;
    std::vector<uint8_t> packet(frame.begin() + ETHERNET_HEADER_BYTES, frame.end());
    size_t headerBytes = (packet[0] & 0x0F) * 4u;
    size_t totalBytes = static_cast<size_t>((packet[2] << 8) | packet[3]);
    if (packet[9] != UDP_PROTOCOL || std::memcmp(packet.data() + 16, responderAddress.data(), 4) != 0 || totalBytes > packet.size())
        return;
    packet.resize(totalBytes);
    uint8_t *udp = packet.data() + headerBytes;
    if (((udp[2] << 8) | udp[3]) != ECHO_PORT)
        return;
    uint8_t swap[4];
    std::memcpy(swap, packet.data() + 12, 4);
    std::memcpy(packet.data() + 12, packet.data() + 16, 4);
    std::memcpy(packet.data() + 16, swap, 4);
    std::memcpy(swap, udp, 2);
    std::memcpy(udp, udp + 2, 2);
    std::memcpy(udp + 2, swap, 2);
    udp[6] = 0;
    udp[7] = 0;
    packet[10] = 0;
    packet[11] = 0;
    uint16_t checksum = Checksum(packet.data(), headerBytes);
    packet[10] = static_cast<uint8_t>(checksum >> 8);
    packet[11] = static_cast<uint8_t>(checksum);
    Deliver(KIND_TO_TITLE, packet.data(), static_cast<uint32_t>(packet.size()), EtherTypeArgument(IPV4_TYPE_BYTES));
}

void RunResponder()
{
    while (responderRunning) {
        for (const SentFrame &sent : TakeSentFrames()) {
            Complete(sent.context);
            if (sent.bytes.size() < ETHERNET_HEADER_BYTES)
                continue;
            if (std::memcmp(sent.bytes.data() + 12, ARP_TYPE_BYTES, 2) == 0)
                AnswerArp(sent.bytes);
            else if (std::memcmp(sent.bytes.data() + 12, IPV4_TYPE_BYTES, 2) == 0)
                EchoUdp(sent.bytes);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

}  // namespace

void StartResponder(std::array<uint8_t, 4> address)
{
    responderAddress = address;
    responderRunning = true;
    responder = std::thread(RunResponder);
}

void StopResponder()
{
    responderRunning = false;
    if (responder.joinable())
        responder.join();
}

}  // namespace tests::nic_shared_card
