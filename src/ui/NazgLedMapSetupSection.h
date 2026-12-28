// SPDX-License-Identifier: GPL-3.0-or-later
//
// LedMapSetupSection - telling Nazg which LED sits under which key, for an offline file that does not say
// (layer-colours.md). It stands where Layer colours will be: a .vil holds the keymap and a colour per LED number,
// and the firmware knows what a number means -- here there is no firmware. It offers three ways, and hands the
// map to the file when one is done; the board is then opened again and the real Layer colours section is there.
//
//   * Choose the keyboard's QMK info.json or keyboard.json (the file dialog is Nazg's: this only asks for it),
//   * Paste the firmware's g_led_config,
//   * Point them out by hand: LED 0, LED 1 ... each named, its key clicked -- for a board whose LED order is
//     known (from the source, or the board) but not written anywhere Nazg can read.
//
// ImGui only, no SDL: compiled into the application, not into nazg_core.

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "model/NazgKeyboard.h"
#include "ui/NazgSection.h"

namespace nazg
{
    class LedMapSetupSection : public Section
    {
    public:
        LedMapSetupSection(Keyboard& keyboard, const LegendSettings& legends);

        [[nodiscard]] std::string_view Name() const override { return "Layer colours"; }
        [[nodiscard]] Icon             ColumnIcon() const override { return Icon::Sparkles; }
        [[nodiscard]] SectionGroup     Group() const override { return SectionGroup::Board; }

        void DescribeBoard(BoardDescription& board) override;
        void OnBoardEvents(const BoardDescription& board, const BoardEvents& events) override;
        void DrawPanel() override;

        [[nodiscard]] std::optional<LedMapAction> TakeLedMapAction() override;

    private:
        enum class Mode
        {
            Choose,      // the three ways
            Paste,       // g_led_config pasted
            HandSetup,   // how many LEDs there are
            ByHand,      // one LED at a time
            Review,      // every LED placed
        };

        // One LED's place while pointing them out: a matrix cell (row * columns + column), or one of these.
        static constexpr int c_Unplaced = -1;
        static constexpr int c_NoKey    = -2;   // underglow: under no key
        static constexpr int c_Skipped  = -3;

        struct Step
        {
            size_t led;
            int    before;
        };

        void   DrawChoose();
        void   DrawPaste();
        void   DrawHandSetup();
        void   DrawByHand();
        void   DrawReview();
        void   Place(size_t led, int cell, bool remember = true);
        void   Advance();
        void   Undo();
        void   Apply(offline::LedMapImport map);
        [[nodiscard]] offline::LedMapImport MapOfHand() const;
        [[nodiscard]] std::optional<int>    Guess() const;   // the cell of the key most likely next

        Keyboard&             m_Keyboard;
        const LegendSettings& m_Legends;
        size_t                m_Rows = 0, m_Columns = 0;

        Mode m_Mode = Mode::Choose;

        // From the board as drawn: each key's cell, and where it is, so a guess can look along a row.
        struct KeyAt
        {
            int   cell;
            float x, y;
        };
        std::vector<std::optional<int>> m_KeyCell;   // [key index in the description]
        std::vector<KeyAt>              m_Keys;      // the keys that have a cell, once each

        // Paste.
        std::vector<char>                   m_Paste = std::vector<char>(1 << 16, '\0');
        std::optional<offline::LedMapImport> m_Pasted;

        // By hand.
        int                m_Total = 0;
        std::vector<int>   m_Place;   // [led]
        size_t             m_Cursor = 0;
        std::vector<Step>  m_History;
        bool               m_GuessOn = true;

        std::optional<LedMapAction> m_Action;
        std::string                 m_Message;
    };
}
