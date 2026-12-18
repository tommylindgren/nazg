// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Rico <rico@mymakercorner.com>
//
// The half of HidTransport seen from the main thread, the same on every platform: making the
// operations and resuming what completed. Who services them is the platform's --
// NazgHidTransportHidapi.cpp's worker thread natively, NazgHidTransportWebHid.cpp in a browser.

#include "NazgHidTransport.h"

#include <cstdio>
#include <exception>
#include <utility>

namespace nazg
{
    namespace
    {
        // Guards against a coroutine that resubmits work on every resume.
        constexpr int c_MaxPumpPasses = 64;
    }

    HidTransport::~HidTransport()
    {
        Shutdown();
        m_VirtualOpen.clear();
        m_VirtualPaths.clear();
    }

    // ------------------------------------------------------------------------------------------
    // Virtual devices: a keyboard that is in the program. Opened, asked and closed through the same calls as a
    // device, but answered here, on the main thread, and handed to Pump() as every other reply is.

    bool HidTransport::IsVirtualPath(std::string_view path) noexcept
    {
        return path.substr(0, std::string_view(c_VirtualPathPrefix).size()) == c_VirtualPathPrefix;
    }

    void HidTransport::AttachVirtual(std::string path, std::shared_ptr<VirtualDevice> device)
    {
        m_VirtualPaths[std::move(path)] = std::move(device);
    }

    void HidTransport::DetachVirtual(const std::string& path)
    {
        m_VirtualPaths.erase(path);
    }

    void HidTransport::CompleteVirtual(OperationPtr operation)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Completed.push_back(std::move(operation));
    }

    bool HidTransport::ServiceVirtual(const OperationPtr& operation)
    {
        Operation& op = *operation;

        if (op.kind == OperationKind::Open)
        {
            if (!IsVirtualPath(op.path))
                return false;
            const auto found = m_VirtualPaths.find(op.path);
            if (found == m_VirtualPaths.end())
            {
                // Never a real device's path: it is not asked of the system, and fails as a missing device does.
                op.error = "no such offline board: " + op.path;
                CompleteVirtual(operation);
                return true;
            }
            op.opened                 = m_NextVirtualId++;
            m_VirtualOpen[op.opened]  = found->second;
            CompleteVirtual(operation);
            return true;
        }

        const auto device = m_VirtualOpen.find(op.device);
        if (device == m_VirtualOpen.end())
            return false;

        try
        {
            switch (op.kind)
            {
            case OperationKind::Request:
                op.reply = device->second->Handle(op.payload);
                break;
            case OperationKind::Series:
                // Each answered before the next is asked, the first failure ending it, as the worker does.
                for (const std::vector<uint8_t>& payload : op.payloads)
                    op.replies.push_back(device->second->Handle(payload));
                break;
            case OperationKind::Send:
                (void)device->second->Handle(op.payload);
                break;
            case OperationKind::Close:
                m_VirtualOpen.erase(device);
                break;
            default:   // a farewell: nothing to put back on a board that is in the program
                break;
            }
        }
        catch (const std::exception& failure)
        {
            op.error = failure.what();
        }

        CompleteVirtual(operation);
        return true;
    }

    HidTransport::EnumerateAwaitable HidTransport::Enumerate(uint16_t usagePage, uint16_t usage)
    {
        auto operation       = std::make_shared<Operation>();
        operation->kind      = OperationKind::Enumerate;
        operation->usagePage = usagePage;
        operation->usage     = usage;

        return EnumerateAwaitable(*this, std::move(operation));
    }

    HidTransport::ChooseAwaitable HidTransport::ChooseDevice(uint16_t usagePage, uint16_t usage)
    {
        auto operation       = std::make_shared<Operation>();
        operation->kind      = OperationKind::Choose;
        operation->usagePage = usagePage;
        operation->usage     = usage;

        return ChooseAwaitable(*this, std::move(operation));
    }

    HidTransport::OpenAwaitable HidTransport::Open(std::string path)
    {
        auto operation  = std::make_shared<Operation>();
        operation->kind = OperationKind::Open;
        operation->path = std::move(path);

        return OpenAwaitable(*this, std::move(operation));
    }

    HidTransport::RequestAwaitable HidTransport::Request(DeviceId             device,
                                                         std::vector<uint8_t> payload,
                                                         uint32_t             timeoutMs,
                                                         ReplyCheck           isReply)
    {
        auto operation       = std::make_shared<Operation>();
        operation->kind      = OperationKind::Request;
        operation->device    = device;
        operation->payload   = std::move(payload);
        operation->timeoutMs = timeoutMs;
        operation->isReply   = std::move(isReply);

        return RequestAwaitable(*this, std::move(operation));
    }

    HidTransport::SeriesAwaitable HidTransport::RequestSeries(DeviceId                          device,
                                                              std::vector<std::vector<uint8_t>> payloads,
                                                              uint32_t                          timeoutMs,
                                                              std::vector<ReplyCheck>           checks)
    {
        auto operation       = std::make_shared<Operation>();
        operation->kind      = OperationKind::Series;
        operation->device    = device;
        operation->payloads  = std::move(payloads);
        operation->timeoutMs = timeoutMs;
        operation->checks    = std::move(checks);

        return SeriesAwaitable(*this, std::move(operation));
    }

    void HidTransport::SetFarewell(DeviceId device, std::vector<uint8_t> payload)
    {
        auto operation     = std::make_shared<Operation>();
        operation->kind    = OperationKind::Farewell;
        operation->device  = device;
        operation->payload = std::move(payload);

        // No continuation, as Close().
        Submit(std::move(operation));
    }

    HidTransport::SendAwaitable HidTransport::Send(DeviceId device, std::vector<uint8_t> payload)
    {
        auto operation     = std::make_shared<Operation>();
        operation->kind    = OperationKind::Send;
        operation->device  = device;
        operation->payload = std::move(payload);

        return SendAwaitable(*this, std::move(operation));
    }

    void HidTransport::Close(DeviceId device)
    {
        auto operation    = std::make_shared<Operation>();
        operation->kind   = OperationKind::Close;
        operation->device = device;

        // No continuation: nothing awaits a close. After shutdown this lands in the
        // completed queue and Pump() drops it, and the worker closes every device it
        // still holds on its way out regardless.
        Submit(std::move(operation));
    }

    void HidTransport::Pump()
    {
        // Drain repeatedly, not once: a coroutine resumed below may submit more work,
        // and after shutdown Submit() completes it immediately. A single pass would
        // leave that completion stranded, and Shutdown()'s Pump() is the last one.
        for (int pass = 0; pass < c_MaxPumpPasses; ++pass)
        {
            std::deque<OperationPtr> ready;

            {
                std::lock_guard<std::mutex> lock(m_Mutex);
                ready.swap(m_Completed);
            }

            if (ready.empty())
                return;

            // Resume outside the lock: a resumed coroutine may submit more work, which
            // would deadlock if we still held the mutex.
            for (OperationPtr& operation : ready)
            {
                if (operation->continuation)
                {
                    std::coroutine_handle<> continuation = operation->continuation;
                    operation->continuation = {};
                    continuation.resume();
                }
            }
        }

        // Only reachable if coroutines resubmit without ever settling. Bail out rather
        // than spin forever inside one frame. A virtual device answers inside the call that asks, so a load of
        // hundreds of requests reaches it honestly: that is finished next frame, and nothing to say.
        if (m_VirtualOpen.empty())
            std::fprintf(stderr, "HidTransport::Pump() still had work after %d passes; giving up this frame\n",
                     c_MaxPumpPasses);
    }
}
