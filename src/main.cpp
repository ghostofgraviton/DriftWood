#include "raylib.h"
#include "boat.hpp"
#include "camera.hpp"
#include "wake.hpp"
#include <algorithm>
#include <cmath>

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

    constexpr int kMinorGrid = 32;
    constexpr int kMajorGrid = 128;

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

    void DrawStaticWorldGrid(Vector2 camTarget)
    {
        const int halfW = kBufferWidth / 2;
        const int halfH = kBufferHeight / 2;

        const int startX = static_cast<int>(std::floor((camTarget.x - halfW) / kMinorGrid)) * kMinorGrid;
        const int endX = startX + kBufferWidth + kMinorGrid * 2;
        const int startY = static_cast<int>(std::floor((camTarget.y - halfH) / kMinorGrid)) * kMinorGrid;
        const int endY = startY + kBufferHeight + kMinorGrid * 2;

        const Color minorCol = {34, 68, 92, 255};
        const Color majorCol = {68, 118, 146, 255};
        const Color crossCol = {115, 165, 192, 255};
        const Color originCol = {225, 232, 240, 255};

        for (int x = startX; x <= endX; x += kMinorGrid)
        {
            const bool isMajor = (x % kMajorGrid) == 0;
            DrawLine(x, startY, x, endY, isMajor ? majorCol : minorCol);
        }
        for (int y = startY; y <= endY; y += kMinorGrid)
        {
            const bool isMajor = (y % kMajorGrid) == 0;
            DrawLine(startX, y, endX, y, isMajor ? majorCol : minorCol);
        }

        for (int x = startX; x <= endX; x += kMinorGrid)
        {
            if ((x % kMajorGrid) != 0)
                continue;
            for (int y = startY; y <= endY; y += kMinorGrid)
            {
                if ((y % kMajorGrid) != 0)
                    continue;
                DrawLine(x - 3, y, x + 3, y, crossCol);
                DrawLine(x, y - 3, x, y + 3, crossCol);
            }
        }

        DrawRectangleLines(-6, -6, 12, 12, originCol);
        DrawLine(-10, 0, 10, 0, originCol);
        DrawLine(0, -10, 0, 10, originCol);
    }

    void DrawBoat(const BoatState &b, const BoatTuning &tuning, bool showVectors)
    {
        const float c = std::cos(b.angle);
        const float sn = std::sin(b.angle);
        const Vector2 fwd = {c, sn};
        const Vector2 right = {-sn, c};

        auto localToWorld = [&](float fx, float rx) -> Vector2
        {
            return {
                std::round(b.pos.x + fwd.x * fx + right.x * rx),
                std::round(b.pos.y + fwd.y * fx + right.y * rx)};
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

        const Color hullColor = b.boosting ? Color{245, 220, 145, 255} : Color{196, 146, 92, 255};
        const Color trimColor = Color{72, 48, 28, 255};
        const Color deckColor = Color{238, 206, 160, 255};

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

    void DrawDebugHud(const BoatState &b, const BoatTuning &t, std::size_t activeParticles)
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

        // Compact tuning + slip panel (top-left)
        DrawRectangle(12, 12, 232, 86, Fade(BLACK, 0.70f));
        DrawRectangleLines(12, 12, 232, 86, Fade(WHITE, 0.30f));
        DrawText(TextFormat("SLIP: %+5.1f deg   WAKE: %zu", b.slipAngle * RAD2DEG, activeParticles), 20, 20, 12, LIGHTGRAY);
        DrawText(TextFormat("[1/2] Fwd Drag : %.2f", t.forwardDrag), 20, 38, 12, WHITE);
        DrawText(TextFormat("[3/4] Lat Drag : %.2f", t.lateralDrag), 20, 56, 12, WHITE);
        DrawText(TextFormat("[5/6] Turn Trq : %.2f", t.turnTorque), 20, 74, 12, WHITE);

        DrawText("WASD/Arrows: Drive  Space/Shift: Boost  R: Reset Boat  0: Reset Tuning  Tab: HUD", 12, kWindowHeight - 22, 13, Fade(WHITE, 0.82f));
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

    BoatTuning tuning;
    BoatState prevBoat;
    BoatState currBoat;
    WakeRingBuffer<512> wake;
    LatchedInput input;

    PixelCamera pixelCam;
    pixelCam.Init(kBufferWidth, kBufferHeight, currBoat.pos);

    double accumulator = 0.0;
    bool showHud = true;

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

            if (input.resetPressed)
            {
                currBoat = BoatState{};
                prevBoat = currBoat;
                wake.Clear();
                pixelCam.Init(kBufferWidth, kBufferHeight, currBoat.pos);
            }
            else
            {
                prevBoat = currBoat;
                StepBoat(currBoat, input, tuning, static_cast<float>(kFixedDt));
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
        ClearBackground(Color{16, 40, 58, 255});
        BeginMode2D(pixelCam.cam);
        DrawStaticWorldGrid(pixelCam.cam.target);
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
            DrawDebugHud(renderBoat, tuning, wake.ActiveCount());
        }
        EndDrawing();
    }

    UnloadRenderTexture(target);
    CloseWindow();
    return 0;
}
