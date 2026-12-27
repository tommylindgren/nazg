// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Rico <rico@mymakercorner.com>

#include "NazgSavedLayoutReview.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <exception>
#include <utility>

#include "imgui.h"

#include "transport/NazgDeviceChannel.h"
#include "ui/NazgBoardDescription.h"
#include "ui/NazgLayerColourPaint.h"
#include "ui/NazgLineParts.h"
#include "ui/NazgSlotParts.h"
#include "ui/NazgTheme.h"

namespace nazg
{
    namespace
    {
        constexpr const char* c_Question = "Another keyboard's file";

        std::string Plural(size_t count, const char* one, const char* many)
        {
            return std::to_string(count) + " " + (count == 1 ? one : many);
        }

        // "M0 and M3", from slots and their prefix; none past a few, the count says the rest.
        std::string SlotNames(const std::vector<size_t>& slots, const char* prefix)
        {
            std::vector<std::string> names;
            for (size_t slot : slots)
                names.push_back(prefix + std::to_string(slot));
            return JoinNames(names);
        }

        std::string Uid(uint64_t uid)
        {
            char text[24];
            std::snprintf(text, sizeof(text), "0x%016" PRIx64, uid);
            return text;
        }

        void Muted(const std::string& words)
        {
            ImGui::SameLine();
            ColouredText(PanelColour::Muted, "%s", words.c_str());
        }
    }

    SavedLayoutReview::SavedLayoutReview(HidTransport& transport, std::string path, const Keyboard& keyboard,
                                         uint16_t vendorId, uint16_t productId, const LegendSettings& legends,
                                         const std::optional<vial::UnlockStatus>& lock, std::string fileName,
                                         SavedLayout file)
        : m_Transport(transport),
          m_Path(std::move(path)),
          m_Keyboard(keyboard),
          m_VendorId(vendorId),
          m_ProductId(productId),
          m_Legends(legends),
          m_Lock(lock),
          m_FileName(std::move(fileName)),
          m_File(std::move(file)),
          m_Preview(keyboard)
    {
        m_Task = Read();
    }

    SavedLayoutReview::Action SavedLayoutReview::TakeAction() noexcept
    {
        return std::exchange(m_Action, Action{});
    }

    bool SavedLayoutReview::NeedsUnlock() const
    {
        return m_Shown.NeedsUnlock(m_File);
    }

    bool SavedLayoutReview::IsLocked() const
    {
        // A VIAL_INSECURE build says it is unlocked and has no keys to unlock with.
        return m_Lock && !m_Lock->unlocked;
    }

    void SavedLayoutReview::StartWriting()
    {
        if (m_Stage != Stage::Review || IsBusy())
            return;
        m_Stage = Stage::Writing;
        m_Task  = Write();
    }

    Task<void> SavedLayoutReview::Read()
    {
        m_Failure.clear();
        try
        {
            HidDeviceChannel channel = co_await HidDeviceChannel::Open(m_Transport, m_Path);
            vial::Protocol   protocol(channel);
            m_Board = co_await ReadBoardContents(protocol, m_Keyboard, m_VendorId, m_ProductId);
        }
        catch (const std::exception& failure)
        {
            m_Failure = failure.what();
            co_return;
        }

        Compare();
        m_Stage = IsOtherKeyboard() ? Stage::Asking : Stage::Review;
    }

    Task<void> SavedLayoutReview::Write()
    {
        m_Failure.clear();
        try
        {
            HidDeviceChannel channel = co_await HidDeviceChannel::Open(m_Transport, m_Path);
            vial::Protocol   protocol(channel);
            co_await WriteChanges(protocol, m_Keyboard, m_Board, m_File, m_Shown, m_Progress);
        }
        catch (const std::exception& failure)
        {
            m_Failure = failure.what();
        }
        m_Stage = Stage::Written;
    }

    // A Vial board tells by its UID; a VIA board by the VID:PID Nazg writes. Neither said: Vial's
    // own VIA files say nothing, and are not asked about. VIA's files have no UID, on any board:
    // their vendorProductId alone.
    bool SavedLayoutReview::IsOtherKeyboard() const
    {
        if (m_File.format == SavedLayoutFormat::Via)
            return m_File.vendorId && m_File.productId && (*m_File.vendorId != m_VendorId || *m_File.productId != m_ProductId);

        const std::optional<uint64_t>& board = m_Board.layout.uid;
        if (board)
            return m_File.uid != board;
        if (m_File.uid)
            return true;
        return m_File.vendorId && m_File.productId && (*m_File.vendorId != m_VendorId || *m_File.productId != m_ProductId);
    }

    void SavedLayoutReview::Compare()
    {
        m_Changes = CompareWithBoard(m_Board, m_File, m_Keyboard);
        Refresh();
    }

    // What the user chose to load, of all the file differs in: marked on the board, shown as the preview, written.
    void SavedLayoutReview::Refresh()
    {
        m_Shown = OnlyChosen(m_Changes, m_Parts, Choice());

        // The keyboard's colours as they will be: what the board shows of "the colours in the file".
        m_Result.reset();
        if (m_File.layerColours && m_Board.layout.layerColours)
            m_Result = ColoursAfter(*m_Board.layout.layerColours, *m_File.layerColours, m_Shown);

        // The preview: the board as the file would leave it.
        m_Preview = m_Keyboard;
        for (const KeyChange& key : m_Shown.keys)
            m_Preview.keymap.Set(key.layer, key.row, key.column, key.then);
        for (const KnobChange& knob : m_Shown.knobs)
            (knob.clockwise ? m_Preview.encoderMap[knob.layer][knob.knob].clockwise
                            : m_Preview.encoderMap[knob.layer][knob.knob].counterClockwise) = knob.then;
        if (m_Shown.layoutOptions)
        {
            m_Preview.layoutOptions   = *m_Shown.layoutOptions;
            m_Preview.layoutSelection = DecodeLayoutOptions(*m_Shown.layoutOptions,
                                                            ParseLayoutGroups(m_Keyboard.definition.layoutLabels));
        }
        for (size_t slot : m_Shown.tapDances)
            if (slot < m_Preview.tapDances.size())
                m_Preview.tapDances[slot] = *m_File.tapDances[slot];
    }

    // --- The strip and the board ---------------------------------------------------------------

    // Once writing starts, what still differs: the strip's dots and the lit keys go as the board keeps
    // them (Rico, 2026-10-18); the panel's lines still say what the file changes.
    const LayoutChanges& SavedLayoutReview::Marked() const
    {
        return m_Stage == Stage::Writing || m_Stage == Stage::Written ? m_Progress.left : m_Shown;
    }

    Strip SavedLayoutReview::DescribeStrip() const
    {
        Strip strip;
        strip.label = "Layer";
        for (int layer = 0; layer < m_Keyboard.keymap.Layers(); ++layer)
        {
            strip.entries.push_back(std::to_string(layer));
            strip.changed.push_back(std::any_of(Marked().keys.begin(), Marked().keys.end(),
                                                [&](const KeyChange& key) { return key.layer == layer; }) ||
                                    std::find(Marked().colourLayers.begin(), Marked().colourLayers.end(),
                                              static_cast<size_t>(layer)) != Marked().colourLayers.end());
        }
        strip.chosen = m_Layer;
        return strip;
    }

    void SavedLayoutReview::OnStripChosen(size_t entry)
    {
        m_Layer = static_cast<uint8_t>(entry);
    }

    void SavedLayoutReview::OnStripHovered(std::optional<size_t> entry)
    {
        m_Peek.reset();
        if (entry)
            m_Peek = static_cast<uint8_t>(*entry);
    }

    // What the board shows of the colours: the file's, or the keyboard's own, when that part is to be loaded and the
    // file has colours to see. The LED map comes with them -- the file's, else the keyboard's.
    const SavedLayerColours* SavedLayoutReview::ShownColours() const
    {
        if (!(m_Parts & LoadPart::Colours) || !m_File.layerColours)
            return nullptr;
        if (!m_ShowKeyboardColours)
            return m_Result ? &*m_Result : &*m_File.layerColours;   // the keyboard as it will be
        return m_Board.layout.layerColours ? &*m_Board.layout.layerColours : nullptr;
    }

    const SavedLayerColours* SavedLayoutReview::OtherColours() const
    {
        if (!(m_Parts & LoadPart::Colours) || !m_File.layerColours)
            return nullptr;
        if (m_ShowKeyboardColours)
            return m_Result ? &*m_Result : &*m_File.layerColours;
        return m_Board.layout.layerColours ? &*m_Board.layout.layerColours : nullptr;
    }

    void SavedLayoutReview::DescribeBoard(BoardDescription& board)
    {
        const uint8_t layer = m_Peek.value_or(m_Layer);
        DescribeLegends(board, m_Preview, layer, m_Legends);
        if (m_Stage == Stage::Reading || m_Stage == Stage::Asking)
        {
            for (BoardKey& key : board.keys)
                key.marks |= Mark::Dimmed;
            return;
        }

        // The colours, where there are some to show: each key painted as the LED under it is, and the keys whose
        // colour changes lit like any other change.
        const SavedLayerColours* shown = ShownColours();
        const SavedLayerColours* other = OtherColours();
        const layercolours::LedMap map = shown ? LedMapOf(*shown) : layercolours::LedMap{};
        const bool colours = shown && !map.matrix.empty() && layer < shown->table.size();
        const auto paletteRgb = [&](const SavedLayerColours& set, uint8_t index) -> uint32_t
        {
            if (index >= set.palette.size())
                return 0;
            return PackedRgbOf(set.palette[index][0], set.palette[index][1], set.palette[index][2]);
        };

        // Lit: what changes -- or, a line under the pointer, what it concerns.
        const LayoutChanges& marked = Marked();
        for (BoardKey& key : board.keys)
        {
            const via::DefinitionKey& geometry = key.geometry;
            bool                      lit      = false;
            bool                      warning  = false;

            if (geometry.encoderIndex >= 0 && m_Hovered == Line::None)
                lit = std::any_of(marked.knobs.begin(), marked.knobs.end(), [&](const KnobChange& knob)
                                  { return knob.layer == layer && knob.knob == geometry.encoderIndex; });

            if (geometry.IsSwitch())
            {
                const auto changed = [&](const KeyChange& change)
                { return change.layer == layer && change.row == geometry.row && change.column == geometry.column; };
                const Keycode sent = m_Preview.KeycodeFor(geometry, layer);

                switch (m_Hovered)
                {
                case Line::None:
                case Line::Keymap:
                    lit = lit || std::any_of(marked.keys.begin(), marked.keys.end(), changed);
                    break;
                case Line::Macros:
                    if (const auto* macro = std::get_if<MacroKey>(&sent))
                        lit = std::find(marked.macros.begin(), marked.macros.end(), macro->index) != marked.macros.end();
                    break;
                case Line::TapDance:
                    if (const auto* dance = std::get_if<TapDanceKey>(&sent))
                        lit = std::find(marked.tapDances.begin(), marked.tapDances.end(), dance->index) !=
                              marked.tapDances.end();
                    break;
                }

                warning = std::any_of(m_File.unreadableKeys.begin(), m_File.unreadableKeys.end(),
                                      [&](const UnreadableKey& unreadable)
                                      {
                                          return unreadable.layer == layer && unreadable.row == geometry.row &&
                                                 unreadable.column == geometry.column;
                                      });
            }

            // Painted by its LED's colour, and lit when that colour is not the other side's.
            bool painted = false;
            if (colours && geometry.IsSwitch())
                if (const std::optional<uint8_t> led = map.LedAt(geometry.row, geometry.column);
                    led && *led < shown->table[layer].size())
                {
                    const uint32_t rgb = paletteRgb(*shown, shown->table[layer][*led]);
                    // A lit LED shows its colour at full strength. An LED that is off is a key like any other that
                    // does not change: it sinks, so what changes stands out as it does without the colours.
                    painted = IsLitColour(rgb);
                    PaintKey(key, rgb);
                    if (other && layer < other->table.size() && *led < other->table[layer].size() &&
                        paletteRgb(*other, other->table[layer][*led]) != paletteRgb(*shown, shown->table[layer][*led]))
                        lit = true;
                }

            if (lit)
                key.marks |= Mark::Highlighted;
            else if (warning)
                key.marks |= Mark::Warning;
            else if (!painted)
                key.marks |= Mark::Dimmed;
        }

        // The underglow, which has no key: a small one for each LED, under the board.
        if (colours)
            AddUnderglowKeys(board, map, [&](uint8_t led)
                             { return led < shown->table[layer].size() ? paletteRgb(*shown, shown->table[layer][led]) : 0u; });
    }

    // --- The panel -------------------------------------------------------------------------------

    void SavedLayoutReview::DrawPanel()
    {
        m_HoveredNow = Line::None;

        if (m_Stage == Stage::Reading)
        {
            if (DrawReading("board", IsBusy(), m_Failure))
                m_Task = Read();
            ImGui::SameLine();
            if (!IsBusy() && ImGui::Button("Cancel"))
                m_Action.cancel = true;
            return;
        }

        DrawHead();
        ImGui::Separator();
        if (m_Stage == Stage::Review || m_Stage == Stage::Asking)
            DrawParts();
        DrawLines();
        DrawSays();
        if (m_Stage == Stage::Asking)
            DrawQuestion();

        m_Hovered = m_HoveredNow;
    }

    void SavedLayoutReview::DrawHead()
    {
        ImGui::AlignTextToFramePadding();
        PushHeaderFont();
        ImGui::Text("Load %s", m_FileName.c_str());
        ImGui::PopFont();
        if (m_File.vialProtocol >= 0)
            Muted("saved from Vial " + std::to_string(m_File.vialProtocol));
        else
            Muted("saved from VIA");

        const ImGuiStyle& style = ImGui::GetStyle();
        ImGui::SameLine();
        switch (m_Stage)
        {
        case Stage::Reading:
        case Stage::Asking:
        case Stage::Review:
        {
            const bool  locked = IsLocked() && NeedsUnlock();
            const char* apply  = locked ? "Unlock and apply" : "Apply";
            const float width  = ImGui::CalcTextSize("Cancel").x + ImGui::CalcTextSize(apply).x + 4 * style.FramePadding.x +
                                style.ItemSpacing.x;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - width));
            if (ImGui::Button("Cancel"))
                m_Action.cancel = true;
            ImGui::SameLine();
            ImGui::BeginDisabled(m_Stage != Stage::Review || m_Shown.IsEmpty());
            if (ImGui::Button(apply))
                m_Action.apply = true;
            ImGui::EndDisabled();
            break;
        }
        case Stage::Writing:
        {
            char words[48];
            std::snprintf(words, sizeof(words), "Writing %zu of %zu...", m_Progress.done, m_Progress.total);
            ColouredText(PanelColour::Muted, "%s", words);
            ImGui::SameLine();
            const float fraction = m_Progress.total == 0 ? 0.0f
                                                         : static_cast<float>(m_Progress.done) / static_cast<float>(m_Progress.total);
            ImGui::ProgressBar(fraction, ImVec2(ImGui::GetFontSize() * 14.0f, 0.0f), "");
            break;
        }
        case Stage::Written:
        {
            if (!m_Failure.empty())
                ColouredText(PanelColour::Error, "Stopped after %zu of %zu: %s", m_Progress.done, m_Progress.total,
                             m_Failure.c_str());
            else if (!m_Progress.notKept.empty())
                ColouredText(PanelColour::Warning, "Written -- %zu of %zu kept", m_Progress.total - m_Progress.notKept.size(),
                             m_Progress.total);
            else
                ColouredText(PanelColour::Success, "Written and read back -- %s",
                             Plural(m_Progress.total, "change", "changes").c_str());
            ImGui::SameLine();
            const char* back  = "Back to the board";
            const float width = ImGui::CalcTextSize(back).x + 2 * style.FramePadding.x;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - width));
            if (ImGui::Button(back))
                m_Action.back = true;
            break;
        }
        }
    }

    void SavedLayoutReview::DrawLines()
    {
        if (!ImGui::BeginTable("lines", 2, ImGuiTableFlags_SizingFixedFit))
            return;
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);

        const BoardReport& report = m_Keyboard.report;
        const auto         same   = [] { ColouredText(PanelColour::Muted, "the same"); };
        const auto         hover  = [this](float top, Line line)
        {
            if (IsOverLine(top))
                m_HoveredNow = line;
        };

        // Keymap: by layer, lit on the board.
        float top = BeginLine("Keymap");
        if (!m_Changes.keymapFits)
            ColouredText(PanelColour::Warning, "not loaded");
        else if (m_Changes.keys.empty())
            same();
        else
        {
            std::vector<std::string> layers;
            for (int layer = 0; layer < m_Keyboard.keymap.Layers(); ++layer)
            {
                const auto count = std::count_if(m_Changes.keys.begin(), m_Changes.keys.end(),
                                                 [&](const KeyChange& key) { return key.layer == layer; });
                if (count > 0)
                    layers.push_back(std::to_string(count) + " on layer " + std::to_string(layer));
            }
            ImGui::Text("%s", Plural(m_Changes.keys.size(), "key", "keys").c_str());
            Muted("-- " + JoinNames(layers) + ", lit on the board");
        }
        hover(top, Line::Keymap);

        // Layout options: each group the file changes.
        const std::vector<LayoutOptionGroup> groups = ParseLayoutGroups(m_Keyboard.definition.layoutLabels);
        if (!groups.empty())
        {
            (void)BeginLine("Layout");
            if (!m_Changes.keymapFits)
                ColouredText(PanelColour::Warning, "not loaded");
            else if (!m_Changes.layoutOptions)
                same();
            else
            {
                const std::vector<uint8_t> then = DecodeLayoutOptions(*m_Changes.layoutOptions, groups);
                std::vector<std::string>   said;
                for (size_t group = 0; group < groups.size() && group < then.size(); ++group)
                {
                    const uint8_t now = group < m_Keyboard.layoutSelection.size() ? m_Keyboard.layoutSelection[group] : 0;
                    if (then[group] == now)
                        continue;
                    const LayoutOptionGroup& options = groups[group];
                    if (options.options.empty())
                        said.push_back(options.name + (then[group] ? " on" : " off"));
                    else if (then[group] < options.options.size())
                        said.push_back(options.name + ": " + options.options[then[group]]);
                }
                ImGui::Text("%s", JoinNames(said).c_str());
            }
        }

        if (KnobCount(m_Keyboard.definition) > 0)
        {
            (void)BeginLine("Knobs");
            if (m_Changes.knobs.empty())
                same();
            else
                ImGui::Text("%s", Plural(m_Changes.knobs.size(), "turn", "turns").c_str());
        }

        // The slots: how many of the board's, and which.
        const auto slots = [&](const char* name, size_t count, size_t inFile, const std::vector<size_t>& changed,
                               const char* prefix, Line line)
        {
            if (count == 0)
                return;
            const float lineTop = BeginLine(name);
            if (!changed.empty())
            {
                ImGui::Text("%zu of %zu", changed.size(), count);
                Muted("-- " + SlotNames(changed, prefix));
            }
            else if (inFile == 0)
                ColouredText(PanelColour::Muted, "none in the file");
            else
                same();
            if (line != Line::None)
                hover(lineTop, line);
        };
        slots("Macros", report.macroCount, m_File.macros.size(), m_Changes.macros, "M", Line::Macros);
        slots("Tap Dance", report.tapDanceCount, m_File.tapDances.size(), m_Changes.tapDances, "TD", Line::TapDance);
        slots("Combos", report.comboCount, m_File.combos.size(), m_Changes.combos, "", Line::None);
        slots("Key Overrides", report.keyOverrideCount, m_File.keyOverrides.size(), m_Changes.keyOverrides, "", Line::None);
        slots("Alt Repeat Key", report.altRepeatKeyCount, m_File.altRepeatKeys.size(), m_Changes.altRepeatKeys, "",
              Line::None);

        if (report.hasQmkSettings)
        {
            (void)BeginLine("QMK Settings");
            if (!m_Changes.qmkSettings.empty())
                ImGui::Text("%s", Plural(m_Changes.qmkSettings.size(), "setting", "settings").c_str());
            else if (m_File.qmkSettings.empty())
                ColouredText(PanelColour::Muted, "none in the file");
            else
                same();
        }

        if (report.hasLayerColours || m_File.layerColours)
        {
            (void)BeginLine("Layer colours");
            const size_t layers = m_Changes.colourLayers.size(), entries = m_Changes.colourPalette.size();
            if (!report.hasLayerColours)
                ColouredText(PanelColour::Warning, "not loaded");
            else if (!m_File.layerColours)
                ColouredText(PanelColour::Muted, "none in the file");
            else if (layers == 0 && entries == 0 && !m_Changes.colourEnabled)
                same();
            else
            {
                std::vector<std::string> said;
                if (layers > 0)
                    said.push_back(Plural(layers, "layer", "layers"));
                if (entries > 0)
                    said.push_back(Plural(entries, "palette colour", "palette colours"));
                if (m_Changes.colourEnabled)
                    said.push_back(*m_Changes.colourEnabled ? "switched on" : "switched off");
                ImGui::Text("%s", JoinNames(said).c_str());
            }
        }

        ImGui::EndTable();
    }

    // Of the layer colours: which layers, and the palette. A layer the file does not change is dimmed -- there is
    // nothing to choose.
    void SavedLayoutReview::DrawColourChoice()
    {
        if (!(m_Parts & LoadPart::Colours) || !m_File.layerColours || m_Changes.colourLayers.empty())
            return;

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Colours of layers");
        for (size_t layer = 0; layer < m_File.layerColours->table.size() && layer < 32; ++layer)
        {
            const bool differs = std::find(m_Changes.colourLayers.begin(), m_Changes.colourLayers.end(), layer) !=
                                 m_Changes.colourLayers.end();
            ImGui::SameLine();
            ImGui::PushID(static_cast<int>(layer));
            ImGui::BeginDisabled(!differs);
            const bool chosen = (m_ColourLayers >> layer) & 1u;
            if (ImGui::Selectable(std::to_string(layer).c_str(), chosen && differs, 0,
                                  ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight())))
            {
                m_ColourLayers ^= (1u << layer);
                Refresh();
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip(differs ? "Layer %zu: load the file's colours for it" : "Layer %zu: the file's colours are the keyboard's already",
                                  layer);
            ImGui::PopID();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("all"))
        {
            m_ColourLayers = 0xFFFFFFFFu;
            Refresh();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("none"))
        {
            m_ColourLayers = 0;
            Refresh();
        }

        // The palette is every layer's: its entries, not colours, are what a layer holds.
        ImGui::SameLine(0.0f, 24.0f);
        ImGui::BeginDisabled(m_Changes.colourPalette.empty());
        if (ImGui::Checkbox(("the palette (" + std::to_string(m_Changes.colourPalette.size()) + ")").c_str(), &m_ColourPalette))
            Refresh();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("The 16 colours every layer draws from. Loaded without it, a layer uses the keyboard's own colours for the "
                              "file's entries; loaded with it, layers not loaded change colour too.");
    }

    // What the file changes that is not loaded.
    std::string SavedLayoutReview::LeftBehind() const
    {
        struct Part
        {
            uint8_t     bit;
            const char* name;
        };
        static const Part c_Parts[] = { { LoadPart::Keymap, "the keymap and knobs" },
                                        { LoadPart::Macros, "the macros" },
                                        { LoadPart::Features, "the tap dances, combos, key overrides and alt repeat keys" },
                                        { LoadPart::Settings, "the QMK settings" } };
        std::vector<std::string> what;
        for (const Part& part : c_Parts)
            if (CountOf(m_Changes, part.bit) > 0 && !(m_Parts & part.bit))
                what.push_back(part.name);

        if (CountOf(m_Changes, LoadPart::Colours) > 0)
        {
            if (!(m_Parts & LoadPart::Colours))
                what.push_back("the layer colours");
            else
            {
                std::vector<std::string> layers;
                for (size_t layer : m_Changes.colourLayers)
                    if (std::find(m_Shown.colourLayers.begin(), m_Shown.colourLayers.end(), layer) == m_Shown.colourLayers.end())
                        layers.push_back(std::to_string(layer));
                if (!layers.empty())
                    what.push_back(std::string("the colours of ") + (layers.size() == 1 ? "layer " : "layers ") + JoinNames(layers));
                if (!m_Changes.colourPalette.empty() && m_Shown.colourPalette.empty())
                    what.push_back("the palette");
            }
        }
        return JoinNames(what);
    }

    // What to load: each part of the file by itself, all of them by default, or one of the common choices. A
    // part the file changes nothing in is dimmed -- there is nothing to choose.
    void SavedLayoutReview::DrawParts()
    {
        struct Part
        {
            uint8_t     bit;
            const char* name;
        };
        static const Part c_Parts[] = {
            { LoadPart::Keymap, "Keymap and knobs" },
            { LoadPart::Macros, "Macros" },
            { LoadPart::Features, "Tap dance, combos, key overrides, alt repeat" },
            { LoadPart::Settings, "QMK settings" },
            { LoadPart::Colours, "Layer colours" },
        };

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Load");
        for (const Part& part : c_Parts)
        {
            const size_t count = CountOf(m_Changes, part.bit);
            ImGui::SameLine();
            ImGui::BeginDisabled(count == 0);
            bool on = (m_Parts & part.bit) != 0;
            if (ImGui::Checkbox((std::string(part.name) + " (" + std::to_string(count) + ")").c_str(), &on))
            {
                m_Parts = static_cast<uint8_t>(on ? (m_Parts | part.bit) : (m_Parts & ~part.bit));
                Refresh();
            }
            ImGui::EndDisabled();
        }

        DrawColourChoice();

        // What the board shows of the colours, to see them before they are loaded.
        if (m_File.layerColours && (m_Parts & LoadPart::Colours))
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Board shows");
            ImGui::SameLine();
            if (ImGui::RadioButton("the colours in the file", !m_ShowKeyboardColours))
                m_ShowKeyboardColours = false;
            ImGui::SameLine();
            ImGui::BeginDisabled(!m_Board.layout.layerColours);
            if (ImGui::RadioButton("the colours on the keyboard now", m_ShowKeyboardColours))
                m_ShowKeyboardColours = true;
            ImGui::EndDisabled();
            ImGui::SameLine(0.0f, 24.0f);
        }

        ImGui::AlignTextToFramePadding();
        ColouredText(PanelColour::Muted, "or");
        const auto choose = [this](const char* label, uint8_t parts)
        {
            ImGui::SameLine();
            if (ImGui::SmallButton(label))
            {
                m_Parts = parts;
                Refresh();
            }
        };
        choose("everything", LoadPart::All);
        choose("only the keymap", LoadPart::Keymap);
        choose("only the layer colours", LoadPart::Colours);
        ImGui::Separator();
    }

    // Under the lines: what is not loaded, and why; the lock; what a .vil does not hold.
    void SavedLayoutReview::DrawSays()
    {
        ImGui::PushTextWrapPos(0.0f);

        if (IsOtherKeyboard() && m_Stage != Stage::Asking)
            ColouredText(PanelColour::Warning, "Saved from another keyboard -- loaded as you asked; what does not fit "
                                               "this one is left out.");
        for (const std::string& reason : m_Changes.leftOut)
            ColouredText(PanelColour::Warning, "Left out: %s.", reason.c_str());

        const size_t unreadable = m_File.unreadableKeys.size() + m_File.unreadable.size();
        if (unreadable > 0)
        {
            std::vector<std::string> what;
            if (!m_File.unreadableKeys.empty())
                what.push_back(Plural(m_File.unreadableKeys.size(), "key", "keys") + ", outlined");
            for (const std::string& part : m_File.unreadable)
                what.push_back(part);
            ColouredText(PanelColour::Warning, "Nazg cannot read %s: %s -- left as the board has %s.",
                         unreadable == 1 ? "one value" : "some values", JoinNames(what).c_str(),
                         unreadable == 1 ? "it" : "them");
        }

        // The palette is shared: loaded, it recolours layers that are not; left out, it recolours the file's.
        if (m_Stage == Stage::Review && m_File.layerColours && m_Board.layout.layerColours && (m_Parts & LoadPart::Colours))
        {
            const std::vector<size_t> affected = LayersChangedByPalette(*m_Board.layout.layerColours, m_Shown);
            if (!affected.empty())
            {
                std::vector<std::string> names;
                for (size_t layer : affected)
                    names.push_back(std::to_string(layer));
                ColouredText(PanelColour::Warning, "The palette's new colours also change %s %s, which you are not loading.",
                             affected.size() == 1 ? "layer" : "layers", JoinNames(names).c_str());
            }
            if (!m_ColourPalette && !m_Changes.colourPalette.empty() && !m_Shown.colourLayers.empty())
                ColouredText(PanelColour::Warning, "Without the palette, the layers you load use the keyboard's own colours for the "
                                                   "file's entries: they will not look as in the file.");
        }

        // What is left out stays as the keyboard has it, so the keyboard stops matching the file.
        if (const std::string behind = LeftBehind(); !behind.empty())
        {
            if (m_Stage == Stage::Written && m_Failure.empty())
                ColouredText(PanelColour::Warning, "Not loaded: %s. The keyboard now differs from %s: if it is saved over that "
                                                   "file, the file loses %s. Save it under a new name.",
                             behind.c_str(), m_FileName.c_str(), behind.c_str());
            else if (m_Stage == Stage::Review)
                ColouredText(PanelColour::Muted, "Left out: %s. It stays as the keyboard has it, so the keyboard will differ from %s: "
                                                 "save it under a new name afterwards, not over the file.",
                             behind.c_str(), m_FileName.c_str());
        }

        if (m_Stage == Stage::Review && IsLocked() && NeedsUnlock())
            ColouredText(PanelColour::Warning, "The keyboard is locked: Vial refuses macros, and stores Boot as nothing, "
                                               "until it is unlocked -- Apply asks for its unlock keys first.");

        if (m_Stage == Stage::Written)
            for (const std::string& part : m_Progress.notKept)
                ColouredText(PanelColour::Warning, "Not kept by the board: %s.", part.c_str());
        else if (m_Stage == Stage::Review && m_Changes.IsEmpty())
            ColouredText(PanelColour::Muted, "Nothing to write: the board already holds what this file can load.");
        else if (m_Stage == Stage::Review && m_Shown.IsEmpty())
            ColouredText(PanelColour::Muted, "Nothing is chosen to load: tick a part above.");
        else if (m_Stage != Stage::Written && m_File.format == SavedLayoutFormat::Via)
            ColouredText(PanelColour::Muted, "Nothing is written before Apply, and only what differs is. A file saved by "
                                             "VIA holds the keymap, knobs and macros only.");
        else if (m_Stage != Stage::Written)
            ColouredText(PanelColour::Muted, "Nothing is written before Apply, and only what differs is. Lighting, Audio "
                                             "and the board's own menus are not in a .vil file.");

        ImGui::PopTextWrapPos();
    }

    // Asked as Vial asks (Rico, 2026-10-18): the UID names a model, so another one is most likely
    // another keyboard.
    void SavedLayoutReview::DrawQuestion()
    {
        if (!ImGui::IsPopupOpen(c_Question))
            ImGui::OpenPopup(c_Question);
        ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30.0f, 0.0f));
        if (!ImGui::BeginPopupModal(c_Question, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;

        ImGui::PushTextWrapPos(0.0f);
        if (m_File.format == SavedLayoutFormat::Via)
            ImGui::Text("%s was saved by VIA from another keyboard: %04X:%04X, this one is %04X:%04X.", m_FileName.c_str(),
                        m_File.vendorId.value_or(0), m_File.productId.value_or(0), m_VendorId, m_ProductId);
        else if (m_File.uid && m_Board.layout.uid)
            ImGui::Text("%s was saved from another keyboard: its Vial ID is %s, this one's %s. The ID names a keyboard "
                        "model, so this is most likely a different model.",
                        m_FileName.c_str(), Uid(*m_File.uid).c_str(), Uid(*m_Board.layout.uid).c_str());
        else if (m_File.uid || m_Board.layout.uid)
            ImGui::Text("%s was saved from a %s keyboard, and this one is a %s keyboard.", m_FileName.c_str(),
                        m_File.uid ? "Vial" : "VIA", m_Board.layout.uid ? "Vial" : "VIA");
        else
            ImGui::Text("%s was saved from another keyboard: %04X:%04X, this one is %04X:%04X.", m_FileName.c_str(),
                        m_File.vendorId.value_or(0), m_File.productId.value_or(0), m_VendorId, m_ProductId);
        ImGui::Spacing();
        ColouredText(PanelColour::Muted, "Nothing is written yet: Nazg shows what would change, and leaves out what does "
                                         "not fit.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();

        if (ImGui::Button("Cancel"))
        {
            m_Action.cancel = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Load anyway"))
        {
            m_Stage = Stage::Review;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
