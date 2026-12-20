// SPDX-License-Identifier: GPL-3.0-or-later
//
// OfflineBoard - a Vial keyboard that is a saved layout: what answers when a .vil is opened without a keyboard
// (transport/NazgVirtualDevice.h). It speaks the VIA and Vial commands the loader and the keymap sections use, from
// the file's keymap, knobs and layout options, and keeps what is written to it -- so Keymap and Layout work on it
// unchanged, through the protocol code they use on a board, and ToSavedLayout() hands back the file's contents
// with those changes, for saving.
//
// What it serves, the first step (docs/research_material/offline-boards.md):
//
//   VIA     protocol version, layer count, a key by cell or the whole keymap buffer, layout options;
//   Vial    the keyboard id, the definition (XZ-stored: adapters/NazgXzStore.h), the knobs' turns, the lock
//           (always unlocked), and no tap dances, combos, key overrides, alt repeat keys, QMK settings or macros.
//
// Everything else it answers as a firmware without it does -- VIA's 0xFF, Vial's echo -- so the sections that need
// more are not offered. What the file holds that it does not serve is kept as it was, and written back.
//
// Pure: no device, no window.

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "adapters/qmk/NazgQmkKeycodes.h"
#include "adapters/via/NazgKeyboardDefinition.h"
#include "model/NazgSavedLayout.h"
#include "offline/NazgOfflineLayerColours.h"
#include "transport/NazgVirtualDevice.h"

namespace nazg::offline
{
    class OfflineBoard : public VirtualDevice
    {
    public:
        // `definitionJson`: the keyboard's definition as VIA reads it -- a Vial board's own embedded document is
        // one. `file`: the layout. Throws std::runtime_error, saying why, when they do not belong together: a file
        // of a VIA board (it has no UID), one with no layers, or a keymap of another matrix than the definition's.
        OfflineBoard(std::vector<uint8_t> definitionJson, SavedLayout file);

        std::vector<uint8_t> Handle(const std::vector<uint8_t>& report) override;

        // The file's contents, with the keymap, knobs and layout options as they are now.
        [[nodiscard]] SavedLayout ToSavedLayout() const;

        // Whether anything was written since it was opened or last saved.
        [[nodiscard]] bool IsModified() const noexcept { return m_Modified; }
        void               MarkSaved() noexcept { m_Modified = false; }
        void               MarkModified() noexcept { m_Modified = true; }

        // The matrix the file's keymap covers: what a LED map has to fit.
        [[nodiscard]] size_t Rows() const noexcept { return m_Rows; }
        [[nodiscard]] size_t Columns() const noexcept { return m_Columns; }

        // What a list and a header say of it.
        [[nodiscard]] const std::string&          Name() const noexcept { return m_Definition.name; }
        [[nodiscard]] uint16_t                    VendorId() const noexcept { return m_Definition.vendorId; }
        [[nodiscard]] uint16_t                    ProductId() const noexcept { return m_Definition.productId; }
        [[nodiscard]] const std::vector<uint8_t>& DefinitionJson() const noexcept { return m_DefinitionJson; }

    private:
        [[nodiscard]] uint16_t& Cell(size_t layer, size_t row, size_t column);
        [[nodiscard]] size_t    CellCount() const noexcept { return m_Raw.size(); }

        // Vial's own sub-commands, behind 0xFE.
        void HandleVial(std::vector<uint8_t>& data);

        std::vector<uint8_t>       m_DefinitionJson;
        std::vector<uint8_t>       m_DefinitionStored;   // the XZ stream a board serves it as
        via::KeyboardDefinition    m_Definition;
        SavedLayout                m_File;               // as read: what is not served is kept in it
        qmk::KeycodeVersion        m_Version;
        uint32_t                   m_VialProtocol = 6;
        uint64_t                   m_Uid          = 0;

        size_t m_Layers = 0, m_Rows = 0, m_Columns = 0;
        std::vector<uint16_t> m_Raw;       // [layer][row][column], as a board stores it
        std::vector<uint16_t> m_RawFirst;  // the same as it was opened: only what changed is written back

        // Knobs: [layer][knob] counter-clockwise and clockwise, raw.
        size_t                                            m_Knobs = 0;
        std::vector<std::vector<std::array<uint16_t, 2>>> m_KnobRaw;
        std::vector<std::vector<std::array<uint16_t, 2>>> m_KnobRawFirst;

        bool     m_HasLayouts    = false;
        uint32_t m_LayoutOptions = 0;
        uint32_t m_LayoutOptionsFirst = 0;
        // The layer colours module, for a board whose LED map is known; written back only once edited.
        std::optional<LayerColoursModule> m_Colours;
        bool                              m_ColoursEdited = false;

        bool     m_Modified      = false;
    };
}
