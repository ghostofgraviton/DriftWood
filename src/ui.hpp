#pragma once
#include "raylib.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>

// UI is laid out in 960x540 but rasterized at 480x270, so everything shares one pixel grid.
namespace ui
{
    inline constexpr Color kInk{34, 24, 32, 255}, kWood{122, 82, 56, 255}, kWoodLit{176, 124, 76, 255},
        kWoodDark{82, 52, 42, 255}, kCream{250, 236, 202, 255}, kGold{255, 196, 62, 255};

    // The built-in pixel font is only crisp at multiples of 20 layout px
    inline float Snap(float size) { return std::max(1.0f, std::round(size / 20.0f)) * 20.0f; }

    inline Vector2 Measure(const char *s, float size)
    {
        return MeasureTextEx(GetFontDefault(), s, Snap(size), Snap(size) * 0.1f);
    }

    inline void Text(const char *s, float x, float y, float size, Color c)
    {
        const float px = Snap(size);
        x = std::round(x * 0.5f) * 2.0f;
        y = std::round(y * 0.5f) * 2.0f;
        DrawTextEx(GetFontDefault(), s, {x + 2, y + 2}, px, px * 0.1f, kInk);
        DrawTextEx(GetFontDefault(), s, {x, y}, px, px * 0.1f, c);
    }

    // Plank panel: drop shadow, notched outline, bevel
    inline void Panel(Rectangle r, Color fill = kWood)
    {
        const int x = static_cast<int>(r.x) & ~1, y = static_cast<int>(r.y) & ~1;
        const int w = static_cast<int>(r.width) & ~1, h = static_cast<int>(r.height) & ~1;
        DrawRectangle(x + 4, y + 6, w, h, Color{0, 0, 0, 90});
        DrawRectangle(x + 2, y, w - 4, h, kInk);
        DrawRectangle(x, y + 2, w, h - 4, kInk);
        DrawRectangle(x + 2, y + 2, w - 4, h - 4, fill);
        DrawRectangle(x + 2, y + 2, w - 4, 2, ColorBrightness(fill, 0.3f));
        DrawRectangle(x + 2, y + h - 6, w - 4, 4, ColorBrightness(fill, -0.3f));
        DrawRectangle(x + 6, y + 6, 2, 2, kGold); // nails
        DrawRectangle(x + w - 8, y + 6, 2, 2, kGold);
    }

    inline void BeginLayer(const RenderTexture2D &layer)
    {
        BeginTextureMode(layer);
        ClearBackground(BLANK);
        BeginMode2D(Camera2D{{0, 0}, {0, 0}, 0.0f, 0.5f});
        // Accumulate premultiplied color and correct alpha in the layer
        rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
        BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    }

    inline void EndLayer()
    {
        EndBlendMode();
        EndMode2D();
        EndTextureMode();
    }

    inline void DrawLayer(const RenderTexture2D &layer)
    {
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        DrawTexturePro(layer.texture, {0, 0, 480, -270}, {0, 0, 960, 540}, {0, 0}, 0.0f, WHITE);
        EndBlendMode();
    }
} // namespace ui
