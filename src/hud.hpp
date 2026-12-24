#pragma once
#include "archipelago.hpp"
#include "archipelago_render.hpp"
#include "boat.hpp"
#include "game_state.hpp"
#include "raylib.h"
#include "ui.hpp"
#include <algorithm>
#include <cmath>

namespace hud
{
    inline constexpr Color kInk{24, 22, 30, 255}, kBrass{150, 122, 74, 255},
        kCream{250, 240, 230, 255}, kGold{246, 190, 52, 255};

    inline void Text(const Font &, const char *s, float x, float y, float size, Color c)
    {
        ui::Text(s, x, y, size, c);
    }

    inline void Centered(const Font &, const char *s, float cx, float y, float size, Color c)
    {
        ui::Text(s, cx - ui::Measure(s, size).x * 0.5f, y, size, c);
    }

    inline Vector2 Polar(Vector2 c, float r, float deg)
    {
        return {c.x + std::cos(deg * DEG2RAD) * r, c.y + std::sin(deg * DEG2RAD) * r};
    }

    // Round compass map centred on the boat, north up
    inline void MiniMap(const Font &f, const BoatState &b, const Archipelago &map, const driftwood::RunState &run)
    {
        const Vector2 c{84, 86};
        constexpr float r = 64.0f, range = 420.0f, k = r / range;
        for (float y = -r; y < r; y += 4)
            for (float x = -r; x < r; x += 4)
                if (x * x + y * y < r * r)
                    DrawRectangle(c.x + x, c.y + y, 4, 4,
                                  ElevationToTropicalColor(map.SampleElevation(b.pos.x + x / k, b.pos.y + y / k)));
        auto at = [&](Vec2f p) -> Vector2
        { return {c.x + (p.x - b.pos.x) * k, c.y + (p.y - b.pos.y) * k}; };
        auto inside = [&](Vector2 p)
        { return std::hypot(p.x - c.x, p.y - c.y) < r - 3; };
        for (std::size_t i = 1; i < map.spine.size(); ++i)
            if (inside(at(map.spine[i - 1])) && inside(at(map.spine[i])))
                DrawLineEx(at(map.spine[i - 1]), at(map.spine[i]), 4, Color{250, 226, 160, 255});
        for (const DriftPickup &p : map.pickups)
            if (!p.collected && inside(at(p.pos)))
                DrawCircleV(at(p.pos), 3, kGold);
        if (inside(at(map.FinishPos())))
        {
            DrawCircleV(at(map.FinishPos()), 6, kInk);
            DrawCircleV(at(map.FinishPos()), 3, kCream);
        }
        const float a = b.angle * RAD2DEG;
        DrawTriangle(Polar(c, 9, a), Polar(c, 7, a - 140), Polar(c, 7, a + 140), Color{90, 240, 225, 255});

        DrawRing(c, r - 2, r + 11, 0, 360, 64, Color{38, 70, 78, 255});
        DrawRing(c, r - 2, r + 1, 0, 360, 64, kBrass);
        DrawRing(c, r + 10, r + 13, 0, 360, 64, kBrass);
        Centered(f, "N", c.x, c.y - r - 13, 17, kCream);
        Centered(f, "S", c.x, c.y + r - 4, 17, kCream);
        Centered(f, "W", c.x - r - 5, c.y - 8, 17, kCream);
        Centered(f, "E", c.x + r + 5, c.y - 8, 17, kCream);
        ui::Panel({c.x - 46, c.y + r + 14, 92, 46});
        Centered(f, TextFormat("Stage %d", run.stage), c.x, c.y + r + 18, 20, kCream);
        Centered(f, TextFormat("%d:%04.1f", int(run.elapsedTime) / 60, std::fmod(run.elapsedTime, 60.0f)), c.x, c.y + r + 36, 20, kCream);
    }

    inline void Coins(const Font &f, int amount, int screenW)
    {
        const char *label = TextFormat("%d driftwood", amount);
        const float tx = screenW - 22 - ui::Measure(label, 20).x;
        auto coin = [](float x, float y)
        {
            DrawRectangle(x + 4, y, 20, 12, kInk);
            DrawRectangle(x, y + 2, 28, 8, kInk);
            DrawRectangle(x + 2, y + 2, 24, 8, Color{190, 112, 36, 255});
            DrawRectangle(x + 4, y + 2, 20, 4, kGold);
            DrawRectangle(x + 8, y + 2, 10, 2, Color{255, 240, 150, 255});
        };
        const float x = tx - 94;
        for (int i = 0; i < 6; ++i)
            coin(x + 22, 48 - i * 8);
        for (int i = 0; i < 4; ++i)
            coin(x + 44, 48 - i * 8);
        for (int i = 0; i < 2; ++i)
            coin(x, 50 - i * 8);
        coin(x + 22, 52);
        coin(x + 53, 52);
        ui::Panel({tx - 10, 22, screenW - tx + 2, 34});
        Text(f, label, tx, 28, 20, kCream);
    }

    // Chunky wedges that grow and heat up from green to orange to red
    inline void SpeedArc(const Font &f, const BoatState &b, const BoatTuning &t, float cx)
    {
        const Vector2 c{cx, 606};
        const float n = std::clamp(b.speed / (t.maxSpeed * t.boostMaxSpeedMult), 0.0f, 1.0f);
        auto at = [&](float r, float deg, float side) -> Vector2
        {
            const Vector2 p = Polar(c, r, deg);
            return {p.x - std::sin(deg * DEG2RAD) * side, p.y + std::cos(deg * DEG2RAD) * side};
        };
        for (int i = 0; i < 15; ++i)
        {
            const float u = i / 14.0f, deg = 224.0f + 92.0f * u, outer = 214.0f + i;
            Color col = u > 0.78f ? Color{240, 56, 56, 255} : u > 0.6f ? Color{255, 148, 40, 255} : Color{96, 214, 80, 255};
            if (u > n + 0.03f)
                col = Fade(ColorLerp(col, ui::kInk, 0.7f), 0.8f);
            const Vector2 a = at(outer, deg, -5), d = at(180, deg, -5), e = at(180, deg, 5), g = at(outer, deg, 5);
            DrawTriangle({a.x + 3, a.y + 3}, {d.x + 3, d.y + 3}, {e.x + 3, e.y + 3}, Fade(ui::kInk, 0.6f));
            DrawTriangle({a.x + 3, a.y + 3}, {e.x + 3, e.y + 3}, {g.x + 3, g.y + 3}, Fade(ui::kInk, 0.6f));
            DrawTriangle(a, d, e, col);
            DrawTriangle(a, e, g, col);
        }
        const float deg = 224.0f + 92.0f * n + (n > 0.78f ? std::sin(b.effectClock * 70.0f) * 1.2f : 0.0f);
        DrawLineEx(Polar(c, 238, deg), Polar(c, 170, deg), 10, ui::kInk);
        DrawLineEx(Polar(c, 236, deg), Polar(c, 172, deg), 6, Color{255, 232, 70, 255});
        ui::Panel({cx - 44, 444, 88, 46});
        Centered(f, TextFormat("%.0f", b.speed), cx, 448, 40, n > 0.78f ? Color{255, 110, 90, 255} : kCream);
    }

    // Small boat icon plus a four-cell hull bar
    inline void Health(const BoatState &b, const BoatTuning &t, float cx)
    {
        const float jolt = b.impactFlashTimer > 0.0f ? std::sin(b.effectClock * 90.0f) * 3.0f : 0.0f;
        const float x = cx - 142 + jolt, y = 508;
        auto px = [&](int dx, int dy, int w, int h, Color col)
        { DrawRectangle(static_cast<int>(x) / 2 * 2 + dx, static_cast<int>(y) + dy, w, h, col); };
        px(14, -10, 4, 12, LIGHTGRAY);
        px(28, -10, 4, 12, LIGHTGRAY);
        px(10, 0, 28, 12, ui::kCream);
        px(10, -2, 28, 4, Color{214, 60, 56, 255});
        px(16, 4, 4, 4, ui::kInk);
        px(28, 4, 4, 4, ui::kInk);
        px(-2, 12, 50, 8, Color{62, 112, 184, 255});
        px(2, 20, 42, 6, Color{36, 62, 112, 255});
        DrawRectangleRounded({x + 54, y, 230, 26}, 0.4f, 4, kInk);
        const float cells = std::clamp(b.hullHp / std::max(t.maxHullHp, 1.0f), 0.0f, 1.0f) * 4.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float px = x + 58 + i * 56, w = 52 * std::clamp(cells - i, 0.0f, 1.0f);
            DrawRectangle(px, y + 3, 52, 13, Color{70, 46, 60, 255});
            DrawRectangle(px, y + 3, w, 13, Color{196, 86, 112, 255});
            DrawRectangle(px, y + 3, w, 3, Color{240, 150, 166, 255});
        }
        DrawRectangle(x + 56, y + 19, 224, 4, Color{92, 126, 170, 255});
    }

    // Side-mounted pressure gauge: green (empty) through yellow to red (full)
    inline void BoostGauge(const Font &f, const BoatState &b, int screenW)
    {
        const Vector2 c{screenW - 92.0f, 414};
        DrawRectangle(c.x + 56, c.y - 20, 36, 40, kInk);
        DrawRectangle(c.x + 56, c.y - 17, 36, 34, Color{112, 104, 100, 255});
        DrawRectangle(c.x + 68, c.y - 19, 24, 38, Color{196, 198, 204, 255});
        DrawCircleV(c, 64, kInk);
        DrawCircleV(c, 61, Color{190, 192, 200, 255});
        DrawCircleV(c, 54, Color{92, 84, 80, 255});
        DrawCircleV(c, 49, !b.boosting && b.rechargeTimer > 0.0f ? Color{196, 190, 186, 255} : kCream);
        DrawRing(c, 33, 45, 50, 140, 24, Color{92, 228, 74, 255});
        DrawRing(c, 33, 45, 140, 220, 24, Color{252, 232, 74, 255});
        DrawRing(c, 33, 45, 220, 310, 24, Color{236, 48, 86, 255});
        const float shiver = b.boosting ? std::sin(b.effectClock * 45.0f) * 3.0f : 0.0f;
        const float deg = 50.0f + 260.0f * b.boostCharge + shiver;
        DrawLineEx(c, Polar(c, 41, deg), 4, kInk);
        DrawLineEx(c, Polar(c, 17, deg + 180), 7, kInk);
        DrawCircleV(c, 7, kInk);
        DrawCircleV(c, 2, LIGHTGRAY);
        Centered(f, "boost", c.x, c.y - 86, 18, kCream);
    }

    inline void Draw(const Font &f, const BoatState &b, const BoatTuning &t, const Archipelago &map,
                     const driftwood::RunState &run, int screenW, int)
    {
        const float cx = screenW * 0.5f;
        if (b.speed > t.maxSpeed * 0.9f) // speed streaks at the screen edges
            for (int i = 0; i < 14; ++i)
            {
                const float phase = std::fmod(b.effectClock * 3.0f + i * 0.37f, 1.0f);
                DrawRectangle(i % 2 ? screenW - 80 + phase * 80 : -phase * 40, 200 + (i * 53) % 190, 60, 4, Fade(WHITE, 0.5f * (1 - phase)));
            }
        MiniMap(f, b, map, run);
        Coins(f, run.driftEarned + run.pickupEarned, screenW);
        SpeedArc(f, b, t, cx);
        Health(b, t, cx);
        BoostGauge(f, b, screenW);
        if (run.driftBankFrac >= 1.0f)
            Centered(f, TextFormat("drift %.0f   x%.1f", run.driftBankFrac, run.ComboMult()), cx, 366, 22, kGold);
        if (b.inShallows)
            Centered(f, "Shallows", cx, 40, 18, Color{120, 235, 225, 255});
    }
} // namespace hud
