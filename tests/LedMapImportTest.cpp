// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the LED map read from QMK's info.json (offline/NazgLedMapImport.h): the LEDs in order, each under a key by its
// matrix position or underglow, QMK's flags kept or made from that, and what is refused and why.
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "offline/NazgLedMapImport.h"

#include "TestSupport.h"

#include <string>
#include <vector>

namespace offline = nazg::offline;

namespace
{
    std::vector<uint8_t> Bytes(const std::string& text)
    {
        return std::vector<uint8_t>(text.begin(), text.end());
    }

    void TestRead()
    {
        std::printf("a map read\n");
        const offline::LedMapImport map = offline::ParseQmkLedMap(Bytes(R"({
            "keyboard_name": "Test",
            "rgb_matrix": { "layout": [
                { "matrix": [0, 0], "x": 0,  "y": 0, "flags": 4 },
                { "matrix": [0, 1], "x": 20, "y": 0 },
                { "matrix": [1, 2], "x": 40, "y": 10, "flags": 4 },
                { "x": 5, "y": 30, "flags": 2 },
                { "x": 9, "y": 30 }
            ] } })"),
                                                                  2, 3);
        Check(map.IsOk(), "an info.json with a layout is read");
        Check(map.flags == std::vector<uint8_t>({ 4, 4, 4, 2, 2 }), "the flags: the file's, else key or underglow by the matrix");
        Check(map.matrix.size() == 2 && map.matrix[0] == std::vector<uint8_t>({ 0, 1, 0xFF }) &&
                  map.matrix[1] == std::vector<uint8_t>({ 0xFF, 0xFF, 2 }),
              "the matrix: each position the LED under it, 0xFF where none");
    }

    void TestRefused()
    {
        std::printf("what is refused\n");
        Check(!offline::ParseQmkLedMap(Bytes("not json"), 2, 3).IsOk(), "text that is not JSON");
        Check(!offline::ParseQmkLedMap(Bytes(R"({"keyboard_name":"x"})"), 2, 3).IsOk(), "a file with no rgb_matrix.layout");
        Check(offline::ParseQmkLedMap(Bytes(R"({"keyboard_name":"x"})"), 2, 3).error.find("keyboard.json") != std::string::npos,
              "its refusal names keyboard.json too");
        Check(!offline::ParseQmkLedMap(Bytes(R"({"rgb_matrix":{"layout":[]}})"), 2, 3).IsOk(), "a layout of no LEDs");

        const offline::LedMapImport outside =
            offline::ParseQmkLedMap(Bytes(R"({"rgb_matrix":{"layout":[{"matrix":[5,0]}]}})"), 2, 3);
        Check(!outside.IsOk() && outside.error.find("another keyboard") != std::string::npos,
              "a position outside the board's matrix says the file is for another keyboard");

        Check(!offline::ParseQmkLedMap(Bytes(R"({"rgb_matrix":{"layout":[{"matrix":[0,0]},{"matrix":[0,0]}]}})"), 2, 3).IsOk(),
              "two LEDs at one position");
        Check(!offline::ParseQmkLedMap(Bytes(R"({"rgb_matrix":{"layout":[{"matrix":[0]}]}})"), 2, 3).IsOk(),
              "a position that is not a pair");
    }

    // splitkb's halcyon_overrides.c, as it stands: comments, preprocessor lines and all.
    const char* c_EloraSource = R"c(#ifdef RGB_MATRIX_ENABLE
#include "rgb_matrix.h"
led_config_t g_led_config = {
  {
    { NO_LED, 31, 32, 33, 34, 35, 36 },
    { NO_LED, 25, 26, 27, 28, 29, 30 },
    { NO_LED, 19, 20, 21, 22, 23, 24 },
    { 11, 13, 14, 15, 16, 17, 18 },
    { 6, 8, 9, 12, 10, 7, NO_LED },
    { NO_LED, NO_LED, NO_LED, NO_LED, NO_LED, NO_LED, NO_LED },
    { NO_LED, 68, 69, 70, 71, 72, 73 },
    { NO_LED, 62, 63, 64, 65, 66, 67 },
    { NO_LED, 56, 57, 58, 59, 60, 61 },
    { 48, 50, 51, 52, 53, 54, 55 },
    { 43, 45, 46, 49, 47, 44, NO_LED },
    { NO_LED, NO_LED, NO_LED, NO_LED, NO_LED, NO_LED, NO_LED },
  },
  { {75, 2}, {50, 1}, {14, 4}, {25, 45}, {58, 49}, {94, 53}, {94, 64}, {79, 61}, {65, 55}, {51, 52}, {36, 52}, {101, 52},
    {87, 49}, {72, 43}, {58, 40}, {43, 37}, {29, 40}, {14, 46}, {0, 46}, {72, 30}, {58, 27}, {43, 24}, {29, 27}, {14, 34},
    {0, 34}, {72, 18}, {58, 15}, {43, 12}, {29, 15}, {14, 21}, {0, 21}, {72, 6}, {48, 3}, {43, 0}, {29, 3}, {14, 9}, {0, 9},
    {149, 2}, {174, 1}, {210, 4}, {199, 45}, {166, 49}, {130, 53}, {130, 64}, {145, 61}, {159, 55}, {173, 52}, {188, 52},
    {123, 52}, {137, 49}, {152, 43}, {166, 40}, {181, 37}, {195, 40}, {210, 46}, {224, 46}, {152, 30}, {166, 27}, {181, 24},
    {195, 27}, {210, 34}, {224, 34}, {152, 18}, {166, 15}, {181, 12}, {195, 15}, {210, 21}, {224, 21}, {152, 6}, {166, 3},
    {181, 0}, {195, 3}, {210, 9}, {224, 9} },
  { 2, 2, 2, 2, 2, 2, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 2, 2, 2,
    2, 2, 2, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4 },
};
#endif
)c";

    void TestCSource()
    {
        std::printf("a g_led_config pasted from C source\n");
        const offline::LedMapImport map = offline::ParseQmkLedConfig(c_EloraSource, 12, 7);
        Check(map.IsOk(), "the Elora's own source is read");
        Check(map.flags.size() == 74 && map.flags[0] == 2 && map.flags[6] == 4 && map.flags[37] == 2 && map.flags[73] == 4,
              "74 LEDs, underglow and keys as the source has them");
        Check(map.matrix.size() == 12 && map.matrix[3][0] == 11 && map.matrix[4][3] == 12 && map.matrix[4][6] == 0xFF &&
                  map.matrix[0][0] == 0xFF && map.matrix[10][5] == 44,
              "the matrix: LED 11 at row 3, column 0 -- not in matrix order -- and 0xFF where there is none");

        const offline::LedMapImport named = offline::ParseQmkLedConfig(
            "led_config_t g_led_config = { { {0, NO_LED}, {1, 2} }, { {0,0},{1,1},{2,2} }, { LED_FLAG_UNDERGLOW, LED_FLAG_KEYLIGHT | LED_FLAG_MODIFIER, 4 } };",
            2, 2);
        Check(named.IsOk() && named.flags == std::vector<uint8_t>({ 2, 5, 4 }), "flag names are known, joined with |");

        Check(!offline::ParseQmkLedConfig("int main() {}", 12, 7).IsOk(), "text with no g_led_config");
        const offline::LedMapImport another = offline::ParseQmkLedConfig(c_EloraSource, 4, 7);
        Check(!another.IsOk() && another.error.find("another keyboard") != std::string::npos,
              "a matrix of another size says the paste is for another keyboard");
        Check(!offline::ParseQmkLedConfig("g_led_config = { { {0, 9} }, {}, { 4 } };", 1, 2).IsOk(), "an LED past the list of flags");
        Check(!offline::ParseQmkLedConfig("g_led_config = { { {0, 0} }, {}, { 4 } };", 1, 2).IsOk(), "one LED at two positions");
        Check(!offline::ParseQmkLedConfig("g_led_config = { { {WHAT} }, {}, { 4 } };", 1, 1).IsOk(), "a word it does not know");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestRead();
    TestRefused();
    TestCSource();

    return TestResult();
}
