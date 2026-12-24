#pragma once

#include "archipelago.hpp"
#include "raylib.h"
#include <cstddef>
#include <vector>

inline constexpr Color kJungleColor = {44, 112, 62, 255};
inline constexpr int kDefaultBakeScale = 4; // 256x256 grid -> 1024x1024 texture (2x2 virtual px/texel)

inline Color ElevationToTropicalColor(float h)
{
    if (h < ArchipelagoConfig::kDeepMax)
        return Color{16, 58, 104, 255}; // Deep blue
    if (h < ArchipelagoConfig::kMidMax)
        return Color{26, 98, 148, 255}; // Mid blue
    if (h < ArchipelagoConfig::kShallowsMax)
        return Color{54, 178, 172, 255}; // Turquoise shallows
    if (h < ArchipelagoConfig::kFoamMax)
        return Color{226, 244, 242, 255}; // Shoreline foam
    if (h < ArchipelagoConfig::kSandMax)
        return Color{228, 204, 146, 255}; // Sand
    return kJungleColor;                  // Jungle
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
