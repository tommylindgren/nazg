// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgXzStore.h"

#include <algorithm>
#include <array>

namespace nazg
{
    namespace
    {
        // The CRC-32 XZ uses for its headers and index: IEEE 802.3's, as zlib's.
        uint32_t Crc32(const uint8_t* data, size_t size)
        {
            static const std::array<uint32_t, 256> c_Table = []
            {
                std::array<uint32_t, 256> table{};
                for (uint32_t index = 0; index < 256; ++index)
                {
                    uint32_t value = index;
                    for (int bit = 0; bit < 8; ++bit)
                        value = (value & 1u) ? (0xEDB88320u ^ (value >> 1)) : (value >> 1);
                    table[index] = value;
                }
                return table;
            }();

            uint32_t crc = 0xFFFFFFFFu;
            for (size_t index = 0; index < size; ++index)
                crc = c_Table[(crc ^ data[index]) & 0xFFu] ^ (crc >> 8);
            return crc ^ 0xFFFFFFFFu;
        }

        void PutLittleEndian32(std::vector<uint8_t>& out, uint32_t value)
        {
            for (int shift = 0; shift < 32; shift += 8)
                out.push_back(static_cast<uint8_t>(value >> shift));
        }

        // XZ's multibyte integer: seven bits at a time, the low ones first, the top bit set while more follow.
        void PutVarint(std::vector<uint8_t>& out, uint64_t value)
        {
            while (value >= 0x80)
            {
                out.push_back(static_cast<uint8_t>(value | 0x80));
                value >>= 7;
            }
            out.push_back(static_cast<uint8_t>(value));
        }

        void PadTo4(std::vector<uint8_t>& out, size_t from)
        {
            while ((out.size() - from) % 4 != 0)
                out.push_back(0);
        }

        // An uncompressed LZMA2 chunk holds up to 64 KiB.
        constexpr size_t c_ChunkMax = 65536;
    }

    std::vector<uint8_t> StoreXz(const std::vector<uint8_t>& data)
    {
        if (data.empty())
            return {};

        std::vector<uint8_t> out;

        // The stream header: the magic, the flags -- check type 0, none -- and the flags' CRC.
        const std::array<uint8_t, 2> flags{ 0x00, 0x00 };
        out.insert(out.end(), { 0xFD, '7', 'z', 'X', 'Z', 0x00 });
        out.insert(out.end(), flags.begin(), flags.end());
        PutLittleEndian32(out, Crc32(flags.data(), flags.size()));

        // The block header: twelve bytes -- size, no flags, the LZMA2 filter with one property byte (an 8 MiB
        // dictionary, which stored chunks never use), padding, the header's CRC.
        const size_t                 blockStart = out.size();
        const std::array<uint8_t, 8> header{ 0x02, 0x00, 0x21, 0x01, 0x16, 0x00, 0x00, 0x00 };
        out.insert(out.end(), header.begin(), header.end());
        PutLittleEndian32(out, Crc32(header.data(), header.size()));

        // The data, in chunks: the first resets the dictionary (control 1), the rest do not (2); 0 ends them.
        const size_t dataStart = out.size();
        for (size_t offset = 0; offset < data.size(); offset += c_ChunkMax)
        {
            const size_t size = std::min(c_ChunkMax, data.size() - offset);
            out.push_back(offset == 0 ? 0x01 : 0x02);
            out.push_back(static_cast<uint8_t>((size - 1) >> 8));
            out.push_back(static_cast<uint8_t>((size - 1) & 0xFF));
            out.insert(out.end(), data.begin() + static_cast<std::ptrdiff_t>(offset),
                       data.begin() + static_cast<std::ptrdiff_t>(offset + size));
        }
        out.push_back(0x00);
        const size_t unpaddedSize = out.size() - blockStart;   // header and data, with no padding and no check
        (void)dataStart;
        PadTo4(out, blockStart);

        // The index: one record, the block's unpadded and uncompressed sizes, padded, its CRC.
        const size_t indexStart = out.size();
        out.push_back(0x00);
        PutVarint(out, 1);
        PutVarint(out, unpaddedSize);
        PutVarint(out, data.size());
        PadTo4(out, indexStart);
        PutLittleEndian32(out, Crc32(out.data() + indexStart, out.size() - indexStart));
        const size_t indexSize = out.size() - indexStart;

        // The footer: the CRC of what follows it, the index's size in words less one, the flags, "YZ".
        std::vector<uint8_t> footer;
        PutLittleEndian32(footer, static_cast<uint32_t>(indexSize / 4 - 1));
        footer.insert(footer.end(), flags.begin(), flags.end());
        PutLittleEndian32(out, Crc32(footer.data(), footer.size()));
        out.insert(out.end(), footer.begin(), footer.end());
        out.insert(out.end(), { 'Y', 'Z' });
        return out;
    }
}
