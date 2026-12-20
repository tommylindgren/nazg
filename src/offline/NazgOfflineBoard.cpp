// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgOfflineBoard.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

#include "adapters/NazgXzStore.h"
#include "adapters/qmk/NazgQmkKeycodeCodec.h"
#include "adapters/via/NazgViaProtocol.h"
#include "adapters/vial/NazgVialLoader.h"
#include "adapters/vial/NazgVialProtocol.h"
#include "model/NazgKeyboard.h"

namespace nazg::offline
{
    namespace
    {
        constexpr size_t c_ReportSize = via::c_ReportSize;

        // Vial boards report VIA protocol 9, whatever their keycodes (via-vial-commands.md).
        constexpr uint16_t c_ViaProtocol = 9;

        // The most layers a VIA buffer addresses.
        constexpr size_t c_MaxLayers = 32;

        void PutLittleEndian32(std::vector<uint8_t>& data, size_t at, uint32_t value)
        {
            for (size_t byte = 0; byte < 4; ++byte)
                data[at + byte] = static_cast<uint8_t>(value >> (8 * byte));
        }

        void PutLittleEndian64(std::vector<uint8_t>& data, size_t at, uint64_t value)
        {
            for (size_t byte = 0; byte < 8; ++byte)
                data[at + byte] = static_cast<uint8_t>(value >> (8 * byte));
        }

        void PutBigEndian16(std::vector<uint8_t>& data, size_t at, uint16_t value)
        {
            data[at]     = static_cast<uint8_t>(value >> 8);
            data[at + 1] = static_cast<uint8_t>(value & 0xFF);
        }

        uint16_t ReadBigEndian16At(const std::vector<uint8_t>& data, size_t at)
        {
            return static_cast<uint16_t>((data[at] << 8) | data[at + 1]);
        }

        // What a board stores for a keycode the file names: the raw value; none the codec cannot place is the
        // file's own to keep, and is KC_NO here.
        uint16_t RawOf(const std::optional<Keycode>& keycode, qmk::KeycodeVersion version)
        {
            if (!keycode)
                return 0;
            return qmk::EncodeKeycode(*keycode, version).value_or(0);
        }
    }

    OfflineBoard::OfflineBoard(std::vector<uint8_t> definitionJson, SavedLayout file)
        : m_DefinitionJson(std::move(definitionJson)), m_File(std::move(file))
    {
        if (!m_File.uid)
            throw std::runtime_error("this file is from a VIA board: those cannot be opened without the keyboard yet");

        m_Definition = via::ParseDefinition(m_DefinitionJson);   // throws on a definition that is not one
        m_VialProtocol = m_File.vialProtocol >= 0 ? static_cast<uint32_t>(m_File.vialProtocol) : 6;
        m_Uid          = *m_File.uid;
        m_Version      = vial::KeycodeVersionFor(m_VialProtocol);

        if (m_File.keymap.empty())
            throw std::runtime_error("the file holds no keymap");
        m_Layers  = m_File.keymap.size();
        m_Rows    = m_Definition.matrixRows;
        m_Columns = m_Definition.matrixColumns;
        if (m_Layers > c_MaxLayers)
            throw std::runtime_error("the file has " + std::to_string(m_Layers) + " layers: a board holds at most " +
                                     std::to_string(c_MaxLayers));
        if (m_File.Rows() != m_Rows || m_File.Columns() != m_Columns)
            throw std::runtime_error("the file's keymap has " + std::to_string(m_File.Rows()) + " × " +
                                     std::to_string(m_File.Columns()) + " cells, this keyboard's definition " +
                                     std::to_string(m_Rows) + " × " + std::to_string(m_Columns) +
                                     ": it is another keyboard's");

        m_Raw.assign(m_Layers * m_Rows * m_Columns, 0);
        for (size_t layer = 0; layer < m_Layers; ++layer)
            for (size_t row = 0; row < m_File.keymap[layer].size() && row < m_Rows; ++row)
                for (size_t column = 0; column < m_File.keymap[layer][row].size() && column < m_Columns; ++column)
                    Cell(layer, row, column) = RawOf(m_File.keymap[layer][row][column], m_Version);
        m_RawFirst = m_Raw;

        // The knobs the definition draws, a pair of turns each, on every layer.
        m_Knobs = KnobCount(m_Definition);
        m_KnobRaw.assign(m_Layers, std::vector<std::array<uint16_t, 2>>(m_Knobs, std::array<uint16_t, 2>{ 0, 0 }));
        for (size_t layer = 0; layer < m_Layers && layer < m_File.knobs.size(); ++layer)
            for (size_t knob = 0; knob < m_Knobs && knob < m_File.knobs[layer].size(); ++knob)
            {
                m_KnobRaw[layer][knob][0] = RawOf(m_File.knobs[layer][knob].counterClockwise, m_Version);
                m_KnobRaw[layer][knob][1] = RawOf(m_File.knobs[layer][knob].clockwise, m_Version);
            }
        m_KnobRawFirst = m_KnobRaw;

        m_HasLayouts          = !m_Definition.layoutLabels.empty();
        m_Colours = LayerColoursModule::For(m_Uid, m_Layers, m_Rows, m_Columns, m_File.layerColours);
        m_LayoutOptions       = m_File.layoutOptions.value_or(0);
        m_LayoutOptionsFirst  = m_LayoutOptions;
        m_DefinitionStored    = StoreXz(m_DefinitionJson);
    }

    uint16_t& OfflineBoard::Cell(size_t layer, size_t row, size_t column)
    {
        return m_Raw[(layer * m_Rows + row) * m_Columns + column];
    }

    SavedLayout OfflineBoard::ToSavedLayout() const
    {
        SavedLayout out = m_File;
        out.definitionJson = m_DefinitionJson;   // a file saved from here holds the keyboard's definition

        // Only what changed is written back, so a value Nazg could not read -- left as the file had it -- stays.
        for (size_t layer = 0; layer < m_Layers; ++layer)
        {
            out.keymap[layer].resize(m_Rows);
            for (size_t row = 0; row < m_Rows; ++row)
            {
                out.keymap[layer][row].resize(m_Columns);
                for (size_t column = 0; column < m_Columns; ++column)
                {
                    const size_t index = (layer * m_Rows + row) * m_Columns + column;
                    if (m_Raw[index] != m_RawFirst[index])
                        out.keymap[layer][row][column] = qmk::DecodeKeycode(m_Raw[index], m_Version);
                }
            }
        }

        if (m_Knobs > 0)
        {
            out.knobs.resize(m_Layers);
            for (size_t layer = 0; layer < m_Layers; ++layer)
            {
                out.knobs[layer].resize(m_Knobs);
                for (size_t knob = 0; knob < m_Knobs; ++knob)
                {
                    if (m_KnobRaw[layer][knob][0] != m_KnobRawFirst[layer][knob][0])
                        out.knobs[layer][knob].counterClockwise = qmk::DecodeKeycode(m_KnobRaw[layer][knob][0], m_Version);
                    if (m_KnobRaw[layer][knob][1] != m_KnobRawFirst[layer][knob][1])
                        out.knobs[layer][knob].clockwise = qmk::DecodeKeycode(m_KnobRaw[layer][knob][1], m_Version);
                }
            }
        }

        if (m_HasLayouts && m_LayoutOptions != m_LayoutOptionsFirst)
            out.layoutOptions = m_LayoutOptions;
        // The colours as the module holds them once edited -- or when the file's are not whole: a map imported into a
        // file that had none is only a map, and a file wants a palette and a table beside it.
        const bool incomplete = !m_File.layerColours || m_File.layerColours->palette.empty() || m_File.layerColours->table.empty();
        if (m_Colours && (m_ColoursEdited || incomplete))
            out.layerColours = m_Colours->ToSaved();
        return out;
    }

    // ------------------------------------------------------------------------------------------------------
    // The commands. A reply is the request's buffer, overwritten -- VIA keeps the command id and what it addressed,
    // Vial writes from the first byte -- and a command not served is answered as firmware without it does.

    std::vector<uint8_t> OfflineBoard::Handle(const std::vector<uint8_t>& report)
    {
        std::vector<uint8_t> data = report;
        data.resize(c_ReportSize, 0);

        // The layer colours module, where the board has one: its own id, answered whole.
        if (data[0] == 0xB0 && m_Colours)
        {
            if (m_Colours->Handle(data))
            {
                m_ColoursEdited = true;
                m_Modified      = true;
            }
            return data;
        }

        switch (static_cast<via::Command>(data[0]))
        {
        case via::Command::GetProtocolVersion:
            PutBigEndian16(data, 1, c_ViaProtocol);
            break;

        case via::Command::GetKeyboardValue:
            if (static_cast<via::KeyboardValue>(data[1]) == via::KeyboardValue::LayoutOptions && m_HasLayouts)
            {
                data[2] = static_cast<uint8_t>(m_LayoutOptions >> 24);
                data[3] = static_cast<uint8_t>(m_LayoutOptions >> 16);
                data[4] = static_cast<uint8_t>(m_LayoutOptions >> 8);
                data[5] = static_cast<uint8_t>(m_LayoutOptions);
            }
            else
                data[0] = static_cast<uint8_t>(via::Command::Unhandled);
            break;

        case via::Command::SetKeyboardValue:
            if (static_cast<via::KeyboardValue>(data[1]) == via::KeyboardValue::LayoutOptions && m_HasLayouts)
            {
                const uint32_t options = (static_cast<uint32_t>(data[2]) << 24) | (static_cast<uint32_t>(data[3]) << 16) |
                                         (static_cast<uint32_t>(data[4]) << 8) | data[5];
                if (options != m_LayoutOptions)
                {
                    m_LayoutOptions = options;
                    m_Modified      = true;
                }
            }
            else
                data[0] = static_cast<uint8_t>(via::Command::Unhandled);
            break;

        case via::Command::DynamicKeymapGetKeycode:
        {
            const size_t layer = data[1], row = data[2], column = data[3];
            const bool   inside = layer < m_Layers && row < m_Rows && column < m_Columns;
            PutBigEndian16(data, 4, inside ? Cell(layer, row, column) : 0);
            break;
        }

        case via::Command::DynamicKeymapSetKeycode:
        {
            const size_t layer = data[1], row = data[2], column = data[3];
            if (layer < m_Layers && row < m_Rows && column < m_Columns)
            {
                const uint16_t keycode = ReadBigEndian16At(data, 4);
                if (Cell(layer, row, column) != keycode)
                {
                    Cell(layer, row, column) = keycode;
                    m_Modified               = true;
                }
            }
            break;
        }

        case via::Command::MacroGetCount:
            data[1] = 0;   // the macros are not served yet: no section is offered
            break;

        case via::Command::DynamicKeymapGetLayerCount:
            data[1] = static_cast<uint8_t>(m_Layers);
            break;

        case via::Command::DynamicKeymapGetBuffer:
        {
            // [offset high][offset low][size], the bytes from [4]: the keymap as VIA lays it out, two bytes a key.
            const size_t offset = (static_cast<size_t>(data[1]) << 8) | data[2];
            const size_t size   = std::min<size_t>(data[3], via::c_BufferChunk);
            for (size_t index = 0; index < size; ++index)
            {
                const size_t byte = offset + index, cell = byte / 2;
                data[4 + index]   = byte / 2 < CellCount() ? static_cast<uint8_t>((byte % 2 == 0) ? (m_Raw[cell] >> 8) : (m_Raw[cell] & 0xFF)) : 0;
            }
            break;
        }

        case via::Command::DynamicKeymapSetBuffer:
        {
            const size_t offset = (static_cast<size_t>(data[1]) << 8) | data[2];
            const size_t size   = std::min<size_t>(data[3], via::c_BufferChunk);
            for (size_t index = 0; index < size; ++index)
            {
                const size_t byte = offset + index, cell = byte / 2;
                if (cell >= CellCount())
                    continue;
                const uint16_t before = m_Raw[cell];
                m_Raw[cell] = (byte % 2 == 0) ? static_cast<uint16_t>((data[4 + index] << 8) | (m_Raw[cell] & 0xFF))
                                              : static_cast<uint16_t>((m_Raw[cell] & 0xFF00) | data[4 + index]);
                if (m_Raw[cell] != before)
                    m_Modified = true;
            }
            break;
        }

        case via::Command::VialPrefix:
            HandleVial(data);
            break;

        default:
            // What QMK does for an id nobody handles: its marker in the first byte, the rest as sent.
            data[0] = static_cast<uint8_t>(via::Command::Unhandled);
            break;
        }

        return data;
    }

    void OfflineBoard::HandleVial(std::vector<uint8_t>& data)
    {
        const std::vector<uint8_t> sent = data;
        const auto                 command = static_cast<vial::Command>(sent[1]);
        const auto                 clear   = [&] { std::fill(data.begin(), data.end(), uint8_t{ 0 }); };

        switch (command)
        {
        case vial::Command::GetKeyboardId:
            clear();
            PutLittleEndian32(data, 0, m_VialProtocol);
            PutLittleEndian64(data, 4, m_Uid);
            data[12] = 0;   // no VialRGB
            break;

        case vial::Command::GetSize:
            clear();
            PutLittleEndian32(data, 0, static_cast<uint32_t>(m_DefinitionStored.size()));
            break;

        case vial::Command::GetDefinition:
        {
            const size_t page = static_cast<size_t>(sent[2]) | (static_cast<size_t>(sent[3]) << 8);
            clear();
            for (size_t index = 0; index < c_ReportSize; ++index)
                if (const size_t at = page * c_ReportSize + index; at < m_DefinitionStored.size())
                    data[index] = m_DefinitionStored[at];
            break;
        }

        case vial::Command::GetEncoder:
        {
            const size_t layer = sent[2], knob = sent[3];
            clear();
            if (layer < m_Layers && knob < m_Knobs)
            {
                PutBigEndian16(data, 0, m_KnobRaw[layer][knob][0]);   // counter-clockwise first, as Vial sends them
                PutBigEndian16(data, 2, m_KnobRaw[layer][knob][1]);
            }
            break;
        }

        case vial::Command::SetEncoder:
        {
            const size_t layer = sent[2], knob = sent[3], clockwise = sent[4] ? 1 : 0;
            if (layer < m_Layers && knob < m_Knobs)
            {
                const uint16_t keycode = ReadBigEndian16At(sent, 5);
                if (m_KnobRaw[layer][knob][clockwise] != keycode)
                {
                    m_KnobRaw[layer][knob][clockwise] = keycode;
                    m_Modified                        = true;
                }
            }
            break;   // Vial answers a set with the request, as sent
        }

        case vial::Command::GetUnlockStatus:
            // Always unlocked, with no keys to unlock with: what a board built insecure says.
            clear();
            data[0] = 1;
            std::fill(data.begin() + 2, data.end(), uint8_t{ 0xFF });
            break;

        case vial::Command::QmkSettingsQuery:
            std::fill(data.begin(), data.end(), uint8_t{ 0xFF });   // no settings: the list ends at once
            break;

        case vial::Command::DynamicEntryOp:
            clear();
            if (sent[2] != static_cast<uint8_t>(vial::DynamicEntry::GetNumberOfEntries))
                data[0] = 1;   // no tap dance, combo, override or alt repeat key to get or set
            break;

        default:
            break;   // unlock, lock, settings: the request is echoed, as a firmware without them does
        }
    }
}
