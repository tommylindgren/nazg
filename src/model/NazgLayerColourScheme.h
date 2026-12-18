// SPDX-License-Identifier: GPL-3.0-or-later
//
// A way to start the layer colours from the keymap (layer-colours.md): every key is put in a category by what
// it does -- letters, numbers, modifiers, arrows, the mouse, media, layers -- and each category has a slot in
// the palette. Painting a layer by it is a starting point to change by hand.
//
// A category's colour is its palette entry, so a palette entry changed changes every key of its category.
// The slots are those of the firmware's default palette (vial_layer_colours' lc_default_palette); a palette
// the user has changed keeps the slots and gives them the new colours.
//
// Pure: no device, no window.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "model/NazgKeyboard.h"
#include "model/NazgKeycode.h"

namespace nazg
{
    enum class KeyCategory : uint8_t
    {
        Off,           // KC_NO: nothing happens, and the key is dark
        Letter,
        Number,        // the digits, and the keypad's
        Function,      // F1 to F24
        Modifier,      // Shift, Ctrl, Alt, Gui, Caps Lock
        Erase,         // Esc, Delete, Backspace
        Tab,
        Space,
        Enter,
        Punctuation,   // marks and symbols, with Shift or without
        Navigation,    // arrows, Home, End, Page Up and Down, Insert, Print Screen
        MouseMove,     // the pointer and the wheel
        MouseButton,
        Media,         // volume, play, brightness
        Lighting,      // RGB, backlight, underglow
        Layer,         // MO, TO, TG, DF, OSL, TT -- and layer lock
        Other,         // macros, tap dances, anything not placed above
    };

    inline constexpr size_t c_KeyCategoryCount = static_cast<size_t>(KeyCategory::Other) + 1;

    // The category of a keycode. A tap-hold takes its tap's, as its keycap's class does (ui-design.md); Shift
    // with a key is a symbol unless the key is a letter. KC_TRNS is none of them: see IsTransparent().
    [[nodiscard]] KeyCategory CategoryOf(const Keycode& keycode) noexcept;

    [[nodiscard]] bool IsTransparent(const Keycode& keycode) noexcept;

    // The category of the key at `row`, `column` on `layer`, by what the layer itself puts there. A transparent
    // key does nothing of its own, so it is Off: only the keys a layer changes light, and a layer's colours are
    // not those of the layers under it (user, 2026-12-18: holding a layer key must show what that layer does, not
    // the base layer's colours still lit).
    [[nodiscard]] KeyCategory CategoryAt(const Keymap& keymap, uint8_t layer, uint8_t row, uint8_t column);

    // The keycode the layer itself has at that key: none where it is transparent, or outside the keymap.
    [[nodiscard]] const Keycode* KeycodeAt(const Keymap& keymap, uint8_t layer, uint8_t row, uint8_t column);

    // Whether what a key types, as the host layout names it, is a letter -- whatever its keycode is called:
    // Swedish's a-ring, a-umlaut and o-umlaut sit on QMK's [, ' and ;. UTF-8, its first character: Latin with its
    // accents, Greek and Cyrillic. The layer colours count such a key a letter, not a symbol.
    [[nodiscard]] bool IsLetterText(std::string_view utf8) noexcept;

    // Its slot in the 16-entry palette, and the name it is shown by.
    [[nodiscard]] uint8_t         PaletteSlotOf(KeyCategory category) noexcept;
    [[nodiscard]] std::string_view NameOf(KeyCategory category) noexcept;

    // The slot underglow takes on a layer: one a layer, in turn, so the layer in use shows from the sides.
    [[nodiscard]] uint8_t UnderglowSlotOf(size_t layer) noexcept;
}
