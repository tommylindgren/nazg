// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the layer colours module an offline board answers with (offline/NazgOfflineLayerColours.h): the 0xB0 commands
// as the firmware's layer_colours.c serves them, over the Halcyon Elora's LED map -- the Info it gives, the map and
// flags, a palette entry and a layer written and read back, a bad argument refused -- and that only the Elora has it.
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "offline/NazgOfflineLayerColours.h"

#include "TestSupport.h"

#include <vector>

namespace offline = nazg::offline;

namespace
{
    constexpr uint64_t c_EloraUid = 0xBAF03FEAB172C091ull;

    std::vector<uint8_t> Report(std::initializer_list<uint8_t> bytes)
    {
        std::vector<uint8_t> data(bytes);
        data.resize(32, 0);
        return data;
    }

    void TestOnlyKnownBoards()
    {
        std::printf("which boards have it\n");
        Check(offline::LayerColoursModule::For(c_EloraUid, 8, 12, 7, std::nullopt).has_value(), "the Elora has it");
        Check(!offline::LayerColoursModule::For(0x1122334455667788ull, 8, 12, 7, std::nullopt).has_value(),
              "another board does not");
        Check(!offline::LayerColoursModule::For(c_EloraUid, 8, 4, 12, std::nullopt).has_value(),
              "nor the Elora's UID on another matrix");
    }

    void TestReading()
    {
        std::printf("info, map and flags\n");
        auto module = offline::LayerColoursModule::For(c_EloraUid, 8, 12, 7, std::nullopt);

        std::vector<uint8_t> info = Report({ 0xB0, 0x00 });
        Check(!module->Handle(info), "reading changes nothing");
        Check(info[0] == 0xB0 && info[2] == 0 && info[3] == 1 && info[4] == 8 && info[5] == 74 && info[6] == 16 &&
                  info[7] == 0 && info[8] == 12 && info[9] == 7,
              "Info: format 1, 8 layers, 74 LEDs, 16 colours, switched off, 12 x 7");

        std::vector<uint8_t> row = Report({ 0xB0, 0x06, 3 });
        module->Handle(row);
        Check(row[2] == 0 && row[3] == 3 && row[4] == 7 && row[5] == 11 && row[6] == 13 && row[11] == 18,
              "the map's row 3 names LEDs 11, 13, 14 ... 18");
        std::vector<uint8_t> empty = Report({ 0xB0, 0x06, 5 });
        module->Handle(empty);
        Check(empty[5] == 0xFF && empty[11] == 0xFF, "a row with no LEDs is all 0xFF");

        std::vector<uint8_t> flags = Report({ 0xB0, 0x07, 0, 8 });
        module->Handle(flags);
        Check(flags[5] == 2 && flags[10] == 2 && flags[11] == 4 && flags[12] == 4, "LEDs 0-5 are underglow, 6 on keys");

        std::vector<uint8_t> table = Report({ 0xB0, 0x03, 0, 0, 3 });
        module->Handle(table);
        Check(table[6] == 14 && table[7] == 14 && table[8] == 14, "every LED starts on the dark entry");
    }

    void TestWriting()
    {
        std::printf("written and read back\n");
        auto module = offline::LayerColoursModule::For(c_EloraUid, 8, 12, 7, std::nullopt);

        std::vector<uint8_t> palette = Report({ 0xB0, 0x02, 4, 1, 10, 20, 30 });
        Check(module->Handle(palette) && palette[2] == 0, "a palette entry written");
        std::vector<uint8_t> back = Report({ 0xB0, 0x01, 4, 1 });
        module->Handle(back);
        Check(back[5] == 10 && back[6] == 20 && back[7] == 30, "and read back");

        std::vector<uint8_t> layer = Report({ 0xB0, 0x04, 2, 6, 2, 4, 5 });
        Check(module->Handle(layer) && layer[2] == 0, "two LEDs of layer 2 written");
        std::vector<uint8_t> read = Report({ 0xB0, 0x03, 2, 6, 3 });
        module->Handle(read);
        Check(read[6] == 4 && read[7] == 5 && read[8] == 14, "and read back, the next one untouched");

        std::vector<uint8_t> same = Report({ 0xB0, 0x04, 2, 6, 2, 4, 5 });
        Check(!module->Handle(same), "the same again changes nothing");

        std::vector<uint8_t> bad = Report({ 0xB0, 0x04, 9, 0, 1, 1 });
        Check(!module->Handle(bad) && bad[2] == 1, "a layer past the last is refused");

        std::vector<uint8_t> enable = Report({ 0xB0, 0x05, 1 });
        Check(module->Handle(enable) && enable[3] == 1, "switched on");

        const nazg::SavedLayerColours saved = module->ToSaved();
        Check(saved.enabled == true && saved.table[2][6] == 4 && saved.palette[4][0] == 10, "and the file's colours follow");

        auto again = offline::LayerColoursModule::For(c_EloraUid, 8, 12, 7, saved);
        Check(again && again->ToSaved() == saved, "opened again from them, the same");

        std::vector<uint8_t> unknown = Report({ 0xB0, 0x55 });
        module->Handle(unknown);
        Check(unknown[0] == 0xFF, "an id it does not know is answered as unhandled");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestOnlyKnownBoards();
    TestReading();
    TestWriting();

    return TestResult();
}
