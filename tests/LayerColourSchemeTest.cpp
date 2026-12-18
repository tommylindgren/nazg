// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the layer colours' start from the keymap: which category a keycode is, what a transparent key takes
// from below, and which palette slot each category has (model/NazgLayerColourScheme.h).
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "model/NazgLayerColourScheme.h"

#include "adapters/qmk/NazgQmkExpression.h"
#include "TestSupport.h"

#include <string>
#include <vector>

using nazg::KeyCategory;

namespace
{
    // The category of a keycode written as in a keymap; a name Nazg cannot parse fails the check that asks.
    KeyCategory Of(const std::string& text, bool& parsed)
    {
        const auto keycode = nazg::qmk::ParseExpression(text, nazg::qmk::c_LatestKeycodeVersion);
        parsed             = keycode.has_value();
        return keycode ? nazg::CategoryOf(*keycode) : KeyCategory::Other;
    }

    void Expect(const char* text, KeyCategory expected)
    {
        bool       parsed   = false;
        const auto category = Of(text, parsed);
        std::string what    = std::string(text) + " is " + std::string(nazg::NameOf(expected));
        Check(parsed && category == expected, what.c_str());
    }

    void TestCategories()
    {
        std::printf("categories\n");

        Expect("KC_NO", KeyCategory::Off);
        Expect("KC_A", KeyCategory::Letter);
        Expect("KC_Z", KeyCategory::Letter);
        Expect("KC_1", KeyCategory::Number);
        Expect("KC_0", KeyCategory::Number);
        Expect("KC_P5", KeyCategory::Number);
        Expect("KC_F1", KeyCategory::Function);
        Expect("KC_F12", KeyCategory::Function);
        Expect("KC_F24", KeyCategory::Function);
        Expect("KC_LSFT", KeyCategory::Modifier);
        Expect("KC_RALT", KeyCategory::Modifier);
        Expect("KC_LGUI", KeyCategory::Modifier);
        Expect("KC_CAPS", KeyCategory::Modifier);
        Expect("KC_ESC", KeyCategory::Erase);
        Expect("KC_DEL", KeyCategory::Erase);
        Expect("KC_BSPC", KeyCategory::Erase);
        Expect("KC_TAB", KeyCategory::Tab);
        Expect("KC_SPC", KeyCategory::Space);
        Expect("KC_ENT", KeyCategory::Enter);
        Expect("KC_PENT", KeyCategory::Enter);
        Expect("KC_SCLN", KeyCategory::Punctuation);
        Expect("KC_LBRC", KeyCategory::Punctuation);
        Expect("KC_QUOT", KeyCategory::Punctuation);
        Expect("KC_NUBS", KeyCategory::Punctuation);
        Expect("KC_PPLS", KeyCategory::Punctuation);
        Expect("KC_UP", KeyCategory::Navigation);
        Expect("KC_HOME", KeyCategory::Navigation);
        Expect("KC_PGDN", KeyCategory::Navigation);
        Expect("MS_UP", KeyCategory::MouseMove);
        Expect("MS_WHLU", KeyCategory::MouseMove);
        Expect("MS_BTN1", KeyCategory::MouseButton);
        Expect("KC_MUTE", KeyCategory::Media);
        Expect("KC_VOLU", KeyCategory::Media);
        Expect("KC_MPLY", KeyCategory::Media);
        Expect("RM_TOGG", KeyCategory::Lighting);
        Expect("UG_TOGG", KeyCategory::Lighting);
        Expect("QK_LLCK", KeyCategory::Layer);
        Expect("TD(0)", KeyCategory::Other);
    }

    void TestComposed()
    {
        std::printf("keys made of others\n");

        Expect("MO(3)", KeyCategory::Layer);
        Expect("TG(1)", KeyCategory::Layer);
        Expect("DF(0)", KeyCategory::Layer);
        Expect("OSL(2)", KeyCategory::Layer);
        Expect("LT(1, KC_SPC)", KeyCategory::Space);          // a tap-hold is what it taps
        Expect("LALT_T(KC_ENT)", KeyCategory::Enter);
        Expect("MT(MOD_LGUI, KC_SPC)", KeyCategory::Space);
        Expect("LSFT(KC_A)", KeyCategory::Letter);             // Shift with a letter is the letter
        Expect("LSFT(KC_8)", KeyCategory::Punctuation);        // with anything else, a symbol
        Expect("LALT(KC_8)", KeyCategory::Punctuation);
        Expect("OSM(MOD_LSFT)", KeyCategory::Modifier);

        // Keys of a Swedish layer of symbols, on digit and other keys: with a modifier held they type a symbol.
        Expect("LSFT(KC_2)", KeyCategory::Punctuation);        // "
        Expect("LSFT(KC_7)", KeyCategory::Punctuation);        // /
        Expect("LSFT(KC_9)", KeyCategory::Punctuation);        // )
        Expect("LSFT(LALT(KC_7))", KeyCategory::Punctuation);  // Shift and Alt together: the .vil's LSA(KC_7)
        Expect("LSFT(LALT(KC_9))", KeyCategory::Punctuation);
        Expect("LALT(KC_RBRC)", KeyCategory::Punctuation);
        Expect("LSFT(KC_EQL)", KeyCategory::Punctuation);
        Expect("LSFT(KC_NUBS)", KeyCategory::Punctuation);
        Expect("KC_8", KeyCategory::Number);                   // the same key, bare, is a digit
    }

    void TestTransparent()
    {
        std::printf("a transparent key is dark: only what a layer changes lights\n");

        using namespace nazg;
        Keymap keymap(3, 1, 3);
        keymap.Set(0, 0, 0, NamedKey{ "KC_A" });
        keymap.Set(0, 0, 1, NamedKey{ "KC_SPC" });
        keymap.Set(0, 0, 2, NamedKey{ "KC_LSFT" });
        // Layer 1: the first transparent, the second its own, the third switched off.
        keymap.Set(1, 0, 0, NamedKey{ "KC_TRNS" });
        keymap.Set(1, 0, 1, NamedKey{ "KC_UP" });
        keymap.Set(1, 0, 2, NamedKey{ "KC_NO" });
        // Layer 2: everything transparent.
        for (uint8_t column = 0; column < 3; ++column)
            keymap.Set(2, 0, column, NamedKey{ "KC_TRNS" });

        Check(CategoryAt(keymap, 1, 0, 0) == KeyCategory::Off, "transparent: dark, whatever is below");
        Check(CategoryAt(keymap, 1, 0, 1) == KeyCategory::Navigation, "a key of its own keeps its category");
        Check(CategoryAt(keymap, 1, 0, 2) == KeyCategory::Off, "KC_NO is dark too");
        Check(CategoryAt(keymap, 2, 0, 0) == KeyCategory::Off && CategoryAt(keymap, 2, 0, 1) == KeyCategory::Off,
              "a layer of nothing but transparent keys lights nothing");
        Check(CategoryAt(keymap, 0, 0, 0) == KeyCategory::Letter, "layer 0 is its own");
        Check(KeycodeAt(keymap, 1, 0, 0) == nullptr && KeycodeAt(keymap, 1, 0, 1) != nullptr, "the keycode is the layer's own, none if transparent");
        Check(CategoryAt(keymap, 5, 0, 0) == KeyCategory::Off, "outside the keymap is nothing");
    }

    void TestLetterText()
    {
        std::printf("text that is a letter\n");

        using nazg::IsLetterText;
        Check(IsLetterText("a") && IsLetterText("Z"), "ASCII letters");
        Check(IsLetterText("\xC3\xA4") && IsLetterText("\xC3\x85") && IsLetterText("\xC3\xB6"), "a-umlaut, A-ring, o-umlaut: Swedish's");
        Check(IsLetterText("\xC3\xB1") && IsLetterText("\xC3\x9F"), "n-tilde, sharp s");
        Check(IsLetterText("\xCE\xB1") && IsLetterText("\xD0\xB6"), "Greek and Cyrillic");
        Check(!IsLetterText("") && !IsLetterText("1") && !IsLetterText(";") && !IsLetterText("["), "digits, marks and nothing are not");
        Check(!IsLetterText("\xC3\x97") && !IsLetterText("\xC3\xB7"), "the multiplication and division signs are not");
        Check(!IsLetterText("\xC2\xA4") && !IsLetterText("\xE2\x82\xAC"), "the currency signs are not");
        Check(!IsLetterText("\xC3"), "a cut-off character is not");
    }

    void TestSlots()
    {
        std::printf("palette slots\n");

        using namespace nazg;
        bool inRange = true;
        for (size_t category = 0; category < c_KeyCategoryCount; ++category)
            inRange = inRange && PaletteSlotOf(static_cast<KeyCategory>(category)) < 16 &&
                      !NameOf(static_cast<KeyCategory>(category)).empty();
        Check(inRange, "every category has a slot in the sixteen, and a name");
        Check(PaletteSlotOf(KeyCategory::Off) == 14, "no function is the palette's black");

        bool underglowInRange = true;
        for (size_t layer = 0; layer < 12; ++layer)
            underglowInRange = underglowInRange && UnderglowSlotOf(layer) < 16;
        Check(underglowInRange && UnderglowSlotOf(0) != UnderglowSlotOf(1), "underglow's slot changes with the layer, and stays in range");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestCategories();
    TestComposed();
    TestTransparent();
    TestLetterText();
    TestSlots();

    return TestResult();
}
