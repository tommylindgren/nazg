// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the layer colours in a saved layout (layer-colours.md): kept in a .vil's own "nazg" object, compared with
// the board, written to it and read back, and the parts of a file a user may load by themselves.
//
// THE BYTES TO THE BOARD ARE THE FIRMWARE'S SOURCE, not a board's: the colours command was never run.
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "adapters/vial/NazgVialSavedLayout.h"
#include "board/NazgSavedLayoutTransfer.h"

#include "FakeDeviceChannel.h"
#include "TestSupport.h"

#include <stdexcept>
#include <string>
#include <vector>

namespace qmk = nazg::qmk;
namespace vial = nazg::vial;

using nazg::Keycode;
using nazg::NamedKey;
using nazg::SavedLayerColours;
using nazg::Task;

namespace
{
    template <typename T>
    T Run(Task<T> task)
    {
        if (!task.IsDone())
            throw std::logic_error("the call did not complete synchronously");
        return task.TakeResult();
    }

    void Run(Task<void> task)
    {
        if (!task.IsDone())
            throw std::logic_error("the call did not complete synchronously");
        task.TakeResult();
    }

    // Two layers of six LEDs and a palette of sixteen, the first entries set, the rest dark.
    SavedLayerColours SampleColours(uint8_t paletteEntry3Hue = 0, uint8_t ledOfLayer1 = 4)
    {
        SavedLayerColours colours;
        colours.palette.assign(16, { 0, 0, 0 });
        colours.palette[0] = { 21, 255, 255 };
        colours.palette[3] = { paletteEntry3Hue, 200, 255 };
        colours.table      = { { 0, 0, 3, 3, 14, 14 }, { 0, 3, 3, ledOfLayer1, 14, 14 } };
        colours.enabled    = true;
        return colours;
    }

    // A board of 2 by 2 cells with the module, holding SampleColours().
    struct Fixture
    {
        nazg::Keyboard      keyboard;
        nazg::BoardContents board;
    };

    Fixture MakeBoard()
    {
        nazg::via::KeyboardDefinition definition;
        definition.matrixRows    = 2;
        definition.matrixColumns = 2;
        for (uint8_t row = 0; row < 2; ++row)
            for (uint8_t column = 0; column < 2; ++column)
            {
                nazg::via::DefinitionKey key;
                key.row    = row;
                key.column = column;
                key.x      = column;
                key.y      = row;
                definition.keys.push_back(key);
            }
        nazg::Keymap keymap(2, 2, 2);
        keymap.Set(0, 0, 0, NamedKey{ "KC_A" });
        Fixture fixture{ nazg::BuildKeyboard(definition, keymap, 0, qmk::KeycodeVersion::V0_0_7), {} };
        fixture.keyboard.report.isVial          = true;
        fixture.keyboard.report.vialProtocol    = 6;
        fixture.keyboard.report.hasLayerColours = true;

        nazg::SavedLayout& layout = fixture.board.layout;
        layout.vialProtocol       = 6;
        layout.keycodeVersion     = qmk::KeycodeVersion::V0_0_7;
        layout.keymap.assign(2, std::vector<std::vector<std::optional<Keycode>>>(2, std::vector<std::optional<Keycode>>(2)));
        for (uint8_t layer = 0; layer < 2; ++layer)
            for (uint8_t row = 0; row < 2; ++row)
                for (uint8_t column = 0; column < 2; ++column)
                    layout.keymap[layer][row][column] = keymap.At(layer, row, column);
        layout.layerColours = SampleColours();
        return fixture;
    }

    void TestFile()
    {
        std::printf("the colours in a .vil\n");

        nazg::SavedLayout layout = MakeBoard().board.layout;
        layout.vendorId          = 0x8D1D;
        layout.productId         = 0x9D9D;
        const std::string text   = vial::WriteSavedLayout(layout);
        Check(text.find("\"layer_colours\"") != std::string::npos, "written, in Nazg's own object");
        Check(text.find("\"layer_colours\"") > text.find("\"nazg\""), "and nowhere else in the file");

        const nazg::SavedLayout back = vial::ReadSavedLayout(text, qmk::KeycodeVersion::V0_0_7);
        Check(back.layerColours.has_value() && *back.layerColours == SampleColours(), "read back the same");

        // The LED map travels with them, whole or not at all.
        {
            nazg::SavedLayout withMap = layout;
            withMap.layerColours->ledMatrix = { { 0xFF, 0, 1 }, { 2, 3, 0xFF } };
            withMap.layerColours->ledFlags  = { 4, 4, 4, 2 };
            const nazg::SavedLayout mapBack = vial::ReadSavedLayout(vial::WriteSavedLayout(withMap), qmk::KeycodeVersion::V0_0_7);
            Check(mapBack.layerColours && mapBack.layerColours->ledMatrix == withMap.layerColours->ledMatrix &&
                      mapBack.layerColours->ledFlags == withMap.layerColours->ledFlags,
                  "the LED map is written and read back");
            Check(back.layerColours && back.layerColours->ledMatrix.empty(), "a file with no map reads none");

            std::string half = vial::WriteSavedLayout(withMap);
            if (const size_t at = half.find("\"led_flags\""); at != std::string::npos)
                half.replace(at, std::string("\"led_flags\"").size(), "\"led_flaggs\"");
            const nazg::SavedLayout halfBack = vial::ReadSavedLayout(half, qmk::KeycodeVersion::V0_0_7);
            Check(halfBack.layerColours && halfBack.layerColours->ledMatrix.empty() && halfBack.layerColours->ledFlags.empty(),
                  "a map without its flags is not kept");
        }
        Check(back.unreadable.empty(), "with nothing unreadable");

        layout.layerColours.reset();
        const std::string without = vial::WriteSavedLayout(layout);
        Check(without.find("layer_colours") == std::string::npos, "a board without the module writes none");
        Check(!vial::ReadSavedLayout(without, qmk::KeycodeVersion::V0_0_7).layerColours.has_value(), "and a file without them reads none");

        // What Nazg does not write: said, and the rest of the file read as ever.
        const auto readWith = [&](const std::string& colours)
        {
            std::string edited = text;
            const size_t at    = edited.find("\"layer_colours\":");
            const size_t end   = edited.find("}", edited.find("\"enabled\"", at)) + 1;
            edited.replace(at, end - at, "\"layer_colours\":" + colours);
            return vial::ReadSavedLayout(edited, qmk::KeycodeVersion::V0_0_7);
        };
        const nazg::SavedLayout badIndex = readWith(R"({"palette":[[1,2,3]],"table":[[0,1]]})");
        Check(!badIndex.layerColours && badIndex.unreadable.size() == 1 && badIndex.unreadable[0] == "the layer colours",
              "an entry outside the palette is unreadable");
        Check(!readWith(R"({"palette":[[1,2,300]],"table":[[0]]})").layerColours, "a value over 255 is");
        Check(!readWith(R"({"palette":[[1,2]],"table":[[0]]})").layerColours, "a colour of two numbers is");
        Check(!readWith(R"("red")").layerColours, "text instead of an object is");
        Check(!badIndex.keymap.empty(), "and the keymap is still read");
    }

    void TestCompare()
    {
        std::printf("what the colours in a file change\n");

        const Fixture fixture = MakeBoard();
        Check(nazg::CompareWithBoard(fixture.board, fixture.board.layout, fixture.keyboard).IsEmpty(),
              "the board's own colours change nothing");

        nazg::SavedLayout file = fixture.board.layout;
        file.layerColours      = SampleColours(99, 5);   // palette entry 3 and layer 1's fourth LED differ
        file.layerColours->enabled = false;
        const nazg::LayoutChanges changes = nazg::CompareWithBoard(fixture.board, file, fixture.keyboard);
        Check(changes.colourPalette == std::vector<size_t>{ 3 }, "the palette entry that differs");
        Check(changes.colourLayers == std::vector<size_t>{ 1 }, "the layer that differs, and only it");
        Check(changes.colourEnabled == std::optional<bool>(false), "the switch");
        Check(changes.Count() == 3 && !changes.NeedsUnlock(file), "three writes, and none needs the unlock");

        // A file with none leaves the colours alone.
        nazg::SavedLayout plain = fixture.board.layout;
        plain.layerColours.reset();
        Check(nazg::CompareWithBoard(fixture.board, plain, fixture.keyboard).IsEmpty(), "a file without colours changes none");

        // A board that cannot take them.
        Fixture bare = MakeBoard();
        bare.board.layout.layerColours.reset();
        const nazg::LayoutChanges lacking = nazg::CompareWithBoard(bare.board, file, bare.keyboard);
        Check(lacking.colourLayers.empty() && lacking.leftOut.size() == 1 &&
                  lacking.leftOut[0] == "the file's layer colours: this keyboard has no layer colours module",
              "a board with no module leaves them out, and says why");

        // Another size.
        nazg::SavedLayout other = fixture.board.layout;
        other.layerColours->table.push_back({ 0, 0, 0, 0, 0, 0 });
        const nazg::LayoutChanges bigger = nazg::CompareWithBoard(fixture.board, other, fixture.keyboard);
        Check(bigger.colourLayers.empty() && bigger.leftOut.size() == 1, "colours for more layers than the board has are left out");
    }

    void TestParts()
    {
        std::printf("the parts of a file\n");

        Fixture fixture = MakeBoard();
        nazg::SavedLayout file = fixture.board.layout;
        file.keymap[1][0][1]   = Keycode{ NamedKey{ "KC_B" } };
        file.layerColours      = SampleColours(99, 5);
        const nazg::LayoutChanges all = nazg::CompareWithBoard(fixture.board, file, fixture.keyboard);
        Check(all.keys.size() == 1 && all.colourLayers.size() == 1, "a file that changes a key and the colours");

        using namespace nazg::LoadPart;
        Check(nazg::CountOf(all, Keymap) == 1 && nazg::CountOf(all, Colours) == 2 && nazg::CountOf(all, Macros) == 0,
              "counted by part: the key, the palette entry and the layer");
        Check(all.Count() == nazg::CountOf(all, All), "and the parts add up to the whole");

        const nazg::LayoutChanges onlyColours = nazg::OnlyParts(all, Colours);
        Check(onlyColours.keys.empty() && onlyColours.colourLayers.size() == 1 && onlyColours.Count() == 2, "only the colours");
        const nazg::LayoutChanges onlyKeymap = nazg::OnlyParts(all, Keymap);
        Check(onlyKeymap.keys.size() == 1 && onlyKeymap.colourLayers.empty() && onlyKeymap.colourPalette.empty() &&
                  !onlyKeymap.colourEnabled && onlyKeymap.Count() == 1,
              "only the keymap");
        Check(nazg::OnlyParts(all, All).Count() == all.Count(), "everything");
        Check(nazg::OnlyParts(all, 0).IsEmpty(), "nothing");
    }

    void TestChoosingLayers()
    {
        std::printf("choosing which layers' colours to load\n");

        // The board holds SampleColours(); the file differs in palette entry 3 and in both layers.
        Fixture fixture        = MakeBoard();
        nazg::SavedLayout file = fixture.board.layout;
        file.layerColours      = SampleColours(99, 5);
        file.layerColours->table[0][0] = 7;   // layer 0 differs too
        const nazg::LayoutChanges all = nazg::CompareWithBoard(fixture.board, file, fixture.keyboard);
        Check(all.colourLayers == std::vector<size_t>({ 0, 1 }) && all.colourPalette == std::vector<size_t>({ 3 }),
              "the file changes both layers and a palette entry");

        nazg::ColourChoice onlyLayer0;
        onlyLayer0.layers = 0x1;
        const nazg::LayoutChanges chosen = nazg::OnlyChosen(all, nazg::LoadPart::All, onlyLayer0);
        Check(chosen.colourLayers == std::vector<size_t>({ 0 }) && chosen.colourPalette == std::vector<size_t>({ 3 }),
              "only layer 0 chosen: layer 1 is left out, the palette stays");
        Check(nazg::CountOf(chosen, nazg::LoadPart::Colours) == 2 + (chosen.colourEnabled ? 1 : 0), "and counted so");

        nazg::ColourChoice noPalette;
        noPalette.palette = false;
        Check(nazg::OnlyChosen(all, nazg::LoadPart::All, noPalette).colourPalette.empty() &&
                  nazg::OnlyChosen(all, nazg::LoadPart::All, noPalette).colourLayers.size() == 2,
              "without the palette, the layers are still loaded");
        Check(nazg::OnlyChosen(all, nazg::LoadPart::Keymap, onlyLayer0).colourLayers.empty(), "a part not chosen takes its colours with it");
        Check(nazg::ColourChoice{}.HasLayer(0) && nazg::ColourChoice{}.HasLayer(31) && !onlyLayer0.HasLayer(1), "every layer by default");

        // What the keyboard would hold.
        const SavedLayerColours after = nazg::ColoursAfter(*fixture.board.layout.layerColours, *file.layerColours, chosen);
        Check(after.palette == file.layerColours->palette, "the palette is the file's");
        Check(after.table[0] == file.layerColours->table[0], "layer 0 is the file's");
        Check(after.table[1] == fixture.board.layout.layerColours->table[1], "layer 1 is as the keyboard has it");
        Check(after.enabled == fixture.board.layout.layerColours->enabled || chosen.colourEnabled, "and the switch as chosen");

        // The palette changes layer 1 too, which is not loaded: it uses entry 3.
        Check(nazg::LayersChangedByPalette(*fixture.board.layout.layerColours, chosen) == std::vector<size_t>({ 1 }),
              "layer 1, not loaded, still changes with the palette: it is named");
        Check(nazg::LayersChangedByPalette(*fixture.board.layout.layerColours, nazg::OnlyChosen(all, nazg::LoadPart::All, noPalette)).empty(),
              "none when the palette is not loaded");
        Check(nazg::LayersChangedByPalette(*fixture.board.layout.layerColours, all).empty(), "none when every layer is loaded");
    }

    void TestLedMapOfAFile()
    {
        std::printf("the LED map a file carries\n");

        // Two matrix rows of three, six LEDs: 0, 1 and 5 underglow, 2 to 4 keys.
        SavedLayerColours colours = SampleColours();
        colours.ledMatrix         = { { 2, 0xFF, 3 }, { 4, 0xFF, 0xFF } };
        colours.ledFlags          = { 2, 2, 4, 4, 4, 2 };

        const nazg::layercolours::LedMap map = nazg::LedMapOf(colours);
        Check(map.LedAt(0, 0) == 2 && map.LedAt(0, 2) == 3 && map.LedAt(1, 0) == 4, "a key's LED, as the file says");
        Check(!map.LedAt(0, 1).has_value() && !map.LedAt(5, 5).has_value(), "no LED where the file has none, nor outside it");
        Check(map.UnderglowLeds() == std::vector<uint8_t>({ 0, 1, 5 }), "and the underglow, as for the board's own map");

        // A file saved before the map was kept, or by a board that would not say.
        Check(nazg::LedMapOf(SampleColours()).matrix.empty(), "a file without a map gives an empty one");

        // It travels with the colours through a .vil.
        nazg::SavedLayout layout = MakeBoard().board.layout;
        layout.layerColours      = colours;
        const nazg::SavedLayout back = vial::ReadSavedLayout(vial::WriteSavedLayout(layout), qmk::KeycodeVersion::V0_0_7);
        Check(back.layerColours && nazg::LedMapOf(*back.layerColours).LedAt(1, 0) == 4 &&
                  nazg::LedMapOf(*back.layerColours).UnderglowLeds() == std::vector<uint8_t>({ 0, 1, 5 }),
              "read back from the file");
    }

    // The firmware's own reply, as the protocol test scripts it.
    void TestWrite()
    {
        std::printf("writing the colours\n");

        const Fixture fixture = MakeBoard();
        nazg::SavedLayout file = fixture.board.layout;
        file.layerColours      = SampleColours(99, 5);
        file.layerColours->enabled = false;
        const nazg::LayoutChanges changes = nazg::CompareWithBoard(fixture.board, file, fixture.keyboard);

        FakeDeviceChannel channel;
        vial::Protocol    protocol(channel);

        // Info: 2 layers, 6 LEDs, 16 palette entries, lit by layer, a 2 by 2 matrix.
        channel.Reply({ 0xB0, 0x00, 0x00, 1, 2, 6, 16, 1, 2, 2 });
        // The palette whole, in two reports, written and then read.
        channel.Reply({ 0xB0, 0x02, 0x00, 0, 8 });
        channel.Reply({ 0xB0, 0x02, 0x00, 8, 8 });
        for (uint8_t start : { 0, 8 })
        {
            std::vector<uint8_t> reply{ 0xB0, 0x01, 0x00, start, 8 };
            for (uint8_t entry = start; entry < start + 8; ++entry)
                reply.insert(reply.end(), file.layerColours->palette[entry].begin(), file.layerColours->palette[entry].end());
            channel.Reply(reply);
        }
        // Layer 1: written and read.
        channel.Reply({ 0xB0, 0x04, 0x00, 1, 0, 6 });
        {
            std::vector<uint8_t> reply{ 0xB0, 0x03, 0x00, 1, 0, 6 };
            reply.insert(reply.end(), file.layerColours->table[1].begin(), file.layerColours->table[1].end());
            channel.Reply(reply);
        }
        // The switch: set, and the information asked again.
        channel.Reply({ 0xB0, 0x05, 0x00, 0 });
        channel.Reply({ 0xB0, 0x00, 0x00, 1, 2, 6, 16, 0, 2, 2 });

        nazg::WriteProgress progress;
        Run(nazg::WriteChanges(protocol, fixture.keyboard, fixture.board, file, changes, progress));
        Check(progress.done == 3 && progress.total == 3, "three writes done");
        Check(progress.notKept.empty() && progress.left.IsEmpty(), "each kept, and nothing left to change");

        std::vector<uint8_t> subs;
        for (const std::vector<uint8_t>& request : channel.Requests())
            subs.push_back(request[1]);
        Check(subs == std::vector<uint8_t>({ 0x00, 0x02, 0x02, 0x01, 0x01, 0x04, 0x03, 0x05, 0x00 }),
              "the order: information, palette written then read, the layer, the switch");
        // Layer 1 as the file has it: its fourth LED is 5.
        const std::vector<uint8_t>& layerWrite = channel.RequestAt(5);
        Check(layerWrite[2] == 1 && layerWrite[3] == 0 && layerWrite[4] == 6 && layerWrite[8] == 5, "the layer written whole, as the file has it");

        // A board that kept something else.
        FakeDeviceChannel other;
        vial::Protocol    otherProtocol(other);
        other.Reply({ 0xB0, 0x00, 0x00, 1, 2, 6, 16, 1, 2, 2 });
        other.Reply({ 0xB0, 0x02, 0x00, 0, 8 });
        other.Reply({ 0xB0, 0x02, 0x00, 8, 8 });
        for (uint8_t start : { 0, 8 })
        {
            std::vector<uint8_t> reply{ 0xB0, 0x01, 0x00, start, 8 };
            reply.resize(reply.size() + 24, 0);   // the old palette, as if the write was ignored
            other.Reply(reply);
        }
        other.Reply({ 0xB0, 0x04, 0x00, 1, 0, 6 });
        other.Reply({ 0xB0, 0x03, 0x00, 1, 0, 6, 0, 0, 0, 0, 0, 0 });
        other.Reply({ 0xB0, 0x05, 0x00, 0 });
        other.Reply({ 0xB0, 0x00, 0x00, 1, 2, 6, 16, 1, 2, 2 });
        nazg::WriteProgress kept;
        Run(nazg::WriteChanges(otherProtocol, fixture.keyboard, fixture.board, file, changes, kept));
        Check(kept.notKept.size() == 3, "palette, layer and switch not kept: each is said");
        Check(!kept.left.IsEmpty(), "and what is left is what still differs");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestFile();
    TestCompare();
    TestParts();
    TestChoosingLayers();
    TestLedMapOfAFile();
    TestWrite();

    return TestResult();
}
