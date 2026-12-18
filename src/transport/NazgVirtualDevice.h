// SPDX-License-Identifier: GPL-3.0-or-later
//
// VirtualDevice - a keyboard that is in the program, not on the bus: what answers when an offline board is open
// (offline/NazgOfflineBoard.h). It sits behind a path of its own, "offline:...", which HidTransport opens, asks and
// closes as it does a device -- so every section, every protocol call and the loader work on it unchanged.
//
// It is answered on the main thread, in the call that submits the request, and handed to Pump() as any other
// reply, so nothing about it needs a lock of its own.

#pragma once

#include <cstdint>
#include <vector>

namespace nazg
{
    class VirtualDevice
    {
    public:
        virtual ~VirtualDevice() = default;

        // One report in, and the report a board would answer with. Throws HidTransportError for a board that
        // does not answer -- the request then fails as a real one's does.
        [[nodiscard]] virtual std::vector<uint8_t> Handle(const std::vector<uint8_t>& report) = 0;
    };
}
