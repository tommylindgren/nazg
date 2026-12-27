// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Rico <rico@mymakercorner.com>
//
// SavedLayoutTransfer - a saved layout (model/NazgSavedLayout.h: a .vil, or VIA's .layout.json) and the open
// board: what the board holds, what a file would change on it, and the writing of it. ui-design.md,
// "Saved layouts".
//
// Reading takes the keymap, the knobs and layout options from the Keyboard -- the sections keep
// them as the board stores them after each write -- and reads the rest: macros, tap dances,
// combos, key overrides, alt repeat keys and QMK settings, about a second on the Model F.
//
// Comparing is pure: what differs, slot by slot, and what is left out and why -- a keymap of
// another matrix, slots past the board's count, macros too long for its buffer. Writing writes
// only what differs and reads each back, as the sections do: what the board did not keep is said.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "adapters/layercolours/NazgLayerColoursProtocol.h"
#include "adapters/vial/NazgVialProtocol.h"
#include "adapters/vial/NazgVialSavedLayout.h"
#include "async/NazgTask.h"
#include "model/NazgKeyboard.h"

namespace nazg
{
    // What the board holds, as a saved layout, and what writing macros back needs.
    struct BoardContents
    {
        SavedLayout          layout;
        std::vector<uint8_t> macroBytes;   // the buffer as read, up to the last macro's end
        uint16_t             macroBufferSize = 0;
    };

    // A saved layout's text, Vial's or VIA's -- told apart by their content -- read for `keyboard`.
    // Throws std::runtime_error when it is no saved layout.
    [[nodiscard]] SavedLayout ReadSavedLayoutFile(std::string_view text, const Keyboard& keyboard);

    // `vendorId` and `productId`: the board's, written into the file Nazg saves.
    [[nodiscard]] Task<BoardContents> ReadBoardContents(vial::Protocol& protocol, const Keyboard& keyboard,
                                                        uint16_t vendorId, uint16_t productId);

    struct KeyChange
    {
        uint8_t layer  = 0;
        uint8_t row    = 0;
        uint8_t column = 0;
        Keycode now;
        Keycode then;
    };

    struct KnobChange
    {
        uint8_t layer     = 0;
        uint8_t knob      = 0;
        bool    clockwise = false;
        Keycode now;
        Keycode then;
    };

    // What a file changes on the board.
    struct LayoutChanges
    {
        bool                    keymapFits = true;   // same matrix: the keymap, knobs and layout options load
        std::vector<KeyChange>  keys;                 // the keys a definition key uses, by layer
        std::vector<KnobChange> knobs;
        std::optional<uint32_t> layoutOptions;        // the file's, when it differs
        std::vector<size_t>     macros;               // slots that differ
        std::vector<size_t>     tapDances;
        std::vector<size_t>     combos;
        std::vector<size_t>     keyOverrides;
        std::vector<size_t>     altRepeatKeys;
        std::vector<uint16_t>   qmkSettings;          // qsids that differ

        // The layer colours (layer-colours.md): the palette's entries, the layers and the switch that differ.
        std::vector<size_t>  colourPalette;
        std::vector<size_t>  colourLayers;
        std::optional<bool>  colourEnabled;

        // What the file holds that is not loaded, each said in the review: "the file's keymap has
        // 8 × 16 cells, this keyboard's 8 × 18".
        std::vector<std::string> leftOut;

        // How many writes: a key, a turn, a slot, a setting each; the macros one.
        [[nodiscard]] size_t Count() const noexcept;
        [[nodiscard]] bool   IsEmpty() const noexcept { return Count() == 0; }

        // A locked Vial board refuses the macro buffer, and stores QK_BOOT as nothing: the writes need
        // it unlocked (via-vial-commands.md, "What the lock gates").
        [[nodiscard]] bool NeedsUnlock(const SavedLayout& file) const;
    };

    [[nodiscard]] LayoutChanges CompareWithBoard(const BoardContents& board, const SavedLayout& file,
                                                 const Keyboard& keyboard);

    // The parts of a saved layout a user may load by themselves: all of them by default. The keymap takes the
    // knobs and the layout options with it; the features are the tap dances, combos, key overrides and alt repeat
    // keys.
    namespace LoadPart
    {
        inline constexpr uint8_t Keymap   = 0x01;
        inline constexpr uint8_t Macros   = 0x02;
        inline constexpr uint8_t Features = 0x04;
        inline constexpr uint8_t Settings = 0x08;
        inline constexpr uint8_t Colours  = 0x10;
        inline constexpr uint8_t All      = 0x1F;
    }

    // The LED map a saved layout's colours carry, in the protocol's own type: empty where the file has none (saved
    // before Nazg kept it, or by a board that would not say).
    [[nodiscard]] layercolours::LedMap LedMapOf(const SavedLayerColours& colours);

    // `changes` with every part not in `parts` left out -- what is written is what is chosen.
    [[nodiscard]] LayoutChanges OnlyParts(LayoutChanges changes, uint8_t parts);

    // What of the layer colours a user chose to load: which layers, and the palette. All by default. The palette is
    // shared by every layer, so loading it changes how a layer not loaded looks: see LayersChangedByPalette().
    struct ColourChoice
    {
        uint32_t layers  = 0xFFFFFFFFu;   // a bit for each layer, the lowest for layer 0
        bool     palette = true;

        [[nodiscard]] bool HasLayer(size_t layer) const noexcept { return layer < 32 && ((layers >> layer) & 1u) != 0; }
    };

    // `changes` of the parts in `parts`, and of the colours only those `colours` chose.
    [[nodiscard]] LayoutChanges OnlyChosen(LayoutChanges changes, uint8_t parts, const ColourChoice& colours);

    // The colours the keyboard would hold once `chosen` is written: its own, with the palette, the layers and the switch
    // that `chosen` changes taken from the file. For showing the board as it will be.
    [[nodiscard]] SavedLayerColours ColoursAfter(const SavedLayerColours& board, const SavedLayerColours& file,
                                                 const LayoutChanges& chosen);

    // The layers `chosen` does not load whose colours still change, because they use a palette entry it does: they are
    // painted with entries, not colours.
    [[nodiscard]] std::vector<size_t> LayersChangedByPalette(const SavedLayerColours& board, const LayoutChanges& chosen);

    // How many writes one part takes in `changes`.
    [[nodiscard]] size_t CountOf(const LayoutChanges& changes, uint8_t part) noexcept;

    // How a write goes: done of total, what the board did not keep, and what still differs -- every
    // change at the start, each gone once written and kept, so a write stopped half way leaves the
    // rest in it.
    struct WriteProgress
    {
        size_t                   done  = 0;
        size_t                   total = 0;
        std::vector<std::string> notKept;
        LayoutChanges            left;
    };

    // Writes every change, each read back. Throws when the board goes away; what was written stays.
    [[nodiscard]] Task<void> WriteChanges(vial::Protocol& protocol, const Keyboard& keyboard, const BoardContents& board,
                                          const SavedLayout& file, const LayoutChanges& changes,
                                          WriteProgress& progress);
}
