// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgOfflineLayerColours.h"

#include <algorithm>
#include <cstring>

namespace nazg::offline
{
    namespace
    {
        constexpr uint8_t c_CommandId = 0xB0;
        constexpr uint8_t c_Format    = 1;
        constexpr uint8_t c_Unhandled = 0xFF;
        constexpr uint8_t c_Ok        = 0;
        constexpr uint8_t c_BadArgs   = 1;
        constexpr uint8_t c_NoLed     = 0xFF;

        constexpr size_t c_PaletteSize = 16;
        constexpr size_t c_OffSlot     = 14;   // LC_OFF_SLOT: the default palette's black, where every LED starts
        constexpr size_t c_MaxPalette  = 8;
        constexpr size_t c_MaxTable    = 24;

        // The Halcyon Elora rev2's UID, 91 C0 72 B1 EA 3F F0 BA as the wire carries it (a Vial UID is the
        // little-endian number), and its matrix: 12 rows of 7.
        constexpr uint64_t c_EloraUid     = 0xBAF03FEAB172C091ull;
        constexpr size_t   c_EloraRows    = 12;
        constexpr size_t   c_EloraColumns = 7;
        constexpr size_t   c_EloraLeds    = 74;

        // splitkb's halcyon_overrides.c, `g_led_config`: matrix position -> LED, and each LED's flag
        // (2 underglow, 4 key).
        constexpr uint8_t c_EloraMatrix[c_EloraRows][c_EloraColumns] = {
            { c_NoLed, 31, 32, 33, 34, 35, 36 },
            { c_NoLed, 25, 26, 27, 28, 29, 30 },
            { c_NoLed, 19, 20, 21, 22, 23, 24 },
            { 11, 13, 14, 15, 16, 17, 18 },
            { 6, 8, 9, 12, 10, 7, c_NoLed },
            { c_NoLed, c_NoLed, c_NoLed, c_NoLed, c_NoLed, c_NoLed, c_NoLed },
            { c_NoLed, 68, 69, 70, 71, 72, 73 },
            { c_NoLed, 62, 63, 64, 65, 66, 67 },
            { c_NoLed, 56, 57, 58, 59, 60, 61 },
            { 48, 50, 51, 52, 53, 54, 55 },
            { 43, 45, 46, 49, 47, 44, c_NoLed },
            { c_NoLed, c_NoLed, c_NoLed, c_NoLed, c_NoLed, c_NoLed, c_NoLed },
        };

        uint8_t EloraFlag(size_t led)
        {
            return (led < 6 || (led >= 37 && led < 43)) ? 2 : 4;
        }

        // layer_colours.c's lc_default_palette.
        constexpr uint8_t c_DefaultPalette[c_PaletteSize][3] = {
            { 21, 255, 255 }, { 85, 255, 255 }, { 0, 0, 255 },    { 38, 255, 255 },  { 128, 200, 255 }, { 170, 255, 255 },
            { 213, 255, 255 }, { 150, 150, 255 }, { 190, 255, 255 }, { 200, 60, 255 }, { 205, 150, 255 }, { 0, 255, 255 },
            { 28, 255, 230 }, { 160, 120, 255 }, { 0, 0, 0 },       { 0, 0, 0 },
        };
    }

    std::optional<LayerColoursModule> LayerColoursModule::For(uint64_t uid, size_t layers, size_t rows, size_t columns,
                                                              const std::optional<SavedLayerColours>& saved)
    {
        if (layers == 0 || layers > 255)
            return std::nullopt;

        LayerColoursModule module;
        module.m_Rows    = rows;
        module.m_Columns = columns;

        // The map: the file's own when it has one that fits this matrix, else a board Nazg knows.
        const bool fileMap = saved && !saved->ledMatrix.empty() && !saved->ledFlags.empty() &&
                             saved->ledMatrix.size() == rows &&
                             std::all_of(saved->ledMatrix.begin(), saved->ledMatrix.end(),
                                         [&](const std::vector<uint8_t>& row) { return row.size() == columns; });
        if (fileMap)
        {
            module.m_Matrix = saved->ledMatrix;
            module.m_Flags  = saved->ledFlags;
        }
        else if (uid == c_EloraUid && rows == c_EloraRows && columns == c_EloraColumns)
        {
            module.m_Matrix.assign(rows, std::vector<uint8_t>(columns, c_NoLed));
            for (size_t row = 0; row < rows; ++row)
                for (size_t column = 0; column < columns; ++column)
                    module.m_Matrix[row][column] = c_EloraMatrix[row][column];
            for (size_t led = 0; led < c_EloraLeds; ++led)
                module.m_Flags.push_back(EloraFlag(led));
        }
        else
            return std::nullopt;

        const size_t leds = module.m_Flags.size();
        if (leds == 0 || leds > 255)
            return std::nullopt;

        module.m_Palette.resize(c_PaletteSize);
        for (size_t entry = 0; entry < c_PaletteSize; ++entry)
            for (size_t part = 0; part < 3; ++part)
                module.m_Palette[entry][part] = c_DefaultPalette[entry][part];
        module.m_Table.assign(layers, std::vector<uint8_t>(leds, static_cast<uint8_t>(c_OffSlot)));

        if (saved)
        {
            for (size_t entry = 0; entry < c_PaletteSize && entry < saved->palette.size(); ++entry)
                module.m_Palette[entry] = saved->palette[entry];
            for (size_t layer = 0; layer < layers && layer < saved->table.size(); ++layer)
                for (size_t led = 0; led < leds && led < saved->table[layer].size(); ++led)
                    module.m_Table[layer][led] = saved->table[layer][led] & 0x0F;
            module.m_Enabled = saved->enabled.value_or(false);
        }
        return module;
    }

    SavedLayerColours LayerColoursModule::ToSaved() const
    {
        SavedLayerColours out;
        out.palette = m_Palette;
        out.table   = m_Table;
        out.enabled = m_Enabled;
        out.ledMatrix = m_Matrix;
        out.ledFlags  = m_Flags;
        return out;
    }

    bool LayerColoursModule::Handle(std::vector<uint8_t>& data)
    {
        const std::vector<uint8_t> request = data;
        std::fill(data.begin() + 2, data.end(), uint8_t{ 0 });
        data[0] = c_CommandId;
        data[1] = request[1];
        data[2] = c_Ok;

        bool changed = false;
        switch (request[1])
        {
        case 0x00:   // Info
            data[3] = c_Format;
            data[4] = static_cast<uint8_t>(m_Table.size());
            data[5] = static_cast<uint8_t>(m_Flags.size());
            data[6] = static_cast<uint8_t>(c_PaletteSize);
            data[7] = m_Enabled ? 1 : 0;
            data[8] = static_cast<uint8_t>(m_Rows);
            data[9] = static_cast<uint8_t>(m_Columns);
            break;

        case 0x01:   // Read palette: [start][count]
        {
            const size_t start = request[2], count = request[3];
            if (count == 0 || count > c_MaxPalette || start + count > c_PaletteSize)
            {
                data[2] = c_BadArgs;
                break;
            }
            data[3] = request[2];
            data[4] = request[3];
            for (size_t i = 0; i < count; ++i)
                std::copy(m_Palette[start + i].begin(), m_Palette[start + i].end(), data.begin() + 5 + 3 * i);
            break;
        }

        case 0x02:   // Write palette: [start][count][H S V ...]
        {
            const size_t start = request[2], count = request[3];
            if (count == 0 || count > c_MaxPalette || start + count > c_PaletteSize)
            {
                data[2] = c_BadArgs;
                break;
            }
            for (size_t i = 0; i < count; ++i)
            {
                const std::array<uint8_t, 3> entry{ request[4 + 3 * i], request[5 + 3 * i], request[6 + 3 * i] };
                if (m_Palette[start + i] != entry)
                {
                    m_Palette[start + i] = entry;
                    changed              = true;
                }
            }
            data[3] = request[2];
            data[4] = request[3];
            break;
        }

        case 0x03:   // Read table: [layer][first][count]
        {
            const size_t layer = request[2], first = request[3], count = request[4];
            if (layer >= m_Table.size() || count == 0 || count > c_MaxTable || first + count > m_Flags.size())
            {
                data[2] = c_BadArgs;
                break;
            }
            data[3] = request[2];
            data[4] = request[3];
            data[5] = request[4];
            std::copy_n(m_Table[layer].begin() + first, count, data.begin() + 6);
            break;
        }

        case 0x04:   // Write table: [layer][first][count][index ...]
        {
            const size_t layer = request[2], first = request[3], count = request[4];
            if (layer >= m_Table.size() || count == 0 || count > c_MaxTable || first + count > m_Flags.size())
            {
                data[2] = c_BadArgs;
                break;
            }
            for (size_t i = 0; i < count; ++i)
            {
                const uint8_t index = request[5 + i] & 0x0F;   // the firmware keeps four bits a LED
                if (m_Table[layer][first + i] != index)
                {
                    m_Table[layer][first + i] = index;
                    changed                   = true;
                }
            }
            data[3] = request[2];
            data[4] = request[3];
            data[5] = request[4];
            break;
        }

        case 0x05:   // Enable: [0 or 1]
            if (request[2] > 1)
            {
                data[2] = c_BadArgs;
                break;
            }
            changed   = m_Enabled != (request[2] == 1);
            m_Enabled = request[2] == 1;
            data[3]   = m_Enabled ? 1 : 0;
            break;

        case 0x06:   // Read map: [row] -> [row][columns][LED per column]
        {
            const size_t row = request[2];
            if (row >= m_Rows)
            {
                data[2] = c_BadArgs;
                break;
            }
            data[3] = request[2];
            data[4] = static_cast<uint8_t>(m_Columns);
            for (size_t column = 0; column < m_Columns; ++column)
                data[5 + column] = m_Matrix[row][column];
            break;
        }

        case 0x07:   // Read flags: [first][count]
        {
            const size_t first = request[2], count = request[3];
            if (count == 0 || count > c_MaxTable || first + count > m_Flags.size())
            {
                data[2] = c_BadArgs;
                break;
            }
            data[3] = request[2];
            data[4] = request[3];
            for (size_t i = 0; i < count; ++i)
                data[5 + i] = m_Flags[first + i];
            break;
        }

        default:
            data[0] = c_Unhandled;
            break;
        }
        return changed;
    }
}
