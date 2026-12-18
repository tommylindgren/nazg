// SPDX-License-Identifier: GPL-3.0-or-later
//
// layercolours::Protocol - the command a firmware module answers on top of VIA and Vial, to give every
// LED a colour on every layer (layer-colours.md: the wire format, the reasoning and what is not known).
// First written for a Halcyon Elora's vial_layer_colours keymap; nothing here knows that board -- the LED
// of each key comes from the firmware's own map (0x06).
//
// One top-level id, 0xB0, with sub-ids. VIA's 32-byte report, the buffer overwritten in place:
//
//     request  [0xB0] [sub-id] [data ...]
//     reply    [0xB0] [sub-id] [status] [data ...]     status 0 fine, 1 bad arguments (nothing changed)
//
// A firmware without it answers 0xFF in byte 0, as for Keychron's ids, so Probe() is safe to send to any
// VIA or Vial board. Neither VIA nor Vial uses 0xB0, nor does Keychron (0xA0-0xAB).
//
// Nothing here has met a board (2026-12-17): the bytes are the firmware's source and the tests' script.

#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

#include "adapters/via/NazgViaProtocol.h"
#include "async/NazgTask.h"

namespace nazg::layercolours
{
    inline constexpr uint8_t c_CommandId = 0xB0;

    // What fits a 32-byte report: the palette in pieces of eight entries, the table in pieces of 24 LEDs.
    inline constexpr size_t c_PaletteChunk = 8;
    inline constexpr size_t c_TableChunk   = 24;

    // The matrix position without an LED, in the map and wherever an index is "none".
    inline constexpr uint8_t c_NoLed = 0xFF;

    // QMK's flags in the LED config.
    inline constexpr uint8_t c_FlagUnderglow = 0x02;
    inline constexpr uint8_t c_FlagKey       = 0x04;

    enum class Sub : uint8_t
    {
        Info         = 0x00,
        ReadPalette  = 0x01,
        WritePalette = 0x02,
        ReadTable    = 0x03,
        WriteTable   = 0x04,
        Enable       = 0x05,
        ReadMap      = 0x06,
        ReadFlags    = 0x07,
    };

    // QMK's HSV, each 0-255, hue a full turn in 256 steps.
    struct Hsv
    {
        uint8_t h = 0;
        uint8_t s = 0;
        uint8_t v = 0;

        friend bool operator==(const Hsv&, const Hsv&) = default;
    };

    struct Rgb
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;

        friend bool operator==(const Rgb&, const Rgb&) = default;
    };

    // What the firmware says of itself (0x00).
    struct Info
    {
        uint8_t format      = 0;
        uint8_t layers      = 0;
        uint8_t leds        = 0;
        uint8_t paletteSize = 0;
        bool    enabled     = false;   // lit by layer, or the RGB effect as before
        uint8_t matrixRows  = 0;
        uint8_t matrixCols  = 0;
    };

    // Which LED sits at which matrix position, and what each LED is: the firmware's LED config.
    struct LedMap
    {
        // [row][column], c_NoLed where a position has none.
        std::vector<std::vector<uint8_t>> matrix;
        std::vector<uint8_t>              flags;   // one per LED

        // The LED of a matrix position, or nullopt: outside the matrix, or none there.
        [[nodiscard]] std::optional<uint8_t> LedAt(size_t row, size_t column) const noexcept;

        // The LEDs no key names that QMK flags as underglow, in order.
        [[nodiscard]] std::vector<uint8_t> UnderglowLeds() const;
    };

    // Everything stored: the palette, and for every layer a palette index per LED.
    struct Colours
    {
        std::vector<Hsv>                  palette;
        std::vector<std::vector<uint8_t>> table;   // [layer][led]
    };

    // The colour QMK makes of an HSV, the plain integer way -- what a drawing of the board shows. The board
    // may add a brightness curve of its own (QMK's USE_CIE1931_CURVE), so this is close, not exact.
    [[nodiscard]] Rgb ToRgb(const Hsv& hsv) noexcept;

    class Protocol : public via::Protocol
    {
    public:
        using via::Protocol::Protocol;

        // Whether the firmware has the command: 0x00's reply, or none when it answers 0xFF -- every board
        // without it. Throws only what the channel throws.
        [[nodiscard]] Task<std::optional<Info>> Probe();

        // Throws ProtocolError when refused, and on a status that is not 0, as every call below. Palettes,
        // tables and writes are checked against the firmware's own `info` before any byte is sent.
        [[nodiscard]] Task<Info> GetInfo();

        [[nodiscard]] Task<std::vector<Hsv>>    GetPalette(const Info& info);
        [[nodiscard]] Task<std::vector<uint8_t>> GetLayer(const Info& info, size_t layer);
        [[nodiscard]] Task<LedMap>              GetLedMap(const Info& info);

        // Palette, then every layer: one reading, in the pieces a report holds.
        [[nodiscard]] Task<Colours> GetColours(const Info& info);

        // Written at once -- the firmware stores each piece and sends it on to the other half. The reply
        // to a write carries only where it went, so a caller reads back to see what the board holds.
        // `first` is where `entries` / `indexes` start: a write of one key's colour is one report.
        [[nodiscard]] Task<void> SetPalette(const Info& info, size_t first, std::vector<Hsv> entries);
        [[nodiscard]] Task<void> SetLayer(const Info& info, size_t layer, size_t first, std::vector<uint8_t> indexes);
        [[nodiscard]] Task<void> SetEnabled(bool enabled);

    private:
        // The request for a sub-id: the id, the sub-id, then the arguments from byte 2.
        [[nodiscard]] static std::vector<uint8_t> MakeRequest(Sub sub, std::initializer_list<uint8_t> arguments = {});

        // Several requests as one series, in order, each reply checked to be the command's and its status 0.
        [[nodiscard]] Task<std::vector<std::vector<uint8_t>>> AskMany(std::vector<std::vector<uint8_t>> requests);
    };
}
