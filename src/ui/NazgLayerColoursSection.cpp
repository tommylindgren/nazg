// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgLayerColoursSection.h"

#include <algorithm>
#include <exception>
#include <string>
#include <utility>
#include <variant>

#include "imgui.h"

#include "model/NazgLayerColourScheme.h"
#include "transport/NazgDeviceChannel.h"
#include "ui/NazgBoardDescription.h"
#include "ui/NazgSlotParts.h"
#include "ui/NazgTheme.h"

namespace nazg
{
    namespace
    {
        // Underglow's keys, under the board: a little smaller than a key, a unit apart.
        constexpr float c_GlowSize    = 0.75f;
        constexpr float c_GlowGap     = 0.5f;

        void Muted(const char* words)
        {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ColouredText(PanelColour::Muted, "%s", words);
        }
    }

    LayerColoursSection::LayerColoursSection(HidTransport& transport, std::string path, Keyboard& keyboard,
                                             const LegendSettings& legends)
        : m_Transport(transport), m_Path(std::move(path)), m_Keyboard(keyboard), m_Legends(legends)
    {
    }

    bool LayerColoursSection::IsBusy() const
    {
        return (m_Request.IsValid() && !m_Request.IsDone()) || !m_Queue.empty();
    }

    uint32_t LayerColoursSection::RgbOf(size_t paletteIndex) const
    {
        if (paletteIndex >= m_Colours.palette.size())
            return 0;
        const layercolours::Rgb rgb = layercolours::ToRgb(m_Colours.palette[paletteIndex]);
        return (static_cast<uint32_t>(rgb.r) << 16) | (static_cast<uint32_t>(rgb.g) << 8) | rgb.b;
    }

    // ------------------------------------------------------------------------------------------
    // The strip.

    Strip LayerColoursSection::DescribeStrip() const
    {
        Strip strip;
        if (!m_Info)
            return strip;
        strip.label = "Layer";
        for (size_t layer = 0; layer < m_Info->layers; ++layer)
            strip.entries.push_back(std::to_string(layer));
        strip.chosen = m_Layer;
        return strip;
    }

    void LayerColoursSection::OnStripChosen(size_t entry)
    {
        m_Layer = entry;
    }

    // The board shows the hovered layer as if chosen, as Keymap does; a click on a key still paints the chosen one.
    void LayerColoursSection::OnStripHovered(std::optional<size_t> entry)
    {
        m_Peek = entry;
    }

    // ------------------------------------------------------------------------------------------
    // The board.

    void LayerColoursSection::DescribeBoard(BoardDescription& board)
    {
        // The keymap's own legends, on the layer chosen, so a key is found by what it does; then each key's
        // face is the colour it will light on that layer.
        const size_t  shown = m_Peek.value_or(m_Layer);
        const uint8_t keymapLayer =
            static_cast<uint8_t>(std::min<size_t>(shown, m_Keyboard.keymap.Layers() > 0 ? m_Keyboard.keymap.Layers() - 1 : 0));
        DescribeLegends(board, m_Keyboard, keymapLayer, m_Legends);

        m_KeyLed.assign(board.keys.size(), std::nullopt);
        if (!m_IsLoaded || shown >= m_Colours.table.size())
            return;

        const std::vector<uint8_t>& layer = m_Colours.table[shown];

        const auto tint = [&](BoardKey& key, size_t led)
        {
            if (led >= layer.size())
                return;
            // A transparent key is coloured like any other here: its legends keep their full strength.
            key.keepLegends = true;
            // A black LED is an LED that is off: its key keeps the face it has on Keymap, in every theme, so what
            // is lit stands out against it. Any other colour is the key's own, and Keymap's sinking of a key that
            // falls through must not darken it.
            const uint32_t rgb = RgbOf(layer[led]);
            if (std::max({ (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF }) >= 40)
            {
                key.fill     = KeyFill::Tint;
                key.tint     = rgb;
                key.keepFace = true;
            }
            // A command's header and band are coloured for the theme's faces, not for a colour of the user's.
            if (KeycapLegend* legend = std::get_if<KeycapLegend>(&key.legends))
            {
                legend->header = {};
                legend->hold   = {};
            }
        };

        // A position the board has no LED for -- a soldered encoder's turns, a module's buttons -- has nothing to
        // paint: left out, so the board shows what lights and the panel keeps its room.
        std::vector<BoardKey>               lit;
        std::vector<std::optional<uint8_t>> litLeds;
        float minX = 1e9f, maxX = -1e9f, maxY = 0.0f;
        for (BoardKey& key : board.keys)
        {
            if (key.geometry.decal)
            {
                lit.push_back(std::move(key));
                litLeds.push_back(std::nullopt);
                continue;
            }
            const std::optional<uint8_t> led = m_Map.LedAt(key.geometry.row, key.geometry.column);
            if (!led)
                continue;
            tint(key, *led);
            minX = std::min(minX, key.geometry.x);
            maxX = std::max(maxX, key.geometry.x + key.geometry.width);
            maxY = std::max(maxY, key.geometry.y + key.geometry.height);
            lit.push_back(std::move(key));
            litLeds.push_back(led);
        }
        board.keys = std::move(lit);
        m_KeyLed   = std::move(litLeds);

        // Underglow has no key: a small one for each LED, under the board, half on each side.
        const std::vector<uint8_t> glow = m_Map.UnderglowLeds();
        const size_t               half = (glow.size() + 1) / 2;
        for (size_t i = 0; i < glow.size(); ++i)
        {
            BoardKey key;
            key.geometry.width  = c_GlowSize;
            key.geometry.height = c_GlowSize;
            key.geometry.y      = maxY + c_GlowGap;
            key.geometry.x      = i < half ? minX + static_cast<float>(i) : maxX - static_cast<float>(glow.size() - i);
            key[LegendSlot::MiddleCentre].text = std::to_string(i < half ? i + 1 : i - half + 1);
            tint(key, glow[i]);
            board.keys.push_back(std::move(key));
            m_KeyLed.push_back(glow[i]);
        }

        for (size_t index = 0; index < board.keys.size() && index < m_KeyLed.size(); ++index)
            if (m_KeyLed[index] && m_Selected.count(*m_KeyLed[index]))
                board.keys[index].marks |= Mark::Selected;
    }

    void LayerColoursSection::OnBoardEvents(const BoardDescription& /*board*/, const BoardEvents& events)
    {
        const auto ledOf = [&](std::optional<size_t> key) -> std::optional<uint8_t>
        {
            return key && *key < m_KeyLed.size() ? m_KeyLed[*key] : std::nullopt;
        };

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            m_Dragging = false;
            m_LastTouched.reset();
        }

        // A press on a key starts it; the keys the mouse is then dragged over, while it stays down, follow.
        if (const auto led = ledOf(events.clickedKey))
        {
            m_Dragging    = true;
            m_LastTouched = led;
            Touch(*led, true);
        }
        else if (m_Dragging)
            if (const auto led = ledOf(events.hoveredKey); led && led != m_LastTouched)
            {
                m_LastTouched = led;
                Touch(*led, false);
            }
    }

    void LayerColoursSection::Touch(uint8_t led, bool first)
    {
        if (m_Tool == Tool::Paint)
        {
            // A press and the keys dragged over after it are one step, remembered when one is changed.
            if (first)
            {
                m_StrokeBefore   = m_Colours;
                m_StrokeRecorded = false;
            }
            Paint(led);
            return;
        }
        if (first)
            m_DragAdds = m_Selected.count(led) == 0;
        if (m_DragAdds)
            m_Selected.insert(led);
        else
            m_Selected.erase(led);
    }

    // ------------------------------------------------------------------------------------------
    // The panel.

    void LayerColoursSection::DrawPanel()
    {
        if (!m_IsLoaded)
        {
            if (!m_Request.IsValid() && m_Message.empty())
                m_Request = Load();
            if (DrawReading("layer colours", IsBusy(), m_Message))
            {
                m_Message.clear();
                m_Request = Load();
            }
            return;
        }

        ImGui::AlignTextToFramePadding();
        PushHeaderFont();
        ImGui::TextUnformatted("Layer colours");
        ImGui::PopFont();
        ImGui::SameLine();
        ColouredText(PanelColour::Muted, "a colour for every key, on every layer");
        ImGui::SameLine();
        if (IsBusy())
            ColouredText(PanelColour::Muted, "Writing...");
        else if (!m_Message.empty())
            ColouredText(m_IsWarning ? PanelColour::Warning : PanelColour::Success, "%s", m_Message.c_str());
        ImGui::Separator();

        // Ctrl+Z and Ctrl+Shift+Z (Cmd on a Mac, which ImGui maps to the same chord), whichever part is in focus.
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal))
            Redo();
        else if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal))
            Undo();

        bool enabled = m_Info->enabled;
        if (ImGui::Checkbox("Light the keys by layer", &enabled))
        {
            m_Info->enabled = enabled;
            PendingWrite write;
            write.kind   = PendingWrite::Kind::Enable;
            write.enable = enabled;
            Queue(std::move(write));
        }
        Muted(m_Info->enabled ? "the board lights each key with the colour painted for the active layer"
                              : "off: the board keeps its RGB effect -- paint now, switch on when ready");

        ImGui::Spacing();
        DrawPalette();
        ImGui::Spacing();
        DrawSelectionTools();
        ImGui::Spacing();
        DrawTools();

        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        ColouredText(PanelColour::Muted, "Paint: click a key, or drag across several, to give them the chosen colour on the layer "
                                         "chosen above. Select: mark keys the same way, then Copy puts their colours on the same keys "
                                         "of other layers. The small keys under the board are the underglow. A colour changed in the "
                                         "palette changes every key painted with it, on every layer.");
        ImGui::PopTextWrapPos();

        // One write at a time, in order.
        if (!m_Queue.empty() && !(m_Request.IsValid() && !m_Request.IsDone()))
        {
            PendingWrite next = std::move(m_Queue.front());
            m_Queue.erase(m_Queue.begin());
            m_Request = Write(std::move(next));
        }
    }

    void LayerColoursSection::DrawPalette()
    {
        const std::vector<layercolours::Hsv> paletteAtStart = m_Colours.palette;   // before a slider moves it
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Colour");
        ImGui::SameLine();

        const float size = ImGui::GetFrameHeight() * 1.3f;
        for (size_t entry = 0; entry < m_Colours.palette.size(); ++entry)
        {
            const uint32_t rgb = RgbOf(entry);
            const ImVec4   colour(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                                  static_cast<float>(rgb & 0xFF) / 255.0f, 1.0f);
            ImGui::PushID(static_cast<int>(entry));
            if (ImGui::ColorButton("##entry", colour, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoAlpha, ImVec2(size, size)))
                m_Brush = entry;
            if (m_Brush == entry)
            {
                const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2),
                                                    ImGui::GetColorU32(ImGuiCol_CheckMark), 2.0f, 0, 2.0f);
            }
            ImGui::PopID();
            if (entry + 1 < m_Colours.palette.size())
                ImGui::SameLine();
        }

        // The chosen colour's own: hue, saturation and value as QMK holds them, shown while a slider
        // moves, stored when it is let go.
        if (m_Brush >= m_Colours.palette.size())
            return;
        layercolours::Hsv& hsv = m_Colours.palette[m_Brush];

        bool changed = false, released = false;
        const auto slider = [&](const char* label, const char* format, uint8_t& value)
        {
            int shown = value;
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.22f);
            if (ImGui::SliderInt(label, &shown, 0, 255, format))
            {
                value   = static_cast<uint8_t>(shown);
                changed = true;
            }
            released = released || ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SameLine();
        };
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Edit colour");
        ImGui::SameLine();
        slider("##hue", "Hue %d", hsv.h);
        slider("##saturation", "Saturation %d", hsv.s);
        slider("##value", "Value %d", hsv.v);
        ImGui::NewLine();

        if (changed && !m_EditingPalette)
        {
            layercolours::Colours before = m_Colours;
            before.palette               = paletteAtStart;
            m_History.Remember(std::move(before));
        }
        if (changed)
            m_EditingPalette = true;
        if (released && m_EditingPalette)
        {
            m_EditingPalette = false;
            PendingWrite write;
            write.kind    = PendingWrite::Kind::Palette;
            write.first   = m_Brush;
            write.entries = { hsv };
            Queue(std::move(write));
        }
    }

    // What a press on the board does, and the selection's own tools.
    void LayerColoursSection::DrawSelectionTools()
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("On the board");
        ImGui::SameLine();
        if (ImGui::RadioButton("Paint", m_Tool == Tool::Paint))
            m_Tool = Tool::Paint;
        ImGui::SameLine();
        if (ImGui::RadioButton("Select", m_Tool == Tool::Select))
            m_Tool = Tool::Select;
        ImGui::SameLine(0.0f, 24.0f);

        ImGui::BeginDisabled(m_Tool != Tool::Select && m_Selected.empty());
        ImGui::AlignTextToFramePadding();
        ColouredText(PanelColour::Muted, "%zu selected", m_Selected.size());
        ImGui::SameLine();
        if (ImGui::Button("Select all"))
        {
            m_Selected.clear();
            for (const std::optional<uint8_t>& led : m_KeyLed)
                if (led)
                    m_Selected.insert(*led);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(m_Selected.empty());
        if (ImGui::Button("Clear"))
            m_Selected.clear();

        ImGui::EndDisabled();   // Clear's
        ImGui::EndDisabled();   // the selection's own buttons

        // Which layers Copy writes to: each its own toggle, this one left out.
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Copy the selected keys' colours to layers");
        ImGui::SameLine();
        m_CopyTargets.erase(m_Layer);
        for (size_t layer = 0; layer < m_Info->layers; ++layer)
        {
            ImGui::PushID(static_cast<int>(layer));
            ImGui::BeginDisabled(layer == m_Layer);
            const bool chosen = m_CopyTargets.count(layer) != 0;
            if (ImGui::Selectable(std::to_string(layer).c_str(), chosen, 0,
                                  ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight())))
            {
                if (chosen)
                    m_CopyTargets.erase(layer);
                else
                    m_CopyTargets.insert(layer);
            }
            ImGui::EndDisabled();
            ImGui::PopID();
            ImGui::SameLine();
        }
        if (ImGui::Button("All others"))
            for (size_t layer = 0; layer < m_Info->layers; ++layer)
                if (layer != m_Layer)
                    m_CopyTargets.insert(layer);
        ImGui::SameLine();
        if (ImGui::Button("None"))
            m_CopyTargets.clear();
        ImGui::SameLine(0.0f, 24.0f);
        ImGui::BeginDisabled(m_Selected.empty() || m_CopyTargets.empty());
        if (ImGui::Button("Copy colours"))
            CopySelection();
        ImGui::EndDisabled();
    }

    void LayerColoursSection::DrawTools()
    {
        ImGui::BeginDisabled(!m_History.CanUndo());
        if (ImGui::Button("Undo"))
            Undo();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Ctrl+Z (Cmd+Z on a Mac). Steps back through painting, fills and copies -- not the switch above.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!m_History.CanRedo());
        if (ImGui::Button("Redo"))
            Redo();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Ctrl+Shift+Z (Cmd+Shift+Z on a Mac)");
        ImGui::SameLine(0.0f, 24.0f);

        if (ImGui::Button("Fill this layer"))
        {
            Remember();
            PendingWrite write;
            write.kind    = PendingWrite::Kind::Leds;
            write.layer   = m_Layer;
            write.first   = 0;
            write.indexes.assign(m_Info->leds, static_cast<uint8_t>(m_Brush));
            m_Colours.table[m_Layer] = write.indexes;
            Queue(std::move(write));
        }
        Muted("every LED of the layer, underglow too, takes the chosen colour");

        ImGui::SameLine(0.0f, 24.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Copy the whole layer from");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFrameHeight() * 3.0f);
        m_CopyFrom = std::min<size_t>(m_CopyFrom, m_Info->layers - 1);
        if (ImGui::BeginCombo("##copy", std::to_string(m_CopyFrom).c_str()))
        {
            for (size_t layer = 0; layer < m_Info->layers; ++layer)
                if (ImGui::Selectable(std::to_string(layer).c_str(), layer == m_CopyFrom))
                    m_CopyFrom = layer;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(m_CopyFrom == m_Layer);
        if (ImGui::Button("Copy here"))
        {
            Remember();
            PendingWrite write;
            write.kind    = PendingWrite::Kind::Leds;
            write.layer   = m_Layer;
            write.first   = 0;
            write.indexes = m_Colours.table[m_CopyFrom];
            m_Colours.table[m_Layer] = write.indexes;
            Queue(std::move(write));
        }
        ImGui::EndDisabled();

        ImGui::SameLine(0.0f, 24.0f);
        if (ImGui::Button("Colour by keymap..."))
            m_OpenScheme = true;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("A start to change by hand: every key coloured by what it does -- letters, arrows, modifiers...");

        DrawSchemePopup();
    }

    // The categories, each with the palette colour it takes, so what a key's colour means is plain before
    // anything is written.
    void LayerColoursSection::DrawSchemePopup()
    {
        if (m_OpenScheme)
        {
            ImGui::OpenPopup("Colour by keymap");
            m_OpenScheme = false;
        }
        if (!ImGui::BeginPopupModal("Colour by keymap", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            return;

        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
        ImGui::TextUnformatted("Every key takes the colour of what it does on the keymap. Only what the layer itself "
                               "changes lights: a transparent key stays dark, and nothing of the layers below shows. "
                               "The underglow gets a colour for each layer.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();

        if (ImGui::BeginTable("categories", 2, ImGuiTableFlags_SizingFixedFit))
        {
            for (size_t category = 0; category < c_KeyCategoryCount; ++category)
            {
                ImGui::TableNextColumn();
                const uint32_t rgb = RgbOf(PaletteSlotOf(static_cast<KeyCategory>(category)));
                const ImVec4   colour(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                                      static_cast<float>(rgb & 0xFF) / 255.0f, 1.0f);
                ImGui::PushID(static_cast<int>(category));
                ImGui::ColorButton("##swatch", colour, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoPicker,
                                   ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
                ImGui::PopID();
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(std::string(NameOf(static_cast<KeyCategory>(category))).c_str());
            }
            ImGui::EndTable();
        }

        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
        ColouredText(PanelColour::Muted, "A category's colour is its entry in the palette: change the entry and every key of the "
                                         "category follows. The palette itself stays as it is.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();

        ImGui::RadioButton("This layer", !m_SchemeEveryLayer);
        if (ImGui::IsItemClicked())
            m_SchemeEveryLayer = false;
        ImGui::SameLine();
        ImGui::RadioButton("Every layer", m_SchemeEveryLayer);
        if (ImGui::IsItemClicked())
            m_SchemeEveryLayer = true;
        ImGui::AlignTextToFramePadding();
        ColouredText(PanelColour::Warning, m_SchemeEveryLayer ? "Replaces the colours of every layer."
                                                              : "Replaces the colours of this layer.");

        ImGui::Spacing();
        if (ImGui::Button("Colour"))
        {
            ApplyScheme(m_SchemeEveryLayer);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // ------------------------------------------------------------------------------------------
    // Changing, reading and writing.

    void LayerColoursSection::ApplyScheme(bool everyLayer)
    {
        if (!m_IsLoaded)
            return;
        Remember();
        const size_t layers = std::min<size_t>(m_Info->layers, m_Keyboard.keymap.Layers());
        const std::vector<uint8_t> underglow = m_Map.UnderglowLeds();

        // A key that types a letter in the host layout is a letter, whatever QMK calls it.
        const std::vector<Words> custom = CustomKeycodeWordsOf(m_Keyboard);
        const LegendContext      context{ m_Legends.Layout(), m_Legends.modifierNames, KeySide::Neither,
                                          LightingSystemsOf(m_Keyboard), custom, m_Keyboard.tapDances };

        const size_t first = everyLayer ? 0 : m_Layer;
        const size_t last  = everyLayer ? layers : std::min(m_Layer + 1, layers);
        for (size_t layer = first; layer < last; ++layer)
        {
            std::vector<uint8_t> indexes(m_Info->leds, PaletteSlotOf(KeyCategory::Off));
            for (size_t row = 0; row < m_Info->matrixRows; ++row)
                for (size_t column = 0; column < m_Info->matrixCols; ++column)
                    if (const auto led = m_Map.LedAt(row, column); led && *led < indexes.size())
                    {
                        const Keycode* keycode = KeycodeAt(m_Keyboard.keymap, static_cast<uint8_t>(layer),
                                                           static_cast<uint8_t>(row), static_cast<uint8_t>(column));
                        KeyCategory category = keycode != nullptr ? CategoryOf(*keycode) : KeyCategory::Off;
                        if (category == KeyCategory::Punctuation && keycode != nullptr &&
                            IsLetterText(LegendFor(*keycode, context).plain))
                            category = KeyCategory::Letter;
                        indexes[*led] = PaletteSlotOf(category);
                    }
            for (uint8_t led : underglow)
                if (led < indexes.size())
                    indexes[led] = UnderglowSlotOf(layer);

            m_Colours.table[layer] = indexes;
            PendingWrite write;
            write.kind    = PendingWrite::Kind::Leds;
            write.layer   = layer;
            write.first   = 0;
            write.indexes = std::move(indexes);
            Queue(std::move(write));
        }
    }

    // The selected keys' colours here put on the same keys of the other layers: each one written whole, the
    // keys not selected as they were.
    void LayerColoursSection::CopySelection()
    {
        if (!m_IsLoaded || m_Selected.empty() || m_Layer >= m_Colours.table.size())
            return;

        const layercolours::Colours before = m_Colours;
        bool                        changed = false;
        const std::vector<uint8_t> source = m_Colours.table[m_Layer];
        for (size_t layer = 0; layer < m_Colours.table.size(); ++layer)
        {
            if (layer == m_Layer || m_CopyTargets.count(layer) == 0)
                continue;

            std::vector<uint8_t> indexes = m_Colours.table[layer];
            for (uint8_t led : m_Selected)
                if (led < indexes.size() && led < source.size())
                    indexes[led] = source[led];
            if (indexes == m_Colours.table[layer])
                continue;

            changed                = true;
            m_Colours.table[layer] = indexes;
            PendingWrite write;
            write.kind    = PendingWrite::Kind::Leds;
            write.layer   = layer;
            write.first   = 0;
            write.indexes = std::move(indexes);
            Queue(std::move(write));
        }
        if (changed)
            m_History.Remember(before);
    }

    void LayerColoursSection::Remember()
    {
        m_History.Remember(m_Colours);
    }

    // The board is written to match what is put back: the layers that differ, whole, and the palette.
    void LayerColoursSection::RestoreTo(layercolours::Colours target)
    {
        if (target.palette != m_Colours.palette)
        {
            PendingWrite write;
            write.kind    = PendingWrite::Kind::Palette;
            write.first   = 0;
            write.entries = target.palette;
            Queue(std::move(write));
        }
        for (size_t layer = 0; layer < target.table.size() && layer < m_Colours.table.size(); ++layer)
            if (target.table[layer] != m_Colours.table[layer])
            {
                PendingWrite write;
                write.kind    = PendingWrite::Kind::Leds;
                write.layer   = layer;
                write.first   = 0;
                write.indexes = target.table[layer];
                Queue(std::move(write));
            }
        m_Colours = std::move(target);
    }

    void LayerColoursSection::Undo()
    {
        if (std::optional<layercolours::Colours> previous = m_History.Undo(m_Colours))
            RestoreTo(std::move(*previous));
    }

    void LayerColoursSection::Redo()
    {
        if (std::optional<layercolours::Colours> next = m_History.Redo(m_Colours))
            RestoreTo(std::move(*next));
    }

    void LayerColoursSection::Queue(PendingWrite write)
    {
        m_Queue.push_back(std::move(write));
    }

    void LayerColoursSection::Paint(size_t led)
    {
        if (!m_IsLoaded || m_Layer >= m_Colours.table.size() || led >= m_Colours.table[m_Layer].size())
            return;
        const uint8_t index = static_cast<uint8_t>(m_Brush);
        if (m_Colours.table[m_Layer][led] == index)
            return;
        if (!m_StrokeRecorded)
        {
            m_History.Remember(m_StrokeBefore);
            m_StrokeRecorded = true;
        }
        m_Colours.table[m_Layer][led] = index;

        PendingWrite write;
        write.kind    = PendingWrite::Kind::Leds;
        write.layer   = m_Layer;
        write.first   = led;
        write.indexes = { index };
        Queue(std::move(write));
    }

    Task<void> LayerColoursSection::Load()
    {
        try
        {
            HidDeviceChannel         channel = co_await HidDeviceChannel::Open(m_Transport, m_Path);
            layercolours::Protocol   protocol(channel);
            const layercolours::Info info    = co_await protocol.GetInfo();
            layercolours::LedMap     map     = co_await protocol.GetLedMap(info);
            layercolours::Colours    colours = co_await protocol.GetColours(info);

            m_Info     = info;
            m_Map      = std::move(map);
            m_Colours  = std::move(colours);
            m_IsLoaded = true;
        }
        catch (const std::exception& failure)
        {
            m_Message   = std::string("the layer colours could not be read: ") + failure.what();
            m_IsWarning = true;
        }
    }

    Task<void> LayerColoursSection::Write(PendingWrite write)
    {
        m_Message.clear();
        m_IsWarning = false;
        try
        {
            HidDeviceChannel       channel = co_await HidDeviceChannel::Open(m_Transport, m_Path);
            layercolours::Protocol protocol(channel);
            const layercolours::Info info  = *m_Info;

            bool kept = true;
            switch (write.kind)
            {
            case PendingWrite::Kind::Leds:
            {
                co_await protocol.SetLayer(info, write.layer, write.first, write.indexes);
                const std::vector<uint8_t> read = co_await protocol.GetLayer(info, write.layer);
                // A newer change waiting keeps what the user sees; it is read back after it.
                if (m_Queue.empty())
                    m_Colours.table[write.layer] = read;
                kept = std::equal(write.indexes.begin(), write.indexes.end(), read.begin() + write.first);
                break;
            }
            case PendingWrite::Kind::Palette:
            {
                co_await protocol.SetPalette(info, write.first, write.entries);
                const std::vector<layercolours::Hsv> read = co_await protocol.GetPalette(info);
                if (m_Queue.empty() && !m_EditingPalette)
                    m_Colours.palette = read;
                kept = std::equal(write.entries.begin(), write.entries.end(), read.begin() + write.first);
                break;
            }
            case PendingWrite::Kind::Enable:
            {
                co_await protocol.SetEnabled(write.enable);
                m_Info = co_await protocol.GetInfo();
                kept   = m_Info->enabled == write.enable;
                break;
            }
            }

            if (kept)
                m_Message = "stored, read back the same";
            else
            {
                m_Message   = "the board kept something else";
                m_IsWarning = true;
            }
        }
        catch (const std::exception& failure)
        {
            m_Message   = std::string("write failed: ") + failure.what();
            m_IsWarning = true;
        }
    }
}
