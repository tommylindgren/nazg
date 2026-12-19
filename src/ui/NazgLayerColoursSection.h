// SPDX-License-Identifier: GPL-3.0-or-later
//
// LayerColoursSection - a colour for every LED on every layer: the board lights the keys of the layer that
// is active (layer-colours.md). For a board whose firmware answers
// adapters/layercolours' command -- found by probing, as the Switches section is.
//
// The board is the canvas: each key shows the colour it will have on the layer chosen in the strip, a click
// paints it with the chosen palette colour, written at once and read back. Underglow, which has no key, is a
// row of small keys under the board. The palette's sixteen colours are edited here too -- shown while a
// slider moves, stored when it is let go -- and "Light the keys by layer" switches the whole thing on, the
// board keeping its RGB effect until then.
//
// Nothing here has met a board (2026-12-17).
//
// ImGui only, no SDL: compiled into the application, not into nazg_core.

#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "adapters/layercolours/NazgLayerColoursProtocol.h"
#include "async/NazgTask.h"
#include "model/NazgKeyboard.h"
#include "model/NazgUndoStack.h"
#include "transport/NazgHidTransport.h"
#include "ui/NazgSection.h"

namespace nazg
{
    class LayerColoursSection : public Section
    {
    public:
        // The board at `path`, loaded into `keyboard`. All outlive the section -- ui/NazgSection.h.
        LayerColoursSection(HidTransport& transport, std::string path, Keyboard& keyboard, const LegendSettings& legends);

        [[nodiscard]] std::string_view Name() const override { return "Layer colours"; }
        [[nodiscard]] Icon             ColumnIcon() const override { return Icon::Sparkles; }
        [[nodiscard]] SectionGroup     Group() const override { return SectionGroup::Board; }

        [[nodiscard]] Strip DescribeStrip() const override;
        void                OnStripChosen(size_t entry) override;
        void                OnStripHovered(std::optional<size_t> entry) override;

        void DescribeBoard(BoardDescription& board) override;
        void OnBoardEvents(const BoardDescription& board, const BoardEvents& events) override;
        void DrawPanel() override;

        [[nodiscard]] bool IsBusy() const override;

    private:
        // What waits to go to the board, one at a time and in order.
        struct PendingWrite
        {
            enum class Kind
            {
                Leds,      // `indexes` from LED `first` of `layer`
                Palette,   // `entries` from entry `first`
                Enable,
            };

            Kind                         kind = Kind::Leds;
            size_t                       layer = 0;
            size_t                       first = 0;
            std::vector<uint8_t>         indexes;
            std::vector<layercolours::Hsv> entries;
            bool                         enable = false;
        };

        void DrawPalette();
        void DrawTools();
        void DrawSelectionTools();
        void DrawSchemePopup();

        // Paints the keymap's categories onto a layer, or every layer: model/NazgLayerColourScheme.h.
        void ApplyScheme(bool everyLayer);

        // What the mouse does on the board, for one key -- the first of a press and each one dragged over after it.
        void Touch(uint8_t led, bool first);

        // The selected keys' colours on this layer, put on the same keys of other layers.
        void CopySelection();

        // Steps back and forth: each thing the user did -- a stroke of the mouse, a fill, a copy, a colour of the
        // palette moved -- is one. The board is written to match, as for any change.
        void Undo();
        void Redo();
        void Remember();
        void RestoreTo(layercolours::Colours target);

        void Queue(PendingWrite write);
        void Paint(size_t led);

        Task<void> Load();
        Task<void> Write(PendingWrite write);

        // The colour a palette entry is drawn as, 0xRRGGBB.
        [[nodiscard]] uint32_t RgbOf(size_t paletteIndex) const;

        HidTransport&         m_Transport;
        std::string           m_Path;
        Keyboard&             m_Keyboard;
        const LegendSettings& m_Legends;

        std::optional<layercolours::Info> m_Info;
        layercolours::LedMap              m_Map;
        layercolours::Colours             m_Colours;   // as the board holds them, or as being written

        bool        m_IsLoaded = false;
        Task<void>  m_Request;
        std::string m_Message;
        bool        m_IsWarning = false;

        std::vector<PendingWrite> m_Queue;

        size_t m_Layer = 0;        // the layer shown and painted
        std::optional<size_t> m_Peek;   // the layer under the mouse in the strip: shown, as in Keymap, but not painted
        size_t m_Brush = 0;        // the palette entry a click paints with
        size_t m_CopyFrom = 0;     // Copy layer's source

        // The slider being moved: its palette entry is stored when it is let go.
        bool m_EditingPalette = false;

        // What a press on a key does: paints it, or selects it -- the selection being the keys whose colours
        // Copy puts on other layers. Either goes on over the keys the mouse is dragged across, a selection
        // adding them, or taking them off when the first one pressed was selected already.
        enum class Tool
        {
            Paint,
            Select,
        };
        Tool                   m_Tool = Tool::Paint;
        std::set<uint8_t>      m_Selected;   // LEDs, so the selection holds across layers
        bool                   m_Dragging  = false;
        bool                   m_DragAdds  = true;
        std::optional<uint8_t> m_LastTouched;
        // The steps taken, and the state a stroke of painting began from -- remembered at the first key it changes.
        UndoStack<layercolours::Colours> m_History;
        layercolours::Colours            m_StrokeBefore;
        bool                             m_StrokeRecorded = true;

        std::set<size_t>       m_CopyTargets;   // the layers Copy colours writes to; this layer is never one

        // Colour by keymap: the dialog asked for, and its choice of layers.
        bool m_OpenScheme       = false;
        bool m_SchemeEveryLayer = false;

        // Per key of the board last described: its LED, or none.
        std::vector<std::optional<uint8_t>> m_KeyLed;
    };
}
