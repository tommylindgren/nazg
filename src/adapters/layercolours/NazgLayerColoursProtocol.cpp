// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgLayerColoursProtocol.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

#include "adapters/NazgProtocolError.h"

namespace nazg::layercolours
{
    namespace
    {
        // What the firmware leaves as sent: the command id and the sub-id.
        constexpr size_t c_Echoed = 2;

        // Where a reply's data starts: after the id, the sub-id and the status.
        constexpr size_t c_DataAt = 3;

        [[nodiscard]] uint8_t StatusOf(const std::vector<uint8_t>& reply) noexcept { return reply[2]; }

        void RequireSuccess(const std::vector<uint8_t>& reply, const char* what)
        {
            if (StatusOf(reply) != 0)
                throw ProtocolError(std::string("layer colours: ") + what + " failed, status " +
                                    std::to_string(StatusOf(reply)));
        }

        // A reply is only trusted for what it says it holds: the position it names must be the one asked.
        void RequireEcho(const std::vector<uint8_t>& reply, size_t at, std::initializer_list<uint8_t> expected, const char* what)
        {
            size_t index = at;
            for (uint8_t value : expected)
                if (reply[index++] != value)
                    throw ProtocolError(std::string("layer colours: the reply to ") + what + " is for another place");
        }

        [[nodiscard]] Info ParseInfo(const std::vector<uint8_t>& reply)
        {
            Info info;
            info.format      = reply[c_DataAt];
            info.layers      = reply[c_DataAt + 1];
            info.leds        = reply[c_DataAt + 2];
            info.paletteSize = reply[c_DataAt + 3];
            info.enabled     = reply[c_DataAt + 4] != 0;
            info.matrixRows  = reply[c_DataAt + 5];
            info.matrixCols  = reply[c_DataAt + 6];
            return info;
        }

        // The pieces of `total` items, `chunk` at a time: (first, count).
        [[nodiscard]] std::vector<std::pair<size_t, size_t>> Pieces(size_t total, size_t chunk)
        {
            std::vector<std::pair<size_t, size_t>> pieces;
            for (size_t first = 0; first < total; first += chunk)
                pieces.emplace_back(first, std::min(chunk, total - first));
            return pieces;
        }
    }

    std::optional<uint8_t> LedMap::LedAt(size_t row, size_t column) const noexcept
    {
        if (row >= matrix.size() || column >= matrix[row].size() || matrix[row][column] == c_NoLed)
            return std::nullopt;
        return matrix[row][column];
    }

    std::vector<uint8_t> LedMap::UnderglowLeds() const
    {
        std::vector<bool> named(flags.size(), false);
        for (const std::vector<uint8_t>& row : matrix)
            for (uint8_t led : row)
                if (led != c_NoLed && led < named.size())
                    named[led] = true;

        std::vector<uint8_t> underglow;
        for (size_t led = 0; led < flags.size(); ++led)
            if (!named[led] && (flags[led] & c_FlagUnderglow))
                underglow.push_back(static_cast<uint8_t>(led));
        return underglow;
    }

    Rgb ToRgb(const Hsv& hsv) noexcept
    {
        // QMK's hsv_to_rgb in integer arithmetic, step for step -- quantum/color.c, without its CIE curve.
        if (hsv.s == 0)
            return { hsv.v, hsv.v, hsv.v };

        const unsigned h = hsv.h, s = hsv.s, v = hsv.v;

        const unsigned region    = h * 6 / 255;
        const uint8_t  remainder = static_cast<uint8_t>((h * 2 - region * 85) * 3);

        const uint8_t p = static_cast<uint8_t>((v * (255 - s)) >> 8);
        const uint8_t q = static_cast<uint8_t>((v * (255 - ((s * remainder) >> 8))) >> 8);
        const uint8_t t = static_cast<uint8_t>((v * (255 - ((s * (255 - remainder)) >> 8))) >> 8);
        const uint8_t value = hsv.v;

        switch (region)
        {
        case 6:
        case 0: return { value, t, p };
        case 1: return { q, value, p };
        case 2: return { p, value, t };
        case 3: return { p, q, value };
        case 4: return { t, p, value };
        default: return { value, p, q };
        }
    }

    std::vector<uint8_t> Protocol::MakeRequest(Sub sub, std::initializer_list<uint8_t> arguments)
    {
        std::vector<uint8_t> frame = MakeFrame(c_CommandId, { static_cast<uint8_t>(sub) });
        size_t               index = 2;
        for (uint8_t byte : arguments)
            frame[index++] = byte;
        return frame;
    }

    Task<std::vector<std::vector<uint8_t>>> Protocol::AskMany(std::vector<std::vector<uint8_t>> requests)
    {
        std::vector<std::vector<uint8_t>> replies = co_await SendFrames(std::move(requests), c_Echoed);
        for (const std::vector<uint8_t>& reply : replies)
            RequireSuccess(reply, "a request");
        co_return replies;
    }

    Task<std::optional<Info>> Protocol::Probe()
    {
        std::vector<uint8_t> frame   = MakeRequest(Sub::Info);
        ReplyCheck           isReply = ReplyTo(frame, c_Echoed);
        std::vector<uint8_t> reply   = co_await m_Channel.Request(std::move(frame), std::move(isReply));

        // 0xFF in byte 0: the firmware does not have it -- every board that is not this one.
        if (reply.size() < via::c_ReportSize || reply[0] != c_CommandId || StatusOf(reply) != 0)
            co_return std::nullopt;
        co_return ParseInfo(reply);
    }

    Task<Info> Protocol::GetInfo()
    {
        const std::vector<uint8_t> reply = co_await SendFrame(MakeRequest(Sub::Info), true, c_Echoed);
        RequireSuccess(reply, "the information");
        co_return ParseInfo(reply);
    }

    Task<std::vector<Hsv>> Protocol::GetPalette(const Info& info)
    {
        const auto pieces = Pieces(info.paletteSize, c_PaletteChunk);

        std::vector<std::vector<uint8_t>> requests;
        for (const auto& [first, count] : pieces)
            requests.push_back(MakeRequest(Sub::ReadPalette, { static_cast<uint8_t>(first), static_cast<uint8_t>(count) }));
        const std::vector<std::vector<uint8_t>> replies = co_await AskMany(std::move(requests));

        std::vector<Hsv> palette;
        for (size_t piece = 0; piece < pieces.size(); ++piece)
        {
            const auto& [first, count] = pieces[piece];
            const std::vector<uint8_t>& reply = replies[piece];
            RequireEcho(reply, c_DataAt, { static_cast<uint8_t>(first), static_cast<uint8_t>(count) }, "the palette");
            for (size_t entry = 0; entry < count; ++entry)
            {
                const size_t at = c_DataAt + 2 + entry * 3;
                palette.push_back({ reply[at], reply[at + 1], reply[at + 2] });
            }
        }
        co_return palette;
    }

    Task<std::vector<uint8_t>> Protocol::GetLayer(const Info& info, size_t layer)
    {
        if (layer >= info.layers)
            throw std::invalid_argument("layer colours: no such layer");

        const auto pieces = Pieces(info.leds, c_TableChunk);

        std::vector<std::vector<uint8_t>> requests;
        for (const auto& [first, count] : pieces)
            requests.push_back(MakeRequest(
                Sub::ReadTable, { static_cast<uint8_t>(layer), static_cast<uint8_t>(first), static_cast<uint8_t>(count) }));
        const std::vector<std::vector<uint8_t>> replies = co_await AskMany(std::move(requests));

        std::vector<uint8_t> indexes;
        for (size_t piece = 0; piece < pieces.size(); ++piece)
        {
            const auto& [first, count] = pieces[piece];
            const std::vector<uint8_t>& reply = replies[piece];
            RequireEcho(reply, c_DataAt,
                        { static_cast<uint8_t>(layer), static_cast<uint8_t>(first), static_cast<uint8_t>(count) },
                        "a layer's colours");
            indexes.insert(indexes.end(), reply.begin() + c_DataAt + 3, reply.begin() + c_DataAt + 3 + count);
        }
        co_return indexes;
    }

    Task<LedMap> Protocol::GetLedMap(const Info& info)
    {
        std::vector<std::vector<uint8_t>> requests;
        for (size_t row = 0; row < info.matrixRows; ++row)
            requests.push_back(MakeRequest(Sub::ReadMap, { static_cast<uint8_t>(row) }));
        const auto flagPieces = Pieces(info.leds, c_TableChunk);
        for (const auto& [first, count] : flagPieces)
            requests.push_back(MakeRequest(Sub::ReadFlags, { static_cast<uint8_t>(first), static_cast<uint8_t>(count) }));
        const std::vector<std::vector<uint8_t>> replies = co_await AskMany(std::move(requests));

        LedMap map;
        for (size_t row = 0; row < info.matrixRows; ++row)
        {
            const std::vector<uint8_t>& reply = replies[row];
            RequireEcho(reply, c_DataAt, { static_cast<uint8_t>(row) }, "the LED map");
            const size_t columns = reply[c_DataAt + 1];
            if (columns > 26)
                throw ProtocolError("layer colours: a row of the LED map claims " + std::to_string(columns) + " columns");
            map.matrix.emplace_back(reply.begin() + c_DataAt + 2, reply.begin() + c_DataAt + 2 + columns);
        }
        for (size_t piece = 0; piece < flagPieces.size(); ++piece)
        {
            const auto& [first, count] = flagPieces[piece];
            const std::vector<uint8_t>& reply = replies[info.matrixRows + piece];
            RequireEcho(reply, c_DataAt, { static_cast<uint8_t>(first), static_cast<uint8_t>(count) }, "the LEDs' flags");
            map.flags.insert(map.flags.end(), reply.begin() + c_DataAt + 2, reply.begin() + c_DataAt + 2 + count);
        }
        co_return map;
    }

    Task<Colours> Protocol::GetColours(const Info& info)
    {
        Colours colours;
        colours.palette = co_await GetPalette(info);
        for (size_t layer = 0; layer < info.layers; ++layer)
            colours.table.push_back(co_await GetLayer(info, layer));
        co_return colours;
    }

    Task<void> Protocol::SetPalette(const Info& info, size_t first, std::vector<Hsv> entries)
    {
        if (first + entries.size() > info.paletteSize)
            throw std::invalid_argument("layer colours: past the end of the palette");

        std::vector<std::vector<uint8_t>> requests;
        std::vector<std::pair<size_t, size_t>> pieces;
        for (const auto& [offset, count] : Pieces(entries.size(), c_PaletteChunk))
        {
            std::vector<uint8_t> request = MakeRequest(
                Sub::WritePalette, { static_cast<uint8_t>(first + offset), static_cast<uint8_t>(count) });
            for (size_t entry = 0; entry < count; ++entry)
            {
                const Hsv& hsv = entries[offset + entry];
                request[4 + entry * 3]     = hsv.h;
                request[4 + entry * 3 + 1] = hsv.s;
                request[4 + entry * 3 + 2] = hsv.v;
            }
            requests.push_back(std::move(request));
            pieces.emplace_back(first + offset, count);
        }
        if (requests.empty())
            co_return;

        const std::vector<std::vector<uint8_t>> replies = co_await AskMany(std::move(requests));
        for (size_t piece = 0; piece < pieces.size(); ++piece)
            RequireEcho(replies[piece], c_DataAt,
                        { static_cast<uint8_t>(pieces[piece].first), static_cast<uint8_t>(pieces[piece].second) },
                        "writing the palette");
    }

    Task<void> Protocol::SetLayer(const Info& info, size_t layer, size_t first, std::vector<uint8_t> indexes)
    {
        if (layer >= info.layers || first + indexes.size() > info.leds)
            throw std::invalid_argument("layer colours: past the end of the layer");
        for (uint8_t index : indexes)
            if (index >= info.paletteSize)
                throw std::invalid_argument("layer colours: a colour that is not in the palette");

        std::vector<std::vector<uint8_t>> requests;
        std::vector<std::pair<size_t, size_t>> pieces;
        for (const auto& [offset, count] : Pieces(indexes.size(), c_TableChunk))
        {
            std::vector<uint8_t> request = MakeRequest(
                Sub::WriteTable,
                { static_cast<uint8_t>(layer), static_cast<uint8_t>(first + offset), static_cast<uint8_t>(count) });
            std::copy(indexes.begin() + offset, indexes.begin() + offset + count, request.begin() + 5);
            requests.push_back(std::move(request));
            pieces.emplace_back(first + offset, count);
        }
        if (requests.empty())
            co_return;

        const std::vector<std::vector<uint8_t>> replies = co_await AskMany(std::move(requests));
        for (size_t piece = 0; piece < pieces.size(); ++piece)
            RequireEcho(replies[piece], c_DataAt,
                        { static_cast<uint8_t>(layer), static_cast<uint8_t>(pieces[piece].first),
                          static_cast<uint8_t>(pieces[piece].second) },
                        "writing a layer's colours");
    }

    Task<void> Protocol::SetEnabled(bool enabled)
    {
        const std::vector<uint8_t> reply =
            co_await SendFrame(MakeRequest(Sub::Enable, { static_cast<uint8_t>(enabled ? 1 : 0) }), true, c_Echoed);
        RequireSuccess(reply, "switching the layer colours");
        if ((reply[c_DataAt] != 0) != enabled)
            throw ProtocolError("layer colours: the board did not take the switch");
    }
}
