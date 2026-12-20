// SPDX-License-Identifier: GPL-3.0-or-later
//
// LedMapImport - the LED map of a keyboard read from QMK's own description of it, for an offline board whose file
// does not carry one (layer-colours.md): `rgb_matrix.layout` in the keyboard's info.json lists its LEDs in order,
// each with the matrix position of the key it sits under, if any, and QMK's flags.
//
//     "rgb_matrix": { "layout": [ { "matrix": [3, 1], "x": 0, "y": 0, "flags": 4 },     <- LED 0, under a key
//                                 { "x": 20, "y": 3, "flags": 2 }, ... ] }                <- LED 1, underglow
//
// An LED with no matrix position is underglow (flag 2 when the file says nothing); one with a position is a key
// (flag 4). The matrix is the board's own, so the positions are checked against it.
//
// Pure: no device, no window.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nazg::offline
{
    struct LedMapImport
    {
        std::vector<std::vector<uint8_t>> matrix;   // [row][column]: the LED there, 0xFF none
        std::vector<uint8_t>              flags;    // one per LED
        std::string                       error;    // why there is no map, in a sentence; empty when there is one

        [[nodiscard]] bool IsOk() const noexcept { return error.empty(); }
    };

    // `json` is the whole file; `rows` and `columns` the board's matrix.
    [[nodiscard]] LedMapImport ParseQmkLedMap(const std::vector<uint8_t>& json, size_t rows, size_t columns);
}
