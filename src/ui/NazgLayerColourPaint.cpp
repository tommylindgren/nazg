// SPDX-License-Identifier: GPL-3.0-or-later

#include "NazgLayerColourPaint.h"

#include <algorithm>
#include <string>
#include <variant>

namespace nazg
{
    namespace
    {
        // Underglow's keys, under the board: a little smaller than a key, a unit apart.
        constexpr float c_GlowSize = 0.75f;
        constexpr float c_GlowGap  = 0.5f;
    }

    uint32_t PackedRgbOf(uint8_t hue, uint8_t saturation, uint8_t value) noexcept
    {
        const layercolours::Rgb rgb = layercolours::ToRgb({ hue, saturation, value });
        return (static_cast<uint32_t>(rgb.r) << 16) | (static_cast<uint32_t>(rgb.g) << 8) | rgb.b;
    }

    bool IsLitColour(uint32_t rgb) noexcept
    {
        return std::max({ (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF }) >= 40;
    }

    void PaintKey(BoardKey& key, uint32_t rgb)
    {
        if (IsLitColour(rgb))
        {
            key.fill        = KeyFill::Tint;
            key.tint        = rgb;
            key.keepFace    = true;
            key.keepLegends = true;
        }
        if (KeycapLegend* legend = std::get_if<KeycapLegend>(&key.legends))
        {
            legend->header = {};
            legend->hold   = {};
        }
    }

    std::vector<uint8_t> AddUnderglowKeys(BoardDescription& board, const layercolours::LedMap& map,
                                          const std::function<uint32_t(uint8_t led)>& rgbOf)
    {
        float minX = 1e9f, maxX = -1e9f, maxY = 0.0f;
        for (const BoardKey& key : board.keys)
            if (!key.geometry.decal)
            {
                minX = std::min(minX, key.geometry.x);
                maxX = std::max(maxX, key.geometry.x + key.geometry.width);
                maxY = std::max(maxY, key.geometry.y + key.geometry.height);
            }

        const std::vector<uint8_t> glow = map.UnderglowLeds();
        const size_t               half = (glow.size() + 1) / 2;
        for (size_t i = 0; i < glow.size(); ++i)
        {
            BoardKey key;
            key.geometry.width  = c_GlowSize;
            key.geometry.height = c_GlowSize;
            key.geometry.y      = maxY + c_GlowGap;
            key.geometry.x      = i < half ? minX + static_cast<float>(i) : maxX - static_cast<float>(glow.size() - i);
            key[LegendSlot::MiddleCentre].text = std::to_string(i < half ? i + 1 : i - half + 1);
            PaintKey(key, rgbOf(glow[i]));
            board.keys.push_back(std::move(key));
        }
        return glow;
    }
}
