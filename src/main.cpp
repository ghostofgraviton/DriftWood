#include "archipelago.hpp"
#include "archipelago_render.hpp"
#include "boat.hpp"
#include "camera.hpp"
#include "collision.hpp"
#include "raylib.h"
#include "wake.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
    constexpr int kVirtualWidth = 480;
    constexpr int kVirtualHeight = 270;
    constexpr int kBufferWidth = kVirtualWidth + 2; // 1px overscan per edge for sub-pixel shift
    constexpr int kBufferHeight = kVirtualHeight + 2;
    constexpr int kWindowWidth = 960;
    constexpr int kWindowHeight = 540;
    constexpr float kScale = static_cast<float>(kWindowWidth) / static_cast<float>(kVirtualWidth);
    constexpr int kTargetFps = 60;

    constexpr double kFixedDt = 1.0 / 60.0;
    constexpr double kMaxFrameDt = 0.25;

    constexpr uint64_t kInitialSeed = 1;

    float ComputeSpeedDialRedFlash(const BoatState &b, const BoatTuning &t)
    {
        const float redlineStart = t.maxSpeed * 0.92f;
        if (b.speed < redlineStart)
            return 0.0f;
        const float redlineEnd = t.maxSpeed * t.boostMaxSpeedMult;
        const float severity = std::clamp(
            (b.speed - redlineStart) / std::max(redlineEnd - redlineStart, 1.0f),
            0.0f,
            1.0f);
        const float freq = 5.0f + severity * 5.0f;
        const float pulse = 0.5f + 0.5f * std::sin(b.effectClock * freq * 2.0f * PI);
        return pulse * (0.45f + 0.55f * severity);
    }

    float ComputeBoostBlueFlash(const BoatState &b, const BoatTuning &t)
    {
        if (b.boostEmptyFlashTimer <= 0.0f)
            return 0.0f;
        const float env = std::clamp(b.boostEmptyFlashTimer / t.boostEmptyFlashDuration, 0.0f, 1.0f);
        const float pulse = 0.5f + 0.5f * std::sin(b.effectClock * 9.0f * 2.0f * PI);
        return pulse * env;
    }

    BoatState MakeSpawnState(const Archipelago &map, const BoatTuning &tuning)
    {
        BoatState s;
        const Vec2f start = map.StartPos();
        s.pos = {start.x, start.y};
        s.hullHp = tuning.maxHullHp;

        if (map.spine.size() >= 2)
        {
            const Vec2f next = map.spine[1];
            s.angle = std::atan2(next.y - start.y, next.x - start.x);
        }
        s.inShallows = IsBoatInShallows(s, map);
        return s;
    }

    void DrawGateLine(Vec2f center, Vec2f tangent, float halfLen, Color buoyCol, Color lineCol)
    {
        const float len = std::hypot(tangent.x, tangent.y);
        const Vec2f t = (len > 1e-4f) ? Vec2f{tangent.x / len, tangent.y / len} : Vec2f{0.0f, -1.0f};
        const Vec2f n = {-t.y, t.x};

        const Vector2 a = {
            std::round(center.x - n.x * halfLen),
            std::round(center.y - n.y * halfLen)};
        const Vector2 b = {
            std::round(center.x + n.x * halfLen),
            std::round(center.y + n.y * halfLen)};

        constexpr int kDashes = 9;
        for (int i = 0; i < kDashes; i += 2)
        {
            const float f0 = static_cast<float>(i) / static_cast<float>(kDashes);
            const float f1 = static_cast<float>(i + 1) / static_cast<float>(kDashes);
            const Vector2 p0 = {a.x + (b.x - a.x) * f0, a.y + (b.y - a.y) * f0};
            const Vector2 p1 = {a.x + (b.x - a.x) * f1, a.y + (b.y - a.y) * f1};
            DrawLineV(p0, p1, lineCol);
        }

        DrawRectangle(static_cast<int>(a.x) - 2, static_cast<int>(a.y) - 2, 4, 4, buoyCol);
        DrawRectangle(static_cast<int>(b.x) - 2, static_cast<int>(b.y) - 2, 4, 4, buoyCol);
    }

    void DrawMarkersAndSpine(const Archipelago &map, bool showSpine)
    {
        if (map.spine.size() >= 2)
        {
            const float gateHalf = map.cfg.halfWidth * map.cfg.coreRatio;
            const Vec2f s0 = map.spine[0];
            const Vec2f s1 = map.spine[1];
            DrawGateLine(s0, {s1.x - s0.x, s1.y - s0.y}, gateHalf, Color{235, 245, 250, 255}, Color{235, 245, 250, 115});

            const std::size_t last = map.spine.size() - 1;
            const Vec2f f0 = map.spine[last - 1];
            const Vec2f f1 = map.spine[last];
            DrawGateLine(f1, {f1.x - f0.x, f1.y - f0.y}, gateHalf, Color{255, 210, 90, 255}, Color{255, 210, 90, 160});
        }

        if (showSpine && map.spine.size() >= 2)
        {
            for (std::size_t i = 0; i + 1 < map.spine.size(); ++i)
            {
                const Vector2 p0 = {map.spine[i].x, map.spine[i].y};
                const Vector2 p1 = {map.spine[i + 1].x, map.spine[i + 1].y};
                DrawLineV(p0, p1, Color{255, 255, 255, 110});
                DrawRectangle(static_cast<int>(std::round(p0.x)) - 1, static_cast<int>(std::round(p0.y)) - 1, 2, 2, YELLOW);
            }
            const Vec2f end = map.spine.back();
            DrawRectangle(static_cast<int>(std::round(end.x)) - 1, static_cast<int>(std::round(end.y)) - 1, 2, 2, YELLOW);
        }
    }

    void DrawBoat(const BoatState &b, const BoatTuning &tuning, bool showVectors)
    {
        auto localToWorld = [&](float fx, float rx) -> Vector2
        {
            const Vector2 wp = BoatLocalToWorld(b, fx, rx);
            return {std::round(wp.x), std::round(wp.y)};
        };

        // Very pale orange velocity direction vector
        if (showVectors && b.speed >= tuning.minSlipSpeed)
        {
            const Vector2 center = {std::round(b.pos.x), std::round(b.pos.y)};
            const Vector2 velTip = {
                std::round(b.pos.x + b.vel.x * 0.22f),
                std::round(b.pos.y + b.vel.y * 0.22f)};
            const Color paleOrange = b.boosting
                                         ? Color{255, 238, 214, 215}
                                         : Color{255, 224, 188, 175};
            DrawLineV(center, velTip, paleOrange);
        }

        const Vector2 bow = localToWorld(10.0f, 0.0f);
        const Vector2 bowLeft = localToWorld(3.0f, -4.5f);
        const Vector2 bowRight = localToWorld(3.0f, 4.5f);
        const Vector2 sternLeft = localToWorld(-7.0f, -4.0f);
        const Vector2 sternRight = localToWorld(-7.0f, 4.0f);

        Color hullColor = b.boosting ? Color{245, 220, 145, 255} : Color{196, 146, 92, 255};
        Color deckColor = Color{238, 206, 160, 255};
        const Color trimColor = Color{72, 48, 28, 255};

        // Brief impact flash + subtle invulnerability blink
        if (b.impactFlashTimer > 0.0f)
        {
            const float f = std::clamp(b.impactFlashTimer / tuning.damageFlashDuration, 0.0f, 1.0f);
            hullColor = Color{255, static_cast<unsigned char>(90 + 140 * (1.0f - f)), static_cast<unsigned char>(85 + 120 * (1.0f - f)), 255};
            deckColor = WHITE;
        }
        else if (b.invulnTimer > 0.0f)
        {
            const int blink = static_cast<int>(b.effectClock * 16.0f) % 2;
            if (blink == 0)
            {
                hullColor.a = 175;
                deckColor.a = 175;
            }
        }

        DrawTriangle(bow, bowLeft, bowRight, hullColor);
        DrawTriangle(bowLeft, sternLeft, sternRight, hullColor);
        DrawTriangle(bowLeft, sternRight, bowRight, hullColor);

        const Vector2 dBow = localToWorld(6.5f, 0.0f);
        const Vector2 dLeft = localToWorld(-4.5f, -2.0f);
        const Vector2 dRight = localToWorld(-4.5f, 2.0f);
        DrawTriangle(dBow, dLeft, dRight, deckColor);

        DrawLineV(bow, bowLeft, trimColor);
        DrawLineV(bowLeft, sternLeft, trimColor);
        DrawLineV(sternLeft, sternRight, trimColor);
        DrawLineV(sternRight, bowRight, trimColor);
        DrawLineV(bowRight, bow, trimColor);

        // Blue flash when boost runs out
        const float blueFlash = ComputeBoostBlueFlash(b, tuning);
        if (blueFlash > 0.05f)
        {
            const Vector2 exhaustPos = localToWorld(-8.5f, 0.0f);
            DrawCircle(
                static_cast<int>(exhaustPos.x),
                static_cast<int>(exhaustPos.y),
                5.5f,
                Color{70, 175, 255, static_cast<unsigned char>(145.0f * blueFlash)});
            DrawRectangle(
                static_cast<int>(exhaustPos.x) - 2,
                static_cast<int>(exhaustPos.y) - 2,
                4,
                4,
                Color{135, 220, 255, static_cast<unsigned char>(245.0f * blueFlash)});
        }

        if (b.boosting)
        {
            const Vector2 jetCenter = localToWorld(-9.0f, 0.0f);
            DrawRectangle(static_cast<int>(jetCenter.x) - 2, static_cast<int>(jetCenter.y) - 2, 4, 4, WHITE);
        }
    }

    void DrawAnalogMeter(
        float cx,
        float cy,
        float radius,
        float valueNorm,
        const char *title,
        const char *readout,
        Color accentColor,
        float warnThreshold = 1.0f,
        Color flashColor = BLANK,
        float flashIntensity = 0.0f)
    {
        const float t = std::clamp(valueNorm, 0.0f, 1.0f);
        constexpr float kStartRad = 135.0f * DEG2RAD; // Bottom-left
        constexpr float kSweepRad = 270.0f * DEG2RAD; // Clockwise across top to bottom-right

        // Dial housing
        DrawCircle(static_cast<int>(cx), static_cast<int>(cy), radius, Fade(BLACK, 0.78f));
        if (flashIntensity > 0.02f)
        {
            DrawCircle(static_cast<int>(cx), static_cast<int>(cy), radius - 1.0f, Fade(flashColor, 0.28f * flashIntensity));
            DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), radius + 1.5f, Fade(flashColor, 0.90f * flashIntensity));
        }
        DrawCircleLines(
            static_cast<int>(cx),
            static_cast<int>(cy),
            radius,
            (flashIntensity > 0.02f) ? Fade(flashColor, 0.55f + 0.45f * flashIntensity) : Fade(WHITE, 0.45f));
        DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), radius - 3.0f, Fade(WHITE, 0.14f));

        // Background + active arc track
        constexpr int kSegments = 36;
        const float arcRadius = radius - 8.0f;
        for (int i = 0; i < kSegments; ++i)
        {
            const float f0 = static_cast<float>(i) / static_cast<float>(kSegments);
            const float f1 = static_cast<float>(i + 1) / static_cast<float>(kSegments);
            const float a0 = kStartRad + f0 * kSweepRad;
            const float a1 = kStartRad + f1 * kSweepRad;
            const Vector2 p0 = {cx + std::cos(a0) * arcRadius, cy + std::sin(a0) * arcRadius};
            const Vector2 p1 = {cx + std::cos(a1) * arcRadius, cy + std::sin(a1) * arcRadius};

            const bool inWarn = f0 >= warnThreshold;
            const Color trackCol = inWarn ? Fade(ORANGE, 0.25f) : Fade(WHITE, 0.16f);
            DrawLineEx(p0, p1, 3.0f, trackCol);

            if (f0 < t)
            {
                const float clippedF1 = std::min(f1, t);
                const float ca1 = kStartRad + clippedF1 * kSweepRad;
                const Vector2 cp1 = {cx + std::cos(ca1) * arcRadius, cy + std::sin(ca1) * arcRadius};
                DrawLineEx(p0, cp1, 3.0f, accentColor);
            }
        }

        // Major & minor tick marks
        constexpr int kTicks = 12;
        for (int i = 0; i <= kTicks; ++i)
        {
            const float frac = static_cast<float>(i) / static_cast<float>(kTicks);
            const float ang = kStartRad + frac * kSweepRad;
            const bool major = (i % 3) == 0;
            const float rOuter = radius - 5.0f;
            const float rInner = rOuter - (major ? 8.0f : 4.5f);
            const Vector2 p0 = {cx + std::cos(ang) * rInner, cy + std::sin(ang) * rInner};
            const Vector2 p1 = {cx + std::cos(ang) * rOuter, cy + std::sin(ang) * rOuter};
            const Color tickCol = (frac >= warnThreshold)
                                      ? Color{255, 190, 130, 220}
                                      : Fade(WHITE, major ? 0.85f : 0.45f);
            DrawLineEx(p0, p1, major ? 2.0f : 1.0f, tickCol);
        }

        // Needle
        const float needleAng = kStartRad + t * kSweepRad;
        const Vector2 tail = {cx - std::cos(needleAng) * 8.0f, cy - std::sin(needleAng) * 8.0f};
        const Vector2 tip = {cx + std::cos(needleAng) * (radius - 13.0f), cy + std::sin(needleAng) * (radius - 13.0f)};
        DrawLineEx(tail, tip, 2.2f, accentColor);

        // Center hub
        DrawCircle(static_cast<int>(cx), static_cast<int>(cy), 4.5f, Color{230, 230, 230, 255});
        DrawCircle(static_cast<int>(cx), static_cast<int>(cy), 2.0f, BLACK);

        // Title & numeric readout inside the bottom opening
        const int titleW = MeasureText(title, 10);
        DrawText(title, static_cast<int>(cx) - titleW / 2, static_cast<int>(cy + 14.0f), 10, LIGHTGRAY);

        const int valW = MeasureText(readout, 14);
        DrawText(readout, static_cast<int>(cx) - valW / 2, static_cast<int>(cy + 25.0f), 14, WHITE);
    }

    void DrawDebugHud(
        const BoatState &b,
        const BoatTuning &t,
        const Archipelago &map,
        std::size_t activeParticles)
    {
        // Two centered analog meters: Speed & Boost (bottom-center above controls bar)
        const float centerX = static_cast<float>(kWindowWidth) * 0.5f;
        const float meterY = static_cast<float>(kWindowHeight) - 86.0f;
        const float meterR = 48.0f;
        const float meterHalfSpread = 58.0f;

        const float dialMaxSpeed = t.maxSpeed * t.boostMaxSpeedMult;
        const float speedNorm = b.speed / dialMaxSpeed;
        const float normalMaxNorm = t.maxSpeed / dialMaxSpeed;
        const float redFlash = ComputeSpeedDialRedFlash(b, t);
        const Color speedAccent = (redFlash > 0.35f)
                                      ? Color{255, 110, 95, 255}
                                      : (b.boosting ? Color{255, 224, 178, 255} : Color{240, 244, 248, 255});

        DrawAnalogMeter(
            centerX - meterHalfSpread,
            meterY,
            meterR,
            speedNorm,
            "SPEED",
            TextFormat("%3.0f", b.speed),
            speedAccent,
            normalMaxNorm,
            Color{255, 68, 56, 255},
            redFlash);

        const float blueFlash = ComputeBoostBlueFlash(b, t);
        const Color boostAccent = (blueFlash > 0.25f)
                                      ? Color{95, 195, 255, 255}
                                      : (b.boosting ? Color{255, 220, 170, 255}
                                                    : (b.rechargeTimer > 0.0f ? Color{150, 150, 150, 255} : Color{210, 230, 245, 255}));
        const char *boostLabel = b.boosting ? "BOOST*" : (b.rechargeTimer > 0.0f ? "COOL" : "BOOST");

        DrawAnalogMeter(
            centerX + meterHalfSpread,
            meterY,
            meterR,
            b.boostCharge,
            boostLabel,
            TextFormat("%3.0f%%", b.boostCharge * 100.0f),
            boostAccent,
            1.0f,
            Color{70, 180, 255, 255},
            blueFlash);

        // Compact tuning, slip, hull & seed panel (top-left)
        DrawRectangle(12, 12, 248, 132, Fade(BLACK, 0.72f));
        DrawRectangleLines(12, 12, 248, 132, Fade(WHITE, 0.30f));

        DrawText(
            TextFormat("SEED: %llu   %s", static_cast<unsigned long long>(map.seed), b.inShallows ? "[SHALLOWS]" : ""),
            20,
            20,
            12,
            b.inShallows ? Color{120, 235, 225, 255} : LIGHTGRAY);

        const float hpNorm = std::clamp(b.hullHp / std::max(t.maxHullHp, 1.0f), 0.0f, 1.0f);
        DrawText(TextFormat("HULL: %3.0f/%3.0f", b.hullHp, t.maxHullHp), 20, 38, 12, (hpNorm < 0.30f) ? Color{255, 110, 95, 255} : WHITE);
        DrawRectangle(128, 39, 120, 10, Fade(WHITE, 0.16f));
        DrawRectangle(
            128,
            39,
            static_cast<int>(std::round(120.0f * hpNorm)),
            10,
            (hpNorm < 0.30f) ? Color{255, 90, 75, 255} : Color{215, 235, 245, 255});
        DrawRectangleLines(128, 39, 120, 10, Fade(WHITE, 0.45f));

        DrawText(TextFormat("SLIP: %+5.1f deg   WAKE: %zu", b.slipAngle * RAD2DEG, activeParticles), 20, 58, 12, LIGHTGRAY);
        DrawText(TextFormat("[1/2] Fwd Drag : %.2f", t.forwardDrag), 20, 78, 12, WHITE);
        DrawText(TextFormat("[3/4] Lat Drag : %.2f", t.lateralDrag), 20, 96, 12, WHITE);
        DrawText(TextFormat("[5/6] Turn Trq : %.2f", t.turnTorque), 20, 114, 12, WHITE);

        // Dark backing bar for controls text
        DrawRectangle(0, kWindowHeight - 28, kWindowWidth, 28, Fade(BLACK, 0.74f));
        DrawLine(0, kWindowHeight - 28, kWindowWidth, kWindowHeight - 28, Fade(WHITE, 0.22f));
        DrawText(
            "WASD/Arrows: Drive  Space/Shift: Boost  R: Reset  N: Seed  M: Spine  0: Tune  Tab: HUD",
            12,
            kWindowHeight - 20,
            13,
            Fade(WHITE, 0.90f));
    }
} // namespace

int main()
{
    ChangeDirectory(GetApplicationDirectory());

    InitWindow(kWindowWidth, kWindowHeight, "DriftWood");
    SetTargetFPS(kTargetFps);

    RenderTexture2D target = LoadRenderTexture(kBufferWidth, kBufferHeight);
    SetTextureFilter(target.texture, TEXTURE_FILTER_POINT);

    const Rectangle sourceRec = {
        0.0f,
        0.0f,
        static_cast<float>(target.texture.width),
        -static_cast<float>(target.texture.height)};
    const Vector2 origin = {0.0f, 0.0f};

    uint64_t currentSeed = kInitialSeed;
    Archipelago map;
    map.Generate(currentSeed);
    Texture2D mapTex = BakeArchipelagoTexture(map);

    BoatTuning tuning;
    BoatState currBoat = MakeSpawnState(map, tuning);
    BoatState prevBoat = currBoat;
    WakeRingBuffer<512> wake;
    LatchedInput input;

    PixelCamera pixelCam;
    pixelCam.Init(kBufferWidth, kBufferHeight, currBoat.pos);

    double accumulator = 0.0;
    bool showHud = true;
    bool showSpine = false;

    while (!WindowShouldClose())
    {
        double frameDt = static_cast<double>(GetFrameTime());
        if (frameDt < 0.0)
            frameDt = 0.0;
        if (frameDt > kMaxFrameDt)
            frameDt = kMaxFrameDt;

        if (IsKeyPressed(KEY_TAB))
        {
            showHud = !showHud;
        }
        if (IsKeyPressed(KEY_M))
        {
            showSpine = !showSpine;
        }

        // Latch IsKeyPressed once per frame before the fixed-step loop
        input.LatchFromKeyboard();

        accumulator += frameDt;
        while (accumulator >= kFixedDt)
        {
            if (input.resetTuningPressed)
            {
                tuning.Reset();
            }
            tuning.ApplySteps(input.fwdDragStep, input.latDragStep, input.turnTorqueStep);

            if (input.nextSeedPressed)
            {
                ++currentSeed;
                if (!map.Generate(currentSeed))
                {
                    map.Generate(kInitialSeed);
                    currentSeed = kInitialSeed;
                }
                UnloadTexture(mapTex);
                mapTex = BakeArchipelagoTexture(map);

                currBoat = MakeSpawnState(map, tuning);
                prevBoat = currBoat;
                wake.Clear();
                pixelCam.Init(kBufferWidth, kBufferHeight, currBoat.pos);
            }
            else if (input.resetPressed)
            {
                currBoat = MakeSpawnState(map, tuning);
                prevBoat = currBoat;
                wake.Clear();
                pixelCam.Init(kBufferWidth, kBufferHeight, currBoat.pos);
            }
            else
            {
                prevBoat = currBoat;
                currBoat.inShallows = IsBoatInShallows(currBoat, map);
                const float fwdDragMult = currBoat.inShallows ? tuning.shallowsForwardDragMult : 1.0f;

                StepBoat(currBoat, input, tuning, static_cast<float>(kFixedDt), fwdDragMult);
                ResolveArchipelagoCollision(currBoat, map, tuning);

                wake.EmitForBoat(currBoat, tuning, static_cast<float>(kFixedDt));
                wake.Update(static_cast<float>(kFixedDt));
            }

            input.ConsumeOneShot();
            accumulator -= kFixedDt;
        }

        const float alpha = static_cast<float>(accumulator / kFixedDt);
        const BoatState renderBoat = InterpolateBoat(prevBoat, currBoat, alpha);

        Vector2 lookDir = {
            renderBoat.vel.x / tuning.maxSpeed,
            renderBoat.vel.y / tuning.maxSpeed};
        const float lookLen = std::hypot(lookDir.x, lookDir.y);
        if (lookLen > 1.0f)
        {
            lookDir.x /= lookLen;
            lookDir.y /= lookLen;
        }

        pixelCam.Update(renderBoat.pos, lookDir, static_cast<float>(frameDt));

        // 1. Render world into 482x272 off-screen buffer (whole-pixel snapped camera)
        BeginTextureMode(target);
        ClearBackground(kJungleColor);
        BeginMode2D(pixelCam.cam);
        DrawArchipelago(mapTex, map);
        DrawMarkersAndSpine(map, showSpine);
        wake.Draw();
        DrawBoat(renderBoat, tuning, showHud);
        EndMode2D();
        EndTextureMode();

        // 2. Blit to 960x540 window with sub-pixel remainder + HUD overlay
        const Rectangle destRec = pixelCam.GetUpscaleDestRect(kBufferWidth, kBufferHeight, kScale);
        BeginDrawing();
        ClearBackground(BLACK);
        DrawTexturePro(target.texture, sourceRec, destRec, origin, 0.0f, WHITE);
        if (showHud)
        {
            DrawDebugHud(renderBoat, tuning, map, wake.ActiveCount());
        }
        EndDrawing();
    }

    UnloadTexture(mapTex);
    UnloadRenderTexture(target);
    CloseWindow();
    return 0;
}
