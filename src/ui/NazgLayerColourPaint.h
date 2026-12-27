// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the layer colours section and the review of a saved layout share when they draw colours on the board:
// how a key takes the colour of its LED, and the underglow's small keys under the board.
//
// ImGui only, no SDL: compiled into the application, not into nazg_core.

#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "adapters/layercolours/NazgLayerColoursProtocol.h"
#include "ui/NazgBoardDescription.h"

namespace nazg
{
    // The colour QMK makes of hue, saturation and value, 0xRRGGBB.
    [[nodiscard]] uint32_t PackedRgbOf(uint8_t hue, uint8_t saturation, uint8_t value) noexcept;

    // Whether an LED of this colour is lit at all: a black LED is off. The one threshold for both the section and the
    // review, so a key looks the same in either.
    [[nodiscard]] bool IsLitColour(uint32_t rgb) noexcept;

    // `key` as the LED under it is lit with `rgb`, 0xRRGGBB. A black LED is an LED that is off: its key looks as it
    // does on Keymap, in every theme, so what is lit stands out against it. Any other colour is the key's own, shown
    // as chosen, on every layer, so neither Keymap's sinking of a key that falls through nor its dimmed legends may
    // touch it. A command's header and band are coloured for the theme's faces, not for a colour of the user's.
    void PaintKey(BoardKey& key, uint32_t rgb);

    // The underglow, which has no key: a small one for each LED `map` calls underglow, under the board, half on each
    // side, painted with `rgbOf`. Returns their LEDs in the order the keys were added at the end of `board`.
    std::vector<uint8_t> AddUnderglowKeys(BoardDescription& board, const layercolours::LedMap& map,
                                          const std::function<uint32_t(uint8_t led)>& rgbOf);
}
