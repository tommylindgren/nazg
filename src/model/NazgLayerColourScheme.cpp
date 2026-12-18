// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgLayerColourScheme.h"

#include <cstring>
#include <string>

#include "adapters/qmk/NazgQmkKeycodes.h"

namespace nazg
{
    namespace
    {
        bool StartsWith(std::string_view text, std::string_view prefix) noexcept
        {
            return text.substr(0, prefix.size()) == prefix;
        }

        bool IsOneOf(std::string_view name, std::initializer_list<std::string_view> names) noexcept
        {
            for (std::string_view candidate : names)
                if (name == candidate)
                    return true;
            return false;
        }

        bool IsDigit(char c) noexcept { return c >= '0' && c <= '9'; }
        bool IsLetter(char c) noexcept { return c >= 'A' && c <= 'Z'; }

        // KC_A to KC_Z.
        bool IsLetterKey(std::string_view name) noexcept
        {
            return name.size() == 4 && StartsWith(name, "KC_") && IsLetter(name[3]);
        }

        KeyCategory CategoryOfName(std::string_view name) noexcept
        {
            if (name == "KC_NO")
                return KeyCategory::Off;

            if (IsLetterKey(name))
                return KeyCategory::Letter;

            // KC_0 to KC_9, and the keypad's KC_P0 to KC_P9.
            if ((name.size() == 4 && StartsWith(name, "KC_") && IsDigit(name[3])) ||
                (name.size() == 5 && StartsWith(name, "KC_P") && IsDigit(name[4])))
                return KeyCategory::Number;

            // KC_F1 to KC_F24.
            if ((name.size() == 5 || name.size() == 6) && StartsWith(name, "KC_F") && IsDigit(name[4]))
                return KeyCategory::Function;

            if (IsOneOf(name, { "KC_LCTL", "KC_LSFT", "KC_LALT", "KC_LGUI", "KC_RCTL", "KC_RSFT", "KC_RALT", "KC_RGUI", "KC_CAPS" }))
                return KeyCategory::Modifier;
            if (IsOneOf(name, { "KC_ESC", "KC_DEL", "KC_BSPC" }))
                return KeyCategory::Erase;
            if (name == "KC_TAB")
                return KeyCategory::Tab;
            if (name == "KC_SPC")
                return KeyCategory::Space;
            if (IsOneOf(name, { "KC_ENT", "KC_PENT" }))
                return KeyCategory::Enter;
            if (IsOneOf(name, { "KC_UP", "KC_DOWN", "KC_LEFT", "KC_RGHT", "KC_HOME", "KC_END", "KC_PGUP", "KC_PGDN", "KC_INS",
                                "KC_PSCR", "KC_SCRL", "KC_PAUS" }))
                return KeyCategory::Navigation;
            if (IsOneOf(name, { "KC_MINS", "KC_EQL", "KC_LBRC", "KC_RBRC", "KC_BSLS", "KC_NUHS", "KC_SCLN", "KC_QUOT", "KC_GRV",
                                "KC_COMM", "KC_DOT", "KC_SLSH", "KC_NUBS", "KC_PPLS", "KC_PMNS", "KC_PAST", "KC_PSLS", "KC_PDOT",
                                "KC_PEQL", "KC_PCMM" }))
                return KeyCategory::Punctuation;
            if (IsOneOf(name, { "QK_LLCK", "QK_LAYER_LOCK" }))
                return KeyCategory::Layer;

            // The rest by QMK's own grouping: the table names each keycode's.
            if (const qmk::KeycodeEntry* entry = qmk::FindKeycodeByName(name, qmk::c_LatestKeycodeVersion))
            {
                const std::string_view group = entry->group;
                if (group == "mouse")
                    return name.find("BTN") != std::string_view::npos ? KeyCategory::MouseButton : KeyCategory::MouseMove;
                if (group == "media")
                    return KeyCategory::Media;
                if (group == "rgb" || group == "rgb_matrix" || group == "underglow" || group == "led_matrix" ||
                    group == "backlight")
                    return KeyCategory::Lighting;
            }
            return KeyCategory::Other;
        }
    }

    bool IsTransparent(const Keycode& keycode) noexcept
    {
        const NamedKey* named = std::get_if<NamedKey>(&keycode);
        return named != nullptr && named->name == "KC_TRNS";
    }

    KeyCategory CategoryOf(const Keycode& keycode) noexcept
    {
        if (const NamedKey* named = std::get_if<NamedKey>(&keycode))
            return named->name == "KC_TRNS" ? KeyCategory::Off : CategoryOfName(named->name);

        // A tap-hold is what it types when tapped.
        if (const ModTapKey* tap = std::get_if<ModTapKey>(&keycode))
            return CategoryOfName(tap->key);
        if (const LayerTapKey* tap = std::get_if<LayerTapKey>(&keycode))
            return CategoryOfName(tap->key);
        if (const SwapHandsTapKey* tap = std::get_if<SwapHandsTapKey>(&keycode))
            return CategoryOfName(tap->key);

        // Shift with a letter is the letter; with anything else, a symbol.
        if (const ModifiedKey* modified = std::get_if<ModifiedKey>(&keycode))
            return IsLetterKey(modified->key) && Mod::KindsOf(modified->mods) == 0x02 ? KeyCategory::Letter : KeyCategory::Punctuation;

        if (std::holds_alternative<LayerKey>(keycode) || std::holds_alternative<LayerModKey>(keycode))
            return KeyCategory::Layer;
        if (std::holds_alternative<OneShotModKey>(keycode))
            return KeyCategory::Modifier;
        return KeyCategory::Other;   // a macro, a tap dance, a value Nazg does not know
    }

    const Keycode* KeycodeAt(const Keymap& keymap, uint8_t layer, uint8_t row, uint8_t column)
    {
        if (!keymap.Contains(layer, row, column))
            return nullptr;
        const Keycode& keycode = keymap.At(layer, row, column);
        return IsTransparent(keycode) ? nullptr : &keycode;
    }

    KeyCategory CategoryAt(const Keymap& keymap, uint8_t layer, uint8_t row, uint8_t column)
    {
        const Keycode* keycode = KeycodeAt(keymap, layer, row, column);
        return keycode != nullptr ? CategoryOf(*keycode) : KeyCategory::Off;
    }

    bool IsLetterText(std::string_view utf8) noexcept
    {
        if (utf8.empty())
            return false;

        // The first code point.
        const auto byte = [&](size_t index) { return static_cast<uint32_t>(static_cast<unsigned char>(utf8[index])); };
        uint32_t   code = byte(0);
        size_t     size = 1;
        if (code >= 0xF0)      { size = 4; code &= 0x07; }
        else if (code >= 0xE0) { size = 3; code &= 0x0F; }
        else if (code >= 0xC0) { size = 2; code &= 0x1F; }
        if (utf8.size() < size)
            return false;
        for (size_t index = 1; index < size; ++index)
            code = (code << 6) | (byte(index) & 0x3F);

        if ((code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z'))
            return true;
        if (code >= 0x00C0 && code <= 0x024F)   // Latin-1 and Latin Extended: not the multiplication or division sign
            return code != 0x00D7 && code != 0x00F7;
        return code >= 0x0370 && code <= 0x052F;   // Greek and Cyrillic
    }

    uint8_t PaletteSlotOf(KeyCategory category) noexcept
    {
        switch (category)
        {
        case KeyCategory::Off:         return 14;   // the default palette's black
        case KeyCategory::Letter:      return 4;
        case KeyCategory::Number:      return 3;
        case KeyCategory::Function:    return 12;
        case KeyCategory::Modifier:    return 2;
        case KeyCategory::Erase:       return 11;
        case KeyCategory::Tab:         return 6;
        case KeyCategory::Space:       return 1;
        case KeyCategory::Enter:       return 8;
        case KeyCategory::Punctuation: return 9;
        case KeyCategory::Navigation:  return 13;
        case KeyCategory::MouseMove:   return 7;
        case KeyCategory::MouseButton: return 1;
        case KeyCategory::Media:       return 10;
        case KeyCategory::Lighting:    return 0;
        case KeyCategory::Layer:       return 5;
        case KeyCategory::Other:       return 7;
        }
        return 14;
    }

    std::string_view NameOf(KeyCategory category) noexcept
    {
        switch (category)
        {
        case KeyCategory::Off:         return "No function, or transparent";
        case KeyCategory::Letter:      return "Letters";
        case KeyCategory::Number:      return "Numbers";
        case KeyCategory::Function:    return "Function keys";
        case KeyCategory::Modifier:    return "Modifiers";
        case KeyCategory::Erase:       return "Esc, Delete, Backspace";
        case KeyCategory::Tab:         return "Tab";
        case KeyCategory::Space:       return "Space";
        case KeyCategory::Enter:       return "Enter";
        case KeyCategory::Punctuation: return "Punctuation and symbols";
        case KeyCategory::Navigation:  return "Arrows and navigation";
        case KeyCategory::MouseMove:   return "Mouse movement and wheel";
        case KeyCategory::MouseButton: return "Mouse buttons";
        case KeyCategory::Media:       return "Media";
        case KeyCategory::Lighting:    return "Lighting";
        case KeyCategory::Layer:       return "Layer keys";
        case KeyCategory::Other:       return "Macros and the rest";
        }
        return {};
    }

    uint8_t UnderglowSlotOf(size_t layer) noexcept
    {
        static constexpr uint8_t c_Slots[] = { 4, 0, 13, 10, 5, 3, 8, 6 };
        return c_Slots[layer % (sizeof(c_Slots) / sizeof(c_Slots[0]))];
    }
}
