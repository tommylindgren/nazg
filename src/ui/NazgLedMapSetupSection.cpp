// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgLedMapSetupSection.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "imgui.h"

#include "offline/NazgLedMapImport.h"
#include "ui/NazgBoardDescription.h"
#include "ui/NazgSlotParts.h"
#include "ui/NazgTheme.h"

namespace nazg
{
    namespace
    {
        // A key that holds an LED while they are pointed out: the blue the LED numbers stand on.
        constexpr uint32_t c_PlacedBlue = 0x2f7fe0;

        // Two keys are on one row when their tops are this near, in key units.
        constexpr float c_SameRow = 0.6f;
    }

    LedMapSetupSection::LedMapSetupSection(Keyboard& keyboard, const LegendSettings& legends)
        : m_Keyboard(keyboard), m_Legends(legends), m_Rows(keyboard.keymap.Rows()), m_Columns(keyboard.keymap.Columns())
    {
    }

    std::optional<Section::LedMapAction> LedMapSetupSection::TakeLedMapAction()
    {
        std::optional<LedMapAction> action = std::move(m_Action);
        m_Action.reset();
        return action;
    }

    void LedMapSetupSection::Apply(offline::LedMapImport map)
    {
        LedMapAction action;
        action.kind = LedMapAction::Kind::Apply;
        action.map  = std::move(map);
        m_Action    = std::move(action);
    }

    // ------------------------------------------------------------------------------------------
    // The board.

    void LedMapSetupSection::DescribeBoard(BoardDescription& board)
    {
        DescribeLegends(board, m_Keyboard, 0, m_Legends);

        m_KeyCell.assign(board.keys.size(), std::nullopt);
        m_Keys.clear();

        // The LED each cell holds, while they are pointed out.
        std::vector<int> ledAtCell(m_Rows * m_Columns, -1);
        for (size_t led = 0; led < m_Place.size(); ++led)
            if (m_Place[led] >= 0 && static_cast<size_t>(m_Place[led]) < ledAtCell.size())
                ledAtCell[static_cast<size_t>(m_Place[led])] = static_cast<int>(led);

        const bool pointing = m_Mode == Mode::ByHand || m_Mode == Mode::Review;
        std::set<int> seen;
        for (size_t index = 0; index < board.keys.size(); ++index)
        {
            BoardKey& key = board.keys[index];
            if (key.geometry.decal || key.geometry.encoderIndex >= 0 || key.geometry.row >= m_Rows || key.geometry.column >= m_Columns)
                continue;
            const int cell = static_cast<int>(key.geometry.row * m_Columns + key.geometry.column);
            m_KeyCell[index] = cell;
            if (seen.insert(cell).second)
                m_Keys.push_back({ cell, key.geometry.x, key.geometry.y });
        }

        if (!pointing)
            return;

        const std::optional<int> guess = m_Mode == Mode::ByHand && m_GuessOn ? Guess() : std::nullopt;
        for (size_t index = 0; index < board.keys.size(); ++index)
        {
            BoardKey& key = board.keys[index];
            if (!m_KeyCell[index])
                continue;
            const int cell = *m_KeyCell[index];

            key.keepLegends = true;   // what a key does is not the question here
            if (ledAtCell[static_cast<size_t>(cell)] >= 0)
            {
                key[LegendSlot::MiddleCentre].text = std::to_string(ledAtCell[static_cast<size_t>(cell)]);
                key.fill                           = KeyFill::Tint;
                key.tint                           = c_PlacedBlue;
                key.keepFace                       = true;
            }
            else if (m_Mode == Mode::Review)
                key.hatched = true;   // a key with no LED: it cannot be painted
            if (guess && *guess == cell)
                key.marks |= Mark::Highlighted;
        }
    }

    void LedMapSetupSection::OnBoardEvents(const BoardDescription& /*board*/, const BoardEvents& events)
    {
        if (m_Mode != Mode::ByHand || !events.clickedKey || *events.clickedKey >= m_KeyCell.size() ||
            !m_KeyCell[*events.clickedKey])
            return;
        const int cell = *m_KeyCell[*events.clickedKey];

        // A key that holds an LED already: it is picked up, to be placed again.
        for (size_t led = 0; led < m_Place.size(); ++led)
            if (m_Place[led] == cell)
            {
                Place(led, c_Unplaced);
                return;
            }
        if (m_Cursor < m_Place.size())
            Place(m_Cursor, cell);
    }

    // ------------------------------------------------------------------------------------------
    // Pointing them out.

    void LedMapSetupSection::Place(size_t led, int cell, bool remember)
    {
        if (led >= m_Place.size())
            return;
        if (remember)
            m_History.push_back({ led, m_Place[led] });
        m_Place[led] = cell;
        Advance();
    }

    // The next LED to place: the first still unplaced. None left, and the map is ready to check.
    void LedMapSetupSection::Advance()
    {
        m_Cursor = m_Place.size();
        for (size_t led = 0; led < m_Place.size(); ++led)
            if (m_Place[led] == c_Unplaced)
            {
                m_Cursor = led;
                break;
            }
        m_Mode = m_Cursor >= m_Place.size() ? Mode::Review : Mode::ByHand;
    }

    void LedMapSetupSection::Undo()
    {
        if (m_History.empty())
            return;
        const Step step = m_History.back();
        m_History.pop_back();
        m_Place[step.led] = step.before;
        m_Cursor          = step.led;
        m_Mode            = Mode::ByHand;
    }

    // Where the next LED most likely sits: along the row of the last one placed, the next key to its right; at
    // the end of a row, the first key of the next one. Only a guess, shown dashed.
    std::optional<int> LedMapSetupSection::Guess() const
    {
        std::set<int> taken;
        for (int cell : m_Place)
            if (cell >= 0)
                taken.insert(cell);

        std::optional<KeyAt> last;
        for (auto step = m_History.rbegin(); step != m_History.rend() && !last; ++step)
            if (m_Place[step->led] >= 0)
                for (const KeyAt& key : m_Keys)
                    if (key.cell == m_Place[step->led])
                    {
                        last = key;
                        break;
                    }

        const KeyAt* best = nullptr;
        for (const KeyAt& key : m_Keys)
        {
            if (taken.count(key.cell) != 0)
                continue;
            if (last && std::fabs(key.y - last->y) < c_SameRow && key.x > last->x)
            {
                if (best == nullptr || key.x < best->x)
                    best = &key;
            }
        }
        if (best != nullptr)
            return best->cell;

        // The first key of the next row: the highest below, else the highest of all, then the leftmost.
        for (const KeyAt& key : m_Keys)
        {
            if (taken.count(key.cell) != 0 || (last && key.y <= last->y + c_SameRow))
                continue;
            if (best == nullptr || key.y < best->y - c_SameRow || (std::fabs(key.y - best->y) < c_SameRow && key.x < best->x))
                best = &key;
        }
        if (best == nullptr)
            for (const KeyAt& key : m_Keys)
                if (taken.count(key.cell) == 0 && (best == nullptr || key.y < best->y - c_SameRow ||
                                                   (std::fabs(key.y - best->y) < c_SameRow && key.x < best->x)))
                    best = &key;
        return best != nullptr ? std::optional<int>(best->cell) : std::nullopt;
    }

    offline::LedMapImport LedMapSetupSection::MapOfHand() const
    {
        offline::LedMapImport map;
        map.matrix.assign(m_Rows, std::vector<uint8_t>(m_Columns, 0xFF));
        for (size_t led = 0; led < m_Place.size(); ++led)
        {
            const int cell = m_Place[led];
            if (cell >= 0)
            {
                map.matrix[static_cast<size_t>(cell) / m_Columns][static_cast<size_t>(cell) % m_Columns] = static_cast<uint8_t>(led);
                map.flags.push_back(4);   // under a key
            }
            else
                map.flags.push_back(cell == c_NoKey ? 2 : 0);   // underglow, or left out
        }
        return map;
    }

    // ------------------------------------------------------------------------------------------
    // The panel.

    void LedMapSetupSection::DrawPanel()
    {
        ImGui::AlignTextToFramePadding();
        PushHeaderFont();
        ImGui::TextUnformatted("Layer colours");
        ImGui::PopFont();
        ImGui::SameLine();
        ColouredText(PanelColour::Muted, "a colour for every key, on every layer");
        if (!m_Message.empty())
        {
            ImGui::SameLine();
            ColouredText(PanelColour::Warning, "%s", m_Message.c_str());
        }
        ImGui::Separator();

        switch (m_Mode)
        {
        case Mode::Choose:    DrawChoose(); break;
        case Mode::Paste:     DrawPaste(); break;
        case Mode::HandSetup: DrawHandSetup(); break;
        case Mode::ByHand:    DrawByHand(); break;
        case Mode::Review:    DrawReview(); break;
        }
    }

    void LedMapSetupSection::DrawChoose()
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted("This file does not say which LED sits under which key, so there is nothing to paint yet. "
                               "Tell Nazg once: the map is saved in the file, and the colours can be painted from then on.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();

        const float gap   = ImGui::GetStyle().ItemSpacing.x * 2.0f;
        const float width = (ImGui::GetContentRegionAvail().x - 2.0f * gap) / 3.0f;
        const float high  = ImGui::GetTextLineHeightWithSpacing() * 8.0f;

        const auto card = [&](const char* id, const char* title, const char* what, const char* needs, const char* button) -> bool
        {
            bool pressed = false;
            ImGui::BeginChild(id, ImVec2(width, high), ImGuiChildFlags_Borders);
            PushHeaderFont();
            ImGui::TextUnformatted(title);
            ImGui::PopFont();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(what);
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
            pressed = ImGui::Button(button);
            ImGui::Spacing();
            ImGui::PushTextWrapPos(0.0f);
            ColouredText(PanelColour::Muted, "%s", needs);
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            return pressed;
        };

        if (card("info", "From info.json or keyboard.json",
                 "Choose the keyboard's QMK info.json or keyboard.json -- the one that has rgb_matrix.layout, which lists every LED "
                 "and the key it sits under.",
                 "Needs the file: it is in QMK's source for the keyboard, in a revision folder (rev1/) for some.", "Choose the file..."))
        {
            LedMapAction action;
            action.kind = LedMapAction::Kind::ChooseFile;
            m_Action    = std::move(action);
        }
        ImGui::SameLine(0.0f, gap);
        if (card("paste", "Paste the LED config", "Paste g_led_config from the keyboard's firmware source: the table of which LED sits at each matrix position.",
                 "Needs the firmware source, or someone's copy of it.", "Paste..."))
        {
            m_Mode = Mode::Paste;
            m_Pasted.reset();
        }
        ImGui::SameLine(0.0f, gap);
        if (card("hand", "Point them out by hand", "Nazg asks for LED 0, LED 1 and so on, and you click the key each one sits under.",
                 "Needs you to know the LED order: from the firmware, or from the board itself.", "Start..."))
        {
            m_Mode  = Mode::HandSetup;
            m_Total = static_cast<int>(m_Keys.size());
        }
    }

    void LedMapSetupSection::DrawPaste()
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted("Paste the keyboard's g_led_config (the whole `led_config_t g_led_config = { ... };`, comments and all).");
        ImGui::PopTextWrapPos();
        if (ImGui::InputTextMultiline("##paste", m_Paste.data(), m_Paste.size(), ImVec2(-1.0f, ImGui::GetTextLineHeight() * 9.0f)))
            m_Pasted.reset();

        if (ImGui::Button("Read it"))
            m_Pasted = offline::ParseQmkLedConfig(m_Paste.data(), m_Rows, m_Columns);
        ImGui::SameLine();
        ImGui::BeginDisabled(!m_Pasted || !m_Pasted->IsOk());
        if (ImGui::Button("Use this map") && m_Pasted)
            Apply(*m_Pasted);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Back"))
            m_Mode = Mode::Choose;

        if (m_Pasted)
        {
            ImGui::Spacing();
            ImGui::PushTextWrapPos(0.0f);
            if (!m_Pasted->IsOk())
                ColouredText(PanelColour::Warning, "Not usable: %s", m_Pasted->error.c_str());
            else
            {
                size_t keys = 0, glow = 0;
                for (uint8_t flag : m_Pasted->flags)
                    (flag == 2 ? glow : keys) += 1;
                ColouredText(PanelColour::Success, "Read: %zu LEDs -- %zu on keys or other, %zu underglow. Use this map puts it in the file.",
                             m_Pasted->flags.size(), keys, glow);
            }
            ImGui::PopTextWrapPos();
        }
    }

    void LedMapSetupSection::DrawHandSetup()
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted("Nazg will name one LED at a time, from 0, and you click the key it sits under -- or say it sits under none "
                               "(underglow). How many LEDs does the keyboard have? It is in the firmware: RGB_MATRIX_LED_COUNT.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::SetNextItemWidth(ImGui::GetFrameHeight() * 6.0f);
        ImGui::InputInt("LEDs on the keyboard", &m_Total);
        m_Total = std::clamp(m_Total, 1, 255);
        ImGui::SameLine();
        ColouredText(PanelColour::Muted, "keys on the board: %zu%s", m_Keys.size(),
                     m_Total > static_cast<int>(m_Keys.size()) ? "" : " -- every LED a key");
        if (m_Total > static_cast<int>(m_Keys.size()))
        {
            ImGui::SameLine();
            ColouredText(PanelColour::Muted, "so %d of the LEDs are underglow, or sit under no key", m_Total - static_cast<int>(m_Keys.size()));
        }
        ImGui::Spacing();
        if (ImGui::Button("Start"))
        {
            m_Place.assign(static_cast<size_t>(m_Total), c_Unplaced);
            m_History.clear();
            Advance();
        }
        ImGui::SameLine();
        if (ImGui::Button("Back"))
            m_Mode = Mode::Choose;
    }

    void LedMapSetupSection::DrawByHand()
    {
        const size_t placed = std::count_if(m_Place.begin(), m_Place.end(), [](int cell) { return cell != c_Unplaced; });
        ImGui::AlignTextToFramePadding();
        PushHeaderFont();
        ImGui::Text("LED %zu", m_Cursor);
        ImGui::PopFont();
        ImGui::SameLine();
        ColouredText(PanelColour::Muted, "of %zu -- click the key it sits under", m_Place.size());
        ImGui::ProgressBar(static_cast<float>(placed) / static_cast<float>(m_Place.size()),
                           ImVec2(ImGui::GetContentRegionAvail().x * 0.4f, 0.0f));
        ImGui::SameLine();
        ColouredText(PanelColour::Muted, "%zu placed, %zu to go", placed, m_Place.size() - placed);
        ImGui::Spacing();

        if (ImGui::Button("Under no key (underglow)"))
            Place(m_Cursor, c_NoKey);
        ImGui::SameLine();
        if (ImGui::Button("Skip this LED"))
            Place(m_Cursor, c_Skipped);
        ImGui::SameLine();
        ImGui::BeginDisabled(m_History.empty());
        if (ImGui::Button("Undo last"))
            Undo();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Stop for now"))
            m_Mode = Mode::Choose;

        ImGui::Spacing();
        ImGui::Checkbox("Guess the next key", &m_GuessOn);
        if (m_GuessOn)
        {
            ImGui::SameLine();
            ColouredText(PanelColour::Muted, "the dashed key is Nazg's guess -- the next one along. Press Enter to take it.");
        }
        ImGui::PushTextWrapPos(0.0f);
        ColouredText(PanelColour::Muted, "The blue numbers are the LEDs already placed. A key holds one LED: click a placed key to pick its LED up again.");
        ImGui::PopTextWrapPos();

        if (m_GuessOn && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Enter, false))
            if (const std::optional<int> guess = Guess())
                Place(m_Cursor, *guess);
    }

    void LedMapSetupSection::DrawReview()
    {
        size_t underKeys = 0, glow = 0, left = 0;
        std::set<int> cellsUsed;
        for (int cell : m_Place)
        {
            if (cell >= 0)
            {
                ++underKeys;
                cellsUsed.insert(cell);
            }
            else if (cell == c_NoKey)
                ++glow;
            else
                ++left;
        }
        const size_t keysWithout = m_Keys.size() - std::min(m_Keys.size(), cellsUsed.size());

        PushHeaderFont();
        ImGui::TextUnformatted("Check the map");
        ImGui::PopFont();
        ImGui::SameLine();
        ColouredText(PanelColour::Muted, "every LED is placed");
        ImGui::Text("%zu LEDs: %zu under keys, %zu underglow%s.", m_Place.size(), underKeys, glow,
                    left > 0 ? (", " + std::to_string(left) + " left out").c_str() : "");
        if (keysWithout > 0)
            ColouredText(PanelColour::Warning, "%zu keys have no LED (hatched): they cannot be painted.", keysWithout);
        ImGui::Spacing();

        if (ImGui::Button("Use this map"))
            Apply(MapOfHand());
        ImGui::SameLine();
        ImGui::BeginDisabled(m_History.empty());
        if (ImGui::Button("Back to the LEDs"))
            Undo();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Start over"))
            m_Mode = Mode::HandSetup;

        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        ColouredText(PanelColour::Muted, "The map is kept in the file, with the colours, and saved with Save. Next time the file opens "
                                         "with Layer colours ready: a key painted there lights the LED placed under it.");
        ImGui::PopTextWrapPos();
    }
}
