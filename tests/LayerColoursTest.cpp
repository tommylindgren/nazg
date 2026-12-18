// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the layer colours command: probed, read, written and drawn (layer-colours.md).
//
// THE BYTES ARE THE FIRMWARE'S SOURCE, not a board's: vial_layer_colours' layer_colours.c, written
// 2026-12-17 and compiled, never run (the Halcyon Elora it is for was not at hand). Each reply below is what
// that code puts in the report; a recording from a real board replaces them when there is one.
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "adapters/layercolours/NazgLayerColoursProtocol.h"

#include "FakeDeviceChannel.h"
#include "TestSupport.h"

#include <stdexcept>
#include <vector>

namespace colours = nazg::layercolours;

using nazg::ProtocolError;
using nazg::Task;

namespace
{
    template <typename T>
    T Run(Task<T> task)
    {
        if (!task.IsDone())
            throw std::logic_error("the protocol call did not complete synchronously");
        return task.TakeResult();
    }

    void Run(Task<void> task)
    {
        if (!task.IsDone())
            throw std::logic_error("the protocol call did not complete synchronously");
        task.TakeResult();
    }

    template <typename TException, typename TCall>
    bool Throws(TCall&& call)
    {
        try
        {
            call();
        }
        catch (const TException&)
        {
            return true;
        }
        return false;
    }

    // The Elora's own: 8 layers, 74 LEDs, a 16-colour palette, switched on, a 12 x 7 matrix.
    const std::vector<uint8_t> c_InfoReply{ 0xB0, 0x00, 0x00, 1, 8, 74, 16, 1, 12, 7 };

    colours::Info EloraInfo()
    {
        colours::Info info;
        info.format = 1;
        info.layers = 8;
        info.leds = 74;
        info.paletteSize = 16;
        info.enabled = true;
        info.matrixRows = 12;
        info.matrixCols = 7;
        return info;
    }

    std::vector<uint8_t> WithHeader(std::initializer_list<uint8_t> head, const std::vector<uint8_t>& data)
    {
        std::vector<uint8_t> report(head);
        report.insert(report.end(), data.begin(), data.end());
        return report;
    }

    void TestProbe()
    {
        std::printf("the probe\n");

        {
            FakeDeviceChannel  channel;
            colours::Protocol  protocol(channel);
            channel.Reply(c_InfoReply);
            const auto info = Run(protocol.Probe());
            Check(info.has_value(), "a board with the command answers");
            Check(info && info->layers == 8 && info->leds == 74 && info->paletteSize == 16 && info->enabled &&
                      info->matrixRows == 12 && info->matrixCols == 7,
                  "and says what it holds");
            Check(channel.RequestAt(0)[0] == 0xB0 && channel.RequestAt(0)[1] == 0x00, "the question is 0xB0 0x00");
        }
        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            channel.ReplyUnhandled();
            Check(!Run(protocol.Probe()).has_value(), "any other board answers 0xFF: not found");
        }
        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            channel.ReplyUnhandled();
            Check(Throws<ProtocolError>([&] { Run(protocol.GetInfo()); }), "asking the information of one is refused, said so");
        }
    }

    void TestPalette()
    {
        std::printf("the palette, in two reports\n");

        FakeDeviceChannel channel;
        colours::Protocol protocol(channel);

        std::vector<uint8_t> first, second;
        for (uint8_t i = 0; i < 8; ++i)
        {
            first.insert(first.end(), { i, static_cast<uint8_t>(i + 1), static_cast<uint8_t>(i + 2) });
            second.insert(second.end(), { static_cast<uint8_t>(i + 8), 0xAA, static_cast<uint8_t>(i + 9) });
        }
        channel.Reply(WithHeader({ 0xB0, 0x01, 0x00, 0, 8 }, first));
        channel.Reply(WithHeader({ 0xB0, 0x01, 0x00, 8, 8 }, second));

        const std::vector<colours::Hsv> palette = Run(protocol.GetPalette(EloraInfo()));
        Check(palette.size() == 16, "sixteen entries");
        Check(palette[0] == colours::Hsv{ 0, 1, 2 } && palette[7] == colours::Hsv{ 7, 8, 9 }, "the first report's");
        Check(palette[8] == colours::Hsv{ 8, 0xAA, 9 } && palette[15] == colours::Hsv{ 15, 0xAA, 16 }, "the second's");
        Check(channel.RequestAt(0)[1] == 0x01 && channel.RequestAt(0)[2] == 0 && channel.RequestAt(0)[3] == 8, "asked from 0, eight");
        Check(channel.RequestAt(1)[2] == 8 && channel.RequestAt(1)[3] == 8, "then from 8, eight");
    }

    void TestLayerRead()
    {
        std::printf("a layer, in four reports\n");

        FakeDeviceChannel channel;
        colours::Protocol protocol(channel);

        std::vector<uint8_t> expected;
        for (uint8_t piece = 0; piece < 4; ++piece)
        {
            const uint8_t first = static_cast<uint8_t>(piece * 24), count = piece < 3 ? 24 : 2;
            std::vector<uint8_t> data;
            for (uint8_t i = 0; i < count; ++i)
                data.push_back(static_cast<uint8_t>((first + i) % 16));
            expected.insert(expected.end(), data.begin(), data.end());
            channel.Reply(WithHeader({ 0xB0, 0x03, 0x00, 2, first, count }, data));
        }

        Check(Run(protocol.GetLayer(EloraInfo(), 2)) == expected, "74 indexes, in order");
        Check(channel.RequestCount() == 4 && channel.RequestAt(3)[3] == 72 && channel.RequestAt(3)[4] == 2, "the last piece is the two left");
        Check(Throws<std::invalid_argument>([&] { Run(protocol.GetLayer(EloraInfo(), 8)); }), "a layer past the eighth is refused before sending");
    }

    void TestLedMap()
    {
        std::printf("the LED map and the underglow\n");

        // Two matrix rows of three and six LEDs: 0, 1 and 5 are flagged underglow and no key names them,
        // 2, 3 and 4 are keys.
        colours::Info info;
        info.leds = 6;
        info.matrixRows = 2;
        info.matrixCols = 3;

        FakeDeviceChannel channel;
        colours::Protocol protocol(channel);
        channel.Reply({ 0xB0, 0x06, 0x00, 0, 3, 2, 0xFF, 3 });
        channel.Reply({ 0xB0, 0x06, 0x00, 1, 3, 4, 0xFF, 0xFF });
        channel.Reply({ 0xB0, 0x07, 0x00, 0, 6, 2, 2, 4, 4, 4, 2 });

        const colours::LedMap map = Run(protocol.GetLedMap(info));
        Check(map.matrix.size() == 2 && map.matrix[0].size() == 3, "two rows of three");
        Check(map.LedAt(0, 0) == 2 && map.LedAt(0, 2) == 3 && map.LedAt(1, 0) == 4, "a key's LED");
        Check(!map.LedAt(0, 1).has_value() && !map.LedAt(1, 2).has_value(), "a position without one has none");
        Check(!map.LedAt(2, 0).has_value() && !map.LedAt(0, 3).has_value(), "nor one outside the matrix");
        Check(map.flags == std::vector<uint8_t>({ 2, 2, 4, 4, 4, 2 }), "the flags, in order");
        Check(map.UnderglowLeds() == std::vector<uint8_t>({ 0, 1, 5 }), "the LEDs no key names and QMK calls underglow");
    }

    void TestWrites()
    {
        std::printf("writes\n");

        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            channel.Reply({ 0xB0, 0x02, 0x00, 4, 1 });
            Run(protocol.SetPalette(EloraInfo(), 4, { { 10, 20, 30 } }));
            const std::vector<uint8_t>& request = channel.RequestAt(0);
            Check(request[0] == 0xB0 && request[1] == 0x02 && request[2] == 4 && request[3] == 1, "one entry at 4");
            Check(request[4] == 10 && request[5] == 20 && request[6] == 30, "its colour");
        }
        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            // 30 LEDs from 10: 24 at 10 and 6 at 34.
            channel.Reply({ 0xB0, 0x04, 0x00, 3, 10, 24 });
            channel.Reply({ 0xB0, 0x04, 0x00, 3, 34, 6 });
            std::vector<uint8_t> indexes(30);
            for (size_t i = 0; i < indexes.size(); ++i)
                indexes[i] = static_cast<uint8_t>(i % 16);
            Run(protocol.SetLayer(EloraInfo(), 3, 10, indexes));
            Check(channel.RequestCount() == 2, "two reports");
            const std::vector<uint8_t>& a = channel.RequestAt(0);
            const std::vector<uint8_t>& b = channel.RequestAt(1);
            Check(a[1] == 0x04 && a[2] == 3 && a[3] == 10 && a[4] == 24 && a[5] == 0 && a[28] == 7, "the first: layer 3, from 10, 24");
            Check(b[2] == 3 && b[3] == 34 && b[4] == 6 && b[5] == 8 && b[10] == 13, "the second: from 34, 6");
        }
        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            Check(Throws<std::invalid_argument>([&] { Run(protocol.SetLayer(EloraInfo(), 0, 70, std::vector<uint8_t>(5, 0))); }),
                  "past the last LED is refused before sending");
            Check(Throws<std::invalid_argument>([&] { Run(protocol.SetLayer(EloraInfo(), 0, 0, { 16 })); }),
                  "a colour that is not in the palette is too");
            Check(Throws<std::invalid_argument>([&] { Run(protocol.SetPalette(EloraInfo(), 15, { { 0, 0, 0 }, { 1, 1, 1 } })); }),
                  "and a palette entry past the sixteenth");
            Check(channel.RequestCount() == 0, "none of them sent anything");
        }
        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            channel.Reply({ 0xB0, 0x04, 0x01 });
            Check(Throws<ProtocolError>([&] { Run(protocol.SetLayer(EloraInfo(), 0, 0, { 1 })); }), "status 1, bad arguments, is an error");
        }
        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            channel.Reply({ 0xB0, 0x04, 0x00, 5, 0, 1 });
            Check(Throws<ProtocolError>([&] { Run(protocol.SetLayer(EloraInfo(), 0, 0, { 1 })); }), "a reply for another layer is an error");
        }
        {
            FakeDeviceChannel channel;
            colours::Protocol protocol(channel);
            channel.Reply({ 0xB0, 0x05, 0x00, 1 });
            channel.Reply({ 0xB0, 0x05, 0x00, 1 });
            Run(protocol.SetEnabled(true));
            Check(channel.RequestAt(0)[1] == 0x05 && channel.RequestAt(0)[2] == 1, "switched on");
            Check(Throws<ProtocolError>([&] { Run(protocol.SetEnabled(false)); }), "a board that stayed on says so");
        }
    }

    void TestColour()
    {
        std::printf("the colour QMK makes\n");

        Check(colours::ToRgb({ 0, 255, 255 }) == colours::Rgb{ 255, 0, 0 }, "red");
        Check(colours::ToRgb({ 85, 255, 255 }) == colours::Rgb{ 0, 255, 0 }, "green");
        Check(colours::ToRgb({ 170, 255, 255 }) == colours::Rgb{ 0, 0, 255 }, "blue");
        Check(colours::ToRgb({ 21, 255, 255 }) == colours::Rgb{ 255, 126, 0 }, "orange, a worked example of QMK's arithmetic");
        Check(colours::ToRgb({ 99, 0, 200 }) == colours::Rgb{ 200, 200, 200 }, "no saturation is grey, whatever the hue");
        Check(colours::ToRgb({ 200, 255, 0 }) == colours::Rgb{ 0, 0, 0 }, "no value is black");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestProbe();
    TestPalette();
    TestLayerRead();
    TestLedMap();
    TestWrites();
    TestColour();

    return TestResult();
}
