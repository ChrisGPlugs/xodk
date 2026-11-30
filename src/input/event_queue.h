// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// A small queue of events the USB stack pushes (from hub walks or its DPC) and a title takes from its own thread. Both
// ends raise the IRQL to DISPATCH_LEVEL, which on one processor keeps the DPC out while they run. A full queue drops
// new events.

#pragma once

#include <array>
#include <cstddef>
#include "runtime/kernel/kernel.h"

namespace xodk::input {

template <typename Event, size_t CAPACITY>
class EventQueue {
public:
    void Push(const Event &event)
    {
        KIRQL previous = KeRaiseIrqlToDpcLevel();
        size_t next = (writeIndex + 1) % CAPACITY;
        if (next != readIndex) {
            events[writeIndex] = event;
            writeIndex = next;
        }
        KfLowerIrql(previous);
    }

    [[nodiscard]] bool Pop(Event *event)
    {
        KIRQL previous = KeRaiseIrqlToDpcLevel();
        bool taken = readIndex != writeIndex;
        if (taken) {
            *event = events[readIndex];
            readIndex = (readIndex + 1) % CAPACITY;
        }
        KfLowerIrql(previous);
        return taken;
    }

    void Clear()
    {
        KIRQL previous = KeRaiseIrqlToDpcLevel();
        readIndex = 0;
        writeIndex = 0;
        KfLowerIrql(previous);
    }

private:
    std::array<Event, CAPACITY> events = {};
    size_t readIndex = 0;
    size_t writeIndex = 0;
};

}  // namespace xodk::input
