// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the transport's virtual devices (transport/NazgVirtualDevice.h): a keyboard that is in the program,
// reached through the same calls as a device on the bus -- opened by its path, asked, asked in a series, written
// to without an answer, closed -- and answered on the main thread, its replies handed to Pump() as every other's.
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "async/NazgTask.h"
#include "transport/NazgDeviceChannel.h"
#include "transport/NazgHidTransport.h"
#include "transport/NazgVirtualDevice.h"

#include "TestSupport.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using nazg::HidDeviceChannel;
using nazg::HidTransport;
using nazg::HidTransportError;
using nazg::Task;

namespace
{
    // Answers each report with its own bytes reversed, and remembers what it was asked; a report that begins 0xEE
    // is a board that does not answer.
    class ReversingDevice : public nazg::VirtualDevice
    {
    public:
        std::vector<uint8_t> Handle(const std::vector<uint8_t>& report) override
        {
            asked.push_back(report);
            if (!report.empty() && report[0] == 0xEE)
                throw HidTransportError("the virtual board does not answer");
            return std::vector<uint8_t>(report.rbegin(), report.rend());
        }

        std::vector<std::vector<uint8_t>> asked;
    };

    // Pumped until it is done: a virtual device answers within a frame or two, never needing the worker.
    bool PumpUntilDone(HidTransport& transport, const Task<void>& task)
    {
        for (int frame = 0; frame < 100 && !task.IsDone(); ++frame)
            transport.Pump();
        transport.Pump();
        return task.IsDone();
    }

    struct Seen
    {
        std::vector<uint8_t>              reply;
        std::vector<std::vector<uint8_t>> series;
        std::string                       openError, requestError;
        bool                              resumedInsideTheCall = true;
    };

    Task<void> Use(HidTransport& transport, std::string path, Seen& seen)
    {
        try
        {
            HidDeviceChannel channel = co_await HidDeviceChannel::Open(transport, path);
            seen.reply  = co_await channel.Request({ 1, 2, 3 });
            seen.series = co_await channel.RequestSeries({ { 4, 5 }, { 6, 7, 8 } }, {});
            co_await channel.Send({ 9 });
            try
            {
                (void)co_await channel.Request({ 0xEE });
            }
            catch (const HidTransportError& failure)
            {
                seen.requestError = failure.what();
            }
            // The device is closed as the channel goes.
        }
        catch (const HidTransportError& failure)
        {
            seen.openError = failure.what();
        }
    }

    void TestThroughTheChannel()
    {
        std::printf("a virtual device, through the channel\n");

        HidTransport transport;
        const auto   device = std::make_shared<ReversingDevice>();
        transport.AttachVirtual("offline:test", device);

        Seen       seen;
        Task<void> task = Use(transport, "offline:test", seen);
        Check(!task.IsDone(), "it does not answer inside the call: the reply comes with Pump(), as a device's does");
        Check(PumpUntilDone(transport, task), "it completes");
        task.TakeResult();

        Check(seen.openError.empty(), "opened by its path");
        Check(seen.reply == std::vector<uint8_t>({ 3, 2, 1 }), "a request answered");
        Check(seen.series.size() == 2 && seen.series[0] == std::vector<uint8_t>({ 5, 4 }) &&
                  seen.series[1] == std::vector<uint8_t>({ 8, 7, 6 }),
              "a series answered in order");
        Check(device->asked.size() == 5, "every report reached the device, the silent one too");
        Check(device->asked[3] == std::vector<uint8_t>({ 9 }), "the report sent with no answer awaited");
        Check(seen.requestError == "the virtual board does not answer", "a board that will not answer fails the request");
        transport.Shutdown();
    }

    void TestPaths()
    {
        std::printf("paths\n");

        Check(HidTransport::IsVirtualPath("offline:1") && HidTransport::IsVirtualPath("offline:"), "offline: is virtual");
        Check(!HidTransport::IsVirtualPath("/dev/hidraw0") && !HidTransport::IsVirtualPath("") &&
                  !HidTransport::IsVirtualPath("offlin"),
              "nothing else is");

        HidTransport transport;
        Seen         seen;
        Task<void>   unknown = Use(transport, "offline:nobody", seen);
        Check(PumpUntilDone(transport, unknown), "a virtual path nobody attached still completes");
        unknown.TakeResult();
        Check(!seen.openError.empty(), "and fails to open, as a device that is not there");

        // Detached, a path is gone.
        const auto device = std::make_shared<ReversingDevice>();
        transport.AttachVirtual("offline:gone", device);
        transport.DetachVirtual("offline:gone");
        Seen       afterDetach;
        Task<void> gone = Use(transport, "offline:gone", afterDetach);
        Check(PumpUntilDone(transport, gone), "a detached path completes");
        gone.TakeResult();
        Check(!afterDetach.openError.empty() && device->asked.empty(), "and cannot be opened");
        transport.Shutdown();
    }

    void TestTwoOpenAtOnce()
    {
        std::printf("two boards\n");

        HidTransport transport;
        const auto   first  = std::make_shared<ReversingDevice>();
        const auto   second = std::make_shared<ReversingDevice>();
        transport.AttachVirtual("offline:a", first);
        transport.AttachVirtual("offline:b", second);

        Seen       a, b;
        Task<void> one = Use(transport, "offline:a", a);
        Task<void> two = Use(transport, "offline:b", b);
        Check(PumpUntilDone(transport, one) && PumpUntilDone(transport, two), "both complete");
        one.TakeResult();
        two.TakeResult();
        Check(first->asked.size() == 5 && second->asked.size() == 5, "each asked its own questions only");
        transport.Shutdown();
    }
}

int main()
{
    ConfigureCrtReporting();

    TestThroughTheChannel();
    TestPaths();
    TestTwoOpenAtOnce();

    return TestResult();
}
