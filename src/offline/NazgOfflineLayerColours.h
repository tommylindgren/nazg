// SPDX-License-Identifier: GPL-3.0-or-later
//
// OfflineLayerColours - the layer colours module of a firmware, as an offline board answers it
// (layer-colours.md): the same 0xB0 commands the firmware's layer_colours.c serves, over the file's own
// palette and table, so the Layer colours section works on a .vil with no keyboard.
//
// What a firmware knows and a file did not is the LED map -- which LED sits at which matrix position, and what
// each LED is. Nazg saves it with the colours (SavedLayerColours::ledMatrix), so a file saved from a keyboard with
// the module carries it and any board can be painted offline. A file saved before that has none: the boards whose
// map is built in (the Halcyon Elora rev2: splitkb's halcyon_overrides.c, `g_led_config`) are found by the file's
// UID, and any other board gets no module and so no section.
//
// Pure: no device, no window.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "model/NazgSavedLayout.h"

namespace nazg::offline
{
    class LayerColoursModule
    {
    public:
        // The module of the board with this UID and matrix, over what the file holds of it (a palette and table of
        // other sizes are made to fit; none: the firmware's defaults, every LED dark, switched off). Nullopt for a
        // board whose LED map the file does not carry and Nazg does not know, or whose matrix is not the map's.
        [[nodiscard]] static std::optional<LayerColoursModule> For(uint64_t uid, size_t layers, size_t rows,
                                                                   size_t columns,
                                                                   const std::optional<SavedLayerColours>& saved);

        // Answers a 0xB0 request in place, as the firmware does. True when it changed what is stored.
        bool Handle(std::vector<uint8_t>& data);

        // The colours and the map, as a file keeps them.
        [[nodiscard]] SavedLayerColours ToSaved() const;

    private:
        LayerColoursModule() = default;

        std::vector<std::array<uint8_t, 3>> m_Palette;
        std::vector<std::vector<uint8_t>>   m_Table;    // [layer][led]
        std::vector<std::vector<uint8_t>>   m_Matrix;   // [row][column]: the LED there, 0xFF none
        std::vector<uint8_t>                m_Flags;    // one per LED
        bool                                m_Enabled = false;
        size_t                              m_Rows = 0, m_Columns = 0;
    };
}
