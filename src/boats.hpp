#pragma once
#include "game_state.hpp"
#include "raylib.h"
#include <cmath>

namespace boats
{
    // Tapered slab in boat space: x0..x1 forward, half-widths w0/w1, sideways offset r
    struct Part { float x0, x1, w0, w1, r; unsigned rgb; };
    struct Model { const char *name; int price; Part parts[7]; };
    inline constexpr int kCount = 11;
    inline constexpr Model kModels[kCount] = {
        {"Driftwood", 0, {{-8, 8, 2.5f, 2, 0, 0x8A6240}, {-3, 5, 0.6f, 0.6f, 1, 0x5E402A}, {-6, -1, 1, 0.5f, -3, 0x8A6240}}},
        {"Log raft", 150, {{-7, 8, 1.3f, 1.3f, -2.8f, 0x9A6B3F}, {-8, 7, 1.3f, 1.3f, 0, 0x7C522F}, {-7, 8, 1.3f, 1.3f, 2.8f, 0x9A6B3F}, {-3, -1, 4.5f, 4.5f, 0, 0xD8C08A}}},
        {"Dinghy", 250, {{-7, 3, 4, 4.5f, 0, 0xC9935A}, {3, 9, 4.5f, 0, 0, 0xC9935A}, {-5, 3, 2.5f, 2.5f, 0, 0x6E4A2E}, {-1, 1, 4, 4, 0, 0xE8C794}}},
        {"Canoe", 400, {{-10, 0, 0, 3.2f, 0, 0xB8432F}, {0, 11, 3.2f, 0, 0, 0xB8432F}, {-6, 6, 1.6f, 1.6f, 0, 0xF0D9A8}}},
        {"Tug", 550, {{-8, 4, 5, 5, 0, 0x2F4858}, {4, 9, 5, 1.5f, 0, 0x2F4858}, {-6, 3, 3.5f, 3.5f, 0, 0xD9482E}, {-2, 2, 2.5f, 2.5f, 0, 0xF4EBD0}, {-6, -4, 1.5f, 1.5f, 0, 0x222222}}},
        {"Trawler", 700, {{-9, 4, 4.8f, 5, 0, 0x2E7D6B}, {4, 11, 5, 0, 0, 0x2E7D6B}, {-7, 5, 3.5f, 3.5f, 0, 0xD9B77E}, {0, 4, 3, 2.5f, 0, 0xFFFFFF}, {-6, -5, 6.5f, 6.5f, 0, 0xB0B8C0}}},
        {"Longtail", 900, {{-9, 4, 2.8f, 3.5f, 0, 0x8E4B2A}, {4, 13, 3.5f, 0, 0, 0xE0A93B}, {-15, -9, 0.5f, 0.5f, 2, 0x555555}, {-7, -3, 2, 2, 0, 0x333333}, {0, 4, 3, 3, 0, 0x2FA4A0}}},
        {"Catamaran", 1100, {{-9, 8, 1.8f, 1.8f, -4, 0xF2F2F2}, {8, 12, 1.8f, 0, -4, 0x2A9DF4}, {-9, 8, 1.8f, 1.8f, 4, 0xF2F2F2}, {8, 12, 1.8f, 0, 4, 0x2A9DF4}, {-5, 3, 4, 4, 0, 0x33415C}}},
        {"Speedboat", 1400, {{-8, 2, 4.5f, 5, 0, 0xE5383B}, {2, 13, 5, 0, 0, 0xE5383B}, {-7, 10, 0.8f, 0.4f, 0, 0xFFFFFF}, {-2, 3, 3.2f, 2, 0, 0x1D3557}, {-9, -8, 2, 2, -2, 0x333333}, {-9, -8, 2, 2, 2, 0x333333}}},
        {"Hydrofoil", 1700, {{-4, -1, 7.5f, 6, 0, 0x8D99AE}, {6, 8, 6, 5, 0, 0x8D99AE}, {-9, 4, 3.5f, 4, 0, 0x2B2D42}, {4, 14, 4, 0, 0, 0x2B2D42}, {-6, 8, 1.2f, 0.5f, 0, 0x4CF0FF}}},
        {"Mini yacht", 2200, {{-11, 3, 5, 5.5f, 0, 0xFFFFFF}, {3, 14, 5.5f, 0, 0, 0xFFFFFF}, {-10, -6, 4, 4, 0, 0xC68B52}, {-6, 6, 3.8f, 2.5f, 0, 0x1B263B}, {-5, 3, 2.8f, 1.8f, 0, 0xF8F9FA}, {-4, 0, 1.4f, 1.4f, 0, 0xFFD166}}},
    };

    inline void Draw(int id, Vector2 c, float angle, float scale, float flash = 0.0f)
    {
        const float cs = std::cos(angle), sn = std::sin(angle);
        auto at = [&](float f, float r) -> Vector2
        { return {c.x + (cs * f - sn * r) * scale, c.y + (sn * f + cs * r) * scale}; };
        for (int pass = 0; pass < 2; ++pass) // ink outline first, then fill
            for (const Part &p : kModels[id].parts)
            {
                if (p.x0 == p.x1) continue;
                const float g = pass ? 0.0f : 0.8f;
                Color col = pass ? Color{static_cast<unsigned char>(p.rgb >> 16), static_cast<unsigned char>(p.rgb >> 8), static_cast<unsigned char>(p.rgb), 255}
                                 : Color{34, 24, 32, 255};
                if (pass && flash > 0.0f) col = ColorLerp(col, RED, flash);
                const Vector2 a = at(p.x0 - g, p.r - p.w0 - g), b = at(p.x1 + g, p.r - p.w1 - g),
                              d = at(p.x0 - g, p.r + p.w0 + g), e = at(p.x1 + g, p.r + p.w1 + g);
                DrawTriangle(b, a, d, col);
                DrawTriangle(b, d, e, col);
            }
    }

    // Upgrades first, then the hull tier (0..10) and the arcade speed-up
    inline BoatTuning Tuning(const driftwood::PlayerProfile &p)
    {
        BoatTuning t = driftwood::BuildTuningFromUpgrades(p.upgrades);
        const float i = static_cast<float>(p.boat);
        const float speed = 0.85f + 0.05f * i;
        t.forwardThrust *= 1.4f * speed;
        t.reverseThrust *= 1.3f;
        t.maxSpeed *= 1.2f * speed;
        t.turnTorque *= 1.2f + 0.02f * i;
        t.angularDrag = 7.0f;
        t.maxHullHp *= 0.7f + 0.1f * i;
        t.impactDamageMult *= 0.85f;
        t.boostDrainRate *= 1.1f - 0.04f * i;
        return t;
    }

    // Buys if needed, then equips. Returns false if unaffordable.
    inline bool BuyOrEquip(driftwood::PlayerProfile &p, int id)
    {
        if (!(p.ownedBoats & (1 << id)))
        {
            if (p.driftwood < kModels[id].price) return false;
            p.driftwood -= kModels[id].price;
            p.ownedBoats |= 1 << id;
        }
        p.boat = id;
        return true;
    }
} // namespace boats
