#pragma once

#include "archipelago.hpp"
#include "raylib.h"
#include "themes.hpp"
#include <cstddef>
#include <vector>

inline constexpr int kDefaultBakeScale = 8; // 1 world px/texel (2x2 buffer px)

inline Color ElevationToTropicalColor(float h)
{
    const theme::Palette &p = theme::Active();
    if (h < ArchipelagoConfig::kDeepMax)
        return p.deep;
    if (h < ArchipelagoConfig::kMidMax)
        return p.mid;
    if (h < ArchipelagoConfig::kShallowsMax)
        return p.shallows;
    if (h < ArchipelagoConfig::kFoamMax)
        return p.foam;
    if (h < ArchipelagoConfig::kSandMax)
        return p.sand;
    return p.grass;
}

inline Texture2D BakeArchipelagoTexture(const Archipelago &map, int bakeScale = kDefaultBakeScale)
{
    static_assert(sizeof(Color) == 4, "Raylib Color must be 4-byte RGBA");

    const int scale = (bakeScale < 1) ? 1 : bakeScale;
    const int texW = map.cfg.gridW * scale;
    const int texH = map.cfg.gridH * scale;
    const float texelSize = map.cfg.cellSize / static_cast<float>(scale);

    std::vector<Color> pixels(static_cast<std::size_t>(texW) * texH);
    for (int ty = 0; ty < texH; ++ty)
    {
        const float wy = (static_cast<float>(ty) + 0.5f) * texelSize;
        const std::size_t row = static_cast<std::size_t>(ty) * texW;
        for (int tx = 0; tx < texW; ++tx)
        {
            const float wx = (static_cast<float>(tx) + 0.5f) * texelSize;
            pixels[row + tx] = ElevationToTropicalColor(map.SampleElevation(wx, wy));
        }
    }

    Image img{};
    img.data = pixels.data();
    img.width = texW;
    img.height = texH;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;

    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_POINT);
    return tex;
}

inline void DrawArchipelago(const Texture2D &tex, const Archipelago &map)
{
    const Rectangle src = {
        0.0f,
        0.0f,
        static_cast<float>(tex.width),
        static_cast<float>(tex.height)};
    const Rectangle dst = {0.0f, 0.0f, map.WorldWidth(), map.WorldHeight()};
    DrawTexturePro(tex, src, dst, {0.0f, 0.0f}, 0.0f, WHITE);
}
