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
}

int main()
{
    ConfigureCrtReporting();

    TestRead();
    TestRefused();

    return TestResult();
}
