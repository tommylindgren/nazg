// SPDX-License-Identifier: GPL-3.0-or-later
//
// Wrapping bytes in an XZ stream without compressing them: LZMA2's "uncompressed chunk", which every XZ reader
// accepts. For the one place Nazg must PRODUCE what a board produces -- the offline board's definition, which a
// Vial board serves XZ-compressed and the loader inflates (adapters/NazgXz.h, adapters/vial/NazgVialDefinition.h).
// A few KB, never sent over a wire, so compressing it would buy nothing.
//
// One block, no check (minlzma's "no check", which the loader accepts), the stream's and block's headers and the
// index with their CRC-32s as the format asks. Checked against Python's lzma module when written.
//
// Pure: no device, no window.

#pragma once

#include <cstdint>
#include <vector>

namespace nazg
{
    // `data` as an XZ stream that inflates to it. Empty for no data: nothing inflates to nothing.
    [[nodiscard]] std::vector<uint8_t> StoreXz(const std::vector<uint8_t>& data);
}
