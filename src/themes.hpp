#pragma once
#include "raylib.h"

namespace theme
{
    struct Palette
    {
        const char *name;
        Color deep, mid, shallows, foam, sand, grass;
    };

    inline constexpr Color Hex(unsigned v)
    {
        return Color{static_cast<unsigned char>(v >> 16), static_cast<unsigned char>((v >> 8) & 0xFF),
                     static_cast<unsigned char>(v & 0xFF), 255};
    }

    inline constexpr int kCount = 5;
    inline constexpr Palette kPalettes[kCount] = {
        {"Tropical", Hex(0x1855B8), Hex(0x2389D4), Hex(0x52CCE4), Hex(0xEDF8FF), Hex(0xE8D4B0), Hex(0x4F8A3B)},
        {"Jungle swamp", Hex(0x163740), Hex(0x2A5A60), Hex(0x4F8A82), Hex(0xC8DCE0), Hex(0x8F7E62), Hex(0x4E6B2A)},
        {"Volcanoes", Hex(0x0D1B2E), Hex(0x1E3A5C), Hex(0x3D688F), Hex(0xDCE8F2), Hex(0x2E2B2E), Hex(0x7D3B2A)},
        {"Moon", Hex(0x0F1A2E), Hex(0x243B61), Hex(0x4E709C), Hex(0xE3EEFA), Hex(0xD6D2C4), Hex(0x78797D)},
        {"Fishing village", Hex(0x0F2A47), Hex(0x204E78), Hex(0x497FA6), Hex(0xE8F1F7), Hex(0xE0CFAE), Hex(0x6E7D58)},
    };

    inline constexpr int kUnlockStage[kCount] = {0, 3, 10, 15, 6}; // same order as kPalettes
    inline constexpr bool Unlocked(int i, int cleared) { return cleared >= kUnlockStage[i]; }

    inline int active = 0; // main thread only; always 0..kCount-1
    inline const Palette &Active() { return kPalettes[active]; }
} // namespace theme
