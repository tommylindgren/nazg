// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the stored XZ stream (adapters/NazgXzStore.h): what it makes inflates, through the decoder the Vial loader
// uses, to what went in -- one chunk, several, and the edges between. The bytes were also checked once against
// Python's lzma module (`lzma.decompress`), which verifies every CRC the format has and minlzma does not.
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "adapters/NazgXz.h"
#include "adapters/NazgXzStore.h"

#include "TestSupport.h"

#include <cstdint>
#include <string>
#include <vector>

namespace
{
    std::vector<uint8_t> Pattern(size_t size)
    {
        std::vector<uint8_t> bytes(size);
        for (size_t i = 0; i < size; ++i)
            bytes[i] = static_cast<uint8_t>((i * 31 + (i >> 8) * 7 + 5) & 0xFF);
        return bytes;
    }

    bool RoundTrips(size_t size)
    {
        const std::vector<uint8_t> original = Pattern(size);
        const std::vector<uint8_t> stored   = nazg::StoreXz(original);
        try
        {
            return nazg::DecompressXz(stored, 1u << 24, "the test") == original;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    void TestShape()
    {
        std::printf("the stream\n");

        const std::vector<uint8_t> stored = nazg::StoreXz(Pattern(100));
        Check(stored.size() > 100 && stored[0] == 0xFD && stored[1] == '7' && stored[5] == 0x00,
              "it starts with XZ's magic");
        Check(stored[stored.size() - 2] == 'Y' && stored[stored.size() - 1] == 'Z', "and ends with its footer's");
        Check(stored.size() % 4 == 0, "a whole number of words, as the format asks");
        Check(nazg::StoreXz({}).empty(), "nothing in, nothing out");
    }

    void TestRoundTrip()
    {
        std::printf("what goes in comes out\n");

        for (const size_t size : { size_t(1), size_t(2), size_t(3), size_t(4), size_t(31), size_t(32), size_t(1000), size_t(25000),
                                   size_t(65535), size_t(65536), size_t(65537), size_t(131072), size_t(131073), size_t(200000) })
        {
            const std::string what = std::to_string(size) + " bytes";
            Check(RoundTrips(size), what.c_str());
        }
    }

    void TestRefused()
    {
        std::printf("what is cut is not inflated\n");

        std::vector<uint8_t> stored = nazg::StoreXz(Pattern(300));
        stored.resize(stored.size() / 2);
        bool refused = false;
        try
        {
            (void)nazg::DecompressXz(stored, 1u << 20, "the test");
        }
        catch (const std::exception&)
        {
            refused = true;
        }
        Check(refused, "half a stream throws");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestShape();
    TestRoundTrip();
    TestRefused();

    return TestResult();
}
