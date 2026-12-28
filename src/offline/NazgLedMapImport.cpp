// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgLedMapImport.h"

#include <nlohmann/json.hpp>

namespace nazg::offline
{
    namespace
    {
        constexpr uint8_t c_NoLed        = 0xFF;
        constexpr uint8_t c_FlagUnderglow = 2;
        constexpr uint8_t c_FlagKey       = 4;

        LedMapImport Fail(std::string why)
        {
            LedMapImport result;
            result.error = std::move(why);
            return result;
        }
    }

    LedMapImport ParseQmkLedMap(const std::vector<uint8_t>& json, size_t rows, size_t columns)
    {
        using Json = nlohmann::json;

        Json document;
        try
        {
            document = Json::parse(json.begin(), json.end());
        }
        catch (const Json::exception&)
        {
            return Fail("it is not a JSON file");
        }

        if (!document.is_object() || !document.contains("rgb_matrix") || !document["rgb_matrix"].is_object() ||
            !document["rgb_matrix"].contains("layout") || !document["rgb_matrix"]["layout"].is_array())
            return Fail("it has no rgb_matrix.layout, the list of the keyboard's LEDs -- choose the keyboard's QMK info.json or keyboard.json that has it (for some boards inside a revision folder, such as rev1/)");

        const Json& layout = document["rgb_matrix"]["layout"];
        if (layout.empty())
            return Fail("its rgb_matrix.layout lists no LEDs");
        if (layout.size() > 255)
            return Fail("its rgb_matrix.layout lists more than 255 LEDs");

        LedMapImport result;
        result.matrix.assign(rows, std::vector<uint8_t>(columns, c_NoLed));

        for (size_t led = 0; led < layout.size(); ++led)
        {
            const Json& entry = layout[led];
            if (!entry.is_object())
                return Fail("LED " + std::to_string(led) + " in its rgb_matrix.layout is not an object");

            bool hasKey = false;
            if (entry.contains("matrix"))
            {
                const Json& position = entry["matrix"];
                if (!position.is_array() || position.size() != 2 || !position[0].is_number_unsigned() ||
                    !position[1].is_number_unsigned())
                    return Fail("LED " + std::to_string(led) + " has a matrix position that is not [row, column]");
                const size_t row    = position[0].get<size_t>();
                const size_t column = position[1].get<size_t>();
                if (row >= rows || column >= columns)
                    return Fail("LED " + std::to_string(led) + " sits at matrix position [" + std::to_string(row) + ", " +
                                std::to_string(column) + "], outside this keyboard's " + std::to_string(rows) + " x " +
                                std::to_string(columns) + " matrix -- the file is for another keyboard");
                if (result.matrix[row][column] != c_NoLed)
                    return Fail("two LEDs sit at matrix position [" + std::to_string(row) + ", " + std::to_string(column) + "]");
                result.matrix[row][column] = static_cast<uint8_t>(led);
                hasKey                     = true;
            }

            uint8_t flag = hasKey ? c_FlagKey : c_FlagUnderglow;
            if (entry.contains("flags") && entry["flags"].is_number_unsigned() && entry["flags"].get<size_t>() <= 255)
                flag = static_cast<uint8_t>(entry["flags"].get<size_t>());
            result.flags.push_back(flag);
        }
        return result;
    }
}
