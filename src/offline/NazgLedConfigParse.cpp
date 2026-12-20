// SPDX-License-Identifier: GPL-3.0-or-later
//
// ParseQmkLedConfig: the firmware's g_led_config, read from C source (NazgLedMapImport.h).

#include "NazgLedMapImport.h"

#include <cctype>
#include <exception>
#include <map>

namespace nazg::offline
{
    namespace
    {
        constexpr uint8_t c_NoLed = 0xFF;

        LedMapImport Fail(std::string why)
        {
            LedMapImport result;
            result.error = std::move(why);
            return result;
        }

        // QMK's LED_FLAG_* values (quantum/color.h), and NO_LED.
        const std::map<std::string, uint32_t>& Names()
        {
            static const std::map<std::string, uint32_t> names{
                { "LED_FLAG_NONE", 0x00 },      { "LED_FLAG_ALL", 0xFF },      { "LED_FLAG_MODIFIER", 0x01 },
                { "LED_FLAG_UNDERGLOW", 0x02 }, { "LED_FLAG_KEYLIGHT", 0x04 }, { "LED_FLAG_INDICATOR", 0x08 },
                { "NO_LED", 0xFF },
            };
            return names;
        }

        struct Node
        {
            bool              isGroup = false;
            uint32_t          value   = 0;   // a leaf
            std::vector<Node> kids;          // a group
        };

        bool IsWordChar(char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
        }

        // Words, numbers and the punctuation C source is made of, without comments and preprocessor lines.
        std::vector<std::string> Tokens(const std::string& source)
        {
            std::vector<std::string> tokens;
            size_t                   i         = 0;
            bool                     lineStart = true;
            while (i < source.size())
            {
                const char c = source[i];
                if (c == '\n')
                {
                    lineStart = true;
                    ++i;
                }
                else if (c == ' ' || c == '\t' || c == '\r')
                    ++i;
                else if (lineStart && c == '#')
                {
                    while (i < source.size() && source[i] != '\n')
                        ++i;
                }
                else if (c == '/' && i + 1 < source.size() && source[i + 1] == '/')
                {
                    while (i < source.size() && source[i] != '\n')
                        ++i;
                }
                else if (c == '/' && i + 1 < source.size() && source[i + 1] == '*')
                {
                    const size_t end = source.find("*/", i + 2);
                    i                = end == std::string::npos ? source.size() : end + 2;
                }
                else if (IsWordChar(c))
                {
                    lineStart = false;
                    size_t j  = i;
                    while (j < source.size() && IsWordChar(source[j]))
                        ++j;
                    tokens.push_back(source.substr(i, j - i));
                    i = j;
                }
                else
                {
                    lineStart = false;
                    tokens.push_back(std::string(1, c));
                    ++i;
                }
            }
            return tokens;
        }

        bool ValueOf(const std::string& token, uint32_t& out)
        {
            if (const auto found = Names().find(token); found != Names().end())
            {
                out = found->second;
                return true;
            }
            if (token.empty() || std::isdigit(static_cast<unsigned char>(token[0])) == 0)
                return false;
            try
            {
                out = static_cast<uint32_t>(std::stoul(token, nullptr, 0));
                return true;
            }
            catch (const std::exception&)
            {
                return false;
            }
        }

        // One group `{ ... }` from `i`, the opening brace there; its items are groups, or values joined with `|`.
        bool ParseGroup(const std::vector<std::string>& t, size_t& i, Node& node, std::string& why)
        {
            if (i >= t.size() || t[i] != "{")
            {
                why = "a { was expected";
                return false;
            }
            ++i;
            node.isGroup = true;
            while (i < t.size() && t[i] != "}")
            {
                if (t[i] == ",")
                {
                    ++i;
                    continue;
                }
                Node kid;
                if (t[i] == "{")
                {
                    if (!ParseGroup(t, i, kid, why))
                        return false;
                }
                else
                {
                    uint32_t total = 0;
                    for (bool more = true; more;)
                    {
                        uint32_t part = 0;
                        if (i >= t.size() || !ValueOf(t[i], part))
                        {
                            why = "\"" + (i < t.size() ? t[i] : std::string("the end of the text")) +
                                  "\" is not a number or an LED flag Nazg knows";
                            return false;
                        }
                        total |= part;
                        ++i;
                        more = i < t.size() && t[i] == "|";
                        if (more)
                            ++i;
                    }
                    kid.value = total;
                }
                node.kids.push_back(std::move(kid));
            }
            if (i >= t.size())
            {
                why = "a } is missing";
                return false;
            }
            ++i;   // the closing brace
            return true;
        }
    }

    LedMapImport ParseQmkLedConfig(const std::string& source, size_t rows, size_t columns)
    {
        const std::vector<std::string> t = Tokens(source);

        size_t at = 0;
        while (at < t.size() && t[at] != "g_led_config")
            ++at;
        while (at < t.size() && t[at] != "{")
            ++at;
        if (at >= t.size())
            return Fail("there is no g_led_config = { ... } in it -- paste the keyboard's LED config from its source");

        Node        config;
        std::string why;
        if (!ParseGroup(t, at, config, why))
            return Fail("g_led_config could not be read: " + why);
        if (config.kids.size() < 3 || !config.kids[0].isGroup || !config.kids[2].isGroup)
            return Fail("g_led_config should hold three lists: the matrix, the LEDs' positions and their flags");

        const Node& matrix = config.kids[0];
        const Node& flags  = config.kids[2];
        if (matrix.kids.size() != rows)
            return Fail("its matrix has " + std::to_string(matrix.kids.size()) + " rows, this keyboard's " +
                        std::to_string(rows) + " -- the paste is for another keyboard");

        LedMapImport result;
        for (const Node& flag : flags.kids)
            result.flags.push_back(static_cast<uint8_t>(flag.value & 0xFF));
        if (result.flags.empty() || result.flags.size() > 255)
            return Fail("its list of LED flags is empty, or longer than 255");

        result.matrix.assign(rows, std::vector<uint8_t>(columns, c_NoLed));
        std::vector<bool> used(result.flags.size(), false);
        for (size_t row = 0; row < rows; ++row)
        {
            const Node& cells = matrix.kids[row];
            if (!cells.isGroup || cells.kids.size() != columns)
                return Fail("matrix row " + std::to_string(row) + " has " + std::to_string(cells.kids.size()) +
                            " places, this keyboard's " + std::to_string(columns) + " -- the paste is for another keyboard");
            for (size_t column = 0; column < columns; ++column)
            {
                const Node& cell = cells.kids[column];
                if (cell.isGroup || cell.value == c_NoLed)
                    continue;
                if (cell.value >= result.flags.size())
                    return Fail("matrix position [" + std::to_string(row) + ", " + std::to_string(column) + "] names LED " +
                                std::to_string(cell.value) + ", but there are only " + std::to_string(result.flags.size()));
                if (used[cell.value])
                    return Fail("LED " + std::to_string(cell.value) + " is at two matrix positions");
                used[cell.value]           = true;
                result.matrix[row][column] = static_cast<uint8_t>(cell.value);
            }
        }
        return result;
    }
}
