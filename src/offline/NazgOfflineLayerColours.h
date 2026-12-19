// SPDX-License-Identifier: GPL-3.0-or-later
//
// OfflineLayerColours - the layer colours module of a firmware, as an offline board answers it
// (layer-colours.md): the same 0xB0 commands the firmware's layer_colours.c serves, over the file's own
// palette and table, so the Layer colours section works on a .vil with no keyboard.
//
// What a firmware knows and a file does not is the LED map -- which LED sits at which matrix position, and what
// each LED is. It is built in for the boards known (the Halcyon Elora rev2: splitkb's halcyon_overrides.c,
// `g_led_config`), found by the file's UID; any other board gets no module and so no section.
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
        // The module of the board with this UID, over what the file holds of it (a palette and table of other
        // sizes are made to fit; none: the firmware's defaults, every LED dark, switched off). Nullopt for a board
        // whose LED map is not known, or whose matrix is not the one the map is for.
        [[nodiscard]] static std::optional<LayerColoursModule> For(uint64_t uid, size_t layers, size_t rows,
                                                                   size_t columns,
                                                                   const std::optional<SavedLayerColours>& saved);

        // Answers a 0xB0 request in place, as the firmware does. True when it changed what is stored.
        bool Handle(std::vector<uint8_t>& data);

        [[nodiscard]] SavedLayerColours ToSaved() const;

    private:
        LayerColoursModule() = default;

        std::vector<std::array<uint8_t, 3>> m_Palette;
        std::vector<std::vector<uint8_t>>   m_Table;   // [layer][led]
        bool                                m_Enabled = false;
        size_t                              m_Rows = 0, m_Columns = 0;
    };
}
