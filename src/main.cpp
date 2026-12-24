#include "archipelago.hpp"
#include "archipelago_render.hpp"
#include "boat.hpp"
#include "boats.hpp"
#include "camera.hpp"
#include "collision.hpp"
#include "feel.hpp"
#include "game_state.hpp"
#include "hud.hpp"
#include "raylib.h"
#include "save_system.hpp"
#include "themes.hpp"
#include "ui.hpp"
#include "wake.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
    constexpr int kVirtualWidth = 960;
    constexpr int kVirtualHeight = 540;
    constexpr int kBufferWidth = kVirtualWidth + 2; // 1px overscan per edge for sub-pixel shift
    constexpr int kBufferHeight = kVirtualHeight + 2;
    constexpr int kWindowWidth = 960;
    constexpr int kWindowHeight = 540;
    constexpr float kScale = static_cast<float>(kWindowWidth) / static_cast<float>(kVirtualWidth);
    constexpr int kTargetFps = 60;

    constexpr double kFixedDt = 1.0 / 60.0;
    constexpr double kMaxFrameDt = 0.25;

    struct GameFonts
    {
        Font regular{};
        Font bold{};
        Font italic{};

        static Font LoadOrFallback(const char *path, int baseSize)
        {
            if (FileExists(path))
            {
                Font f = LoadFontEx(path, baseSize, nullptr, 0);
                if (f.texture.id != 0)
                {
                    GenTextureMipmaps(&f.texture);
                    SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
                    return f;
                }
            }
            return GetFontDefault();
        }

        static void UnloadIfCustom(Font &f)
        {
            if (f.texture.id != 0 && f.texture.id != GetFontDefault().texture.id)
            {
                UnloadFont(f);
            }
            f = Font{};
        }

        void Load()
        {
            regular = LoadOrFallback("assets/fonts/regular.otf", 28);
            bold = LoadOrFallback("assets/fonts/bold.otf", 64);
            italic = LoadOrFallback("assets/fonts/italic.otf", 28);
        }

        void Unload()
        {
            UnloadIfCustom(regular);
            UnloadIfCustom(bold);
            UnloadIfCustom(italic);
        }
    };
    void DrawUiText(const Font &font, const char *text, float x, float y, float fontSize, Color col, float spacing = 1.0f)
    {
        (void)font;
        (void)spacing;
        ui::Text(text, x, y, fontSize, col);
    }

    void DrawCenteredText(const Font &, const char *text, float y, float fontSize, Color col, float = 1.0f)
    {
        ui::Text(text, (kWindowWidth - ui::Measure(text, fontSize).x) * 0.5f, y, fontSize, col);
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

    void DrawPickups(const Archipelago &map, float clockSec)
    {
        const float pulse = 0.5f + 0.5f * std::sin(clockSec * 5.0f);
        for (const DriftPickup &p : map.pickups)
        {
            if (p.collected)
                continue;
            const int px = static_cast<int>(std::round(p.pos.x));
            const int py = static_cast<int>(std::round(p.pos.y));
            DrawCircle(px, py, 6.0f + pulse * 2.0f, Color{255, 220, 120, static_cast<unsigned char>(65 + 45 * pulse)});
            DrawRectangle(px - 3, py - 2, 6, 4, Color{212, 162, 92, 255});
            DrawRectangleLines(px - 3, py - 2, 6, 4, Color{92, 58, 28, 255});
            DrawRectangle(px - 1, py - 1, 2, 2, Color{255, 238, 170, 255});
        }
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

    void DrawBoat(const BoatState &b, const BoatTuning &tuning, bool showVectors, int model)
    {
        auto localToWorld = [&](float fx, float rx) -> Vector2
        {
            const Vector2 wp = BoatLocalToWorld(b, fx, rx);
            return {std::round(wp.x * 2.0f) * 0.5f, std::round(wp.y * 2.0f) * 0.5f};
        };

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

        const float flash = std::clamp(b.impactFlashTimer / tuning.damageFlashDuration, 0.0f, 1.0f);
        boats::Draw(model, {std::round(b.pos.x * 2) * 0.5f, std::round(b.pos.y * 2) * 0.5f}, b.angle, 1.2f, flash);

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

    bool DrawButton(const GameFonts &fonts, Rectangle rect, const char *label, bool selected, bool enabled = true, bool italicLabel = false)
    {
        const Vector2 mouse = GetMousePosition();
        const bool hovered = enabled && CheckCollisionPointRec(mouse, rect);
        const bool hot = enabled && (hovered || selected);
        ui::Panel(rect, !enabled ? ui::kWoodDark : (hot ? ui::kWoodLit : ui::kWood));
        const Vector2 sz = ui::Measure(label, 20);
        const float tx = rect.x + (rect.width - sz.x) * 0.5f, ty = rect.y + (rect.height - sz.y) * 0.5f;
        ui::Text(label, tx, ty, 20, enabled ? (hot ? ui::kGold : ui::kCream) : GRAY);
        if (hot)
            ui::Text(">", rect.x + 12, ty, 20, ui::kGold);
        (void)fonts;
        (void)italicLabel;
        const bool clicked = hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        if (clicked)
            sfx::Play(sfx::Click);
        return clicked;
    }
} // namespace

int main()
{
    ChangeDirectory(GetApplicationDirectory());

    SetConfigFlags(FLAG_WINDOW_HIGHDPI); // native Retina pixels
    InitWindow(kWindowWidth, kWindowHeight, "DriftWood");
    SetExitKey(KEY_NULL); // Handle Esc per-state instead of hard-exiting
    SetTargetFPS(kTargetFps);

    GameFonts fonts;
    fonts.Load();
    sfx::Init();

    RenderTexture2D target = LoadRenderTexture(kBufferWidth, kBufferHeight);
    SetTextureFilter(target.texture, TEXTURE_FILTER_POINT);

    const Rectangle sourceRec = {
        0.0f,
        0.0f,
        static_cast<float>(target.texture.width),
        -static_cast<float>(target.texture.height)};
    const Vector2 origin = {0.0f, 0.0f};

    driftwood::GameSession session;
    bool hasSave = driftwood::LoadProfile(session.profile);
    if (!hasSave)
    {
        // Keep an unreadable save instead of letting the next write destroy it
        std::error_code ec;
        const auto path = driftwood::GetSaveFilePath();
        if (std::filesystem::exists(path, ec))
            std::filesystem::copy_file(path, path.parent_path() / "profile.dat.bak",
                                       std::filesystem::copy_options::overwrite_existing, ec);
    }
    if (!theme::Unlocked(session.profile.theme, session.profile.highestStageCleared))
        session.profile.theme = 0;
    Juice juice;
    bool confirmNew = false;
    bool debugOn = false;
    float summaryAge = 0.0f;

    RenderTexture2D uiLayer = LoadRenderTexture(480, 270);
    SetTextureFilter(uiLayer.texture, TEXTURE_FILTER_POINT);

    Archipelago map;
    Texture2D mapTex{};
    BoatTuning tuning = boats::Tuning(session.profile);
    BoatState currBoat{};
    BoatState prevBoat{};
    WakeRingBuffer<512> wake;
    LatchedInput input;
    PixelCamera pixelCam;
    pixelCam.smoothSpeed = 12.0f;
    pixelCam.lookAheadDistance = 64.0f;
    int shopSelected = 0;

    auto loadStageWorld = [&](int32_t stage, uint64_t seedOverride = 0)
    {
        const uint64_t seed = (seedOverride != 0) ? seedOverride : driftwood::SeedForStage(stage);
        theme::active = session.profile.theme; // drop any locked preview
        const ArchipelagoConfig stageCfg = ArchipelagoConfig::ForStage(stage);
        if (!map.Generate(seed, stageCfg, stage))
        {
            map.Generate(1, ArchipelagoConfig{}, stage);
        }
        if (mapTex.id != 0)
        {
            UnloadTexture(mapTex);
        }
        mapTex = BakeArchipelagoTexture(map);

        tuning = boats::Tuning(session.profile);
        currBoat = MakeSpawnState(map, tuning);
        prevBoat = currBoat;
        wake.Clear();
        juice = Juice{};
        pixelCam.Init(kBufferWidth, kBufferHeight, currBoat.pos);
    };

    auto launchCurrentStage = [&](uint64_t seedOverride = 0)
    {
        loadStageWorld(session.profile.currentStage, seedOverride);
        session.StartRun(seedOverride, static_cast<int32_t>(map.pickups.size()));
    };

    // Initial background world for Title screen
    loadStageWorld(session.profile.currentStage);

    double accumulator = 0.0;
    float uiClock = 0.0f;
    bool showHud = true;
    bool showSpine = false;
    int dockSelected = 0;

    while (!WindowShouldClose())
    {
        double frameDt = static_cast<double>(GetFrameTime());
        if (frameDt < 0.0)
            frameDt = 0.0;
        if (frameDt > kMaxFrameDt)
            frameDt = kMaxFrameDt;
        uiClock += static_cast<float>(frameDt);
        juice.Update(static_cast<float>(frameDt));
        summaryAge = (session.state == driftwood::AppState::RunSummary) ? summaryAge + static_cast<float>(frameDt) : 0.0f;
        sfx::engine = 0.0f;
        sfx::hiss = 0.0f;

        if (session.state == driftwood::AppState::Playing)
        {
            if (IsKeyPressed(KEY_TAB))
                showHud = !showHud;
            if (IsKeyPressed(KEY_V))
                sfx::muted = !sfx::muted;
            if (IsKeyPressed(KEY_F1))
                debugOn = !debugOn;
            if (IsKeyPressed(KEY_M))
                showSpine = !showSpine;
            if (IsKeyPressed(KEY_ESCAPE))
            {
                session.ReturnToTitle();
                accumulator = 0.0;
            }
            else
            {
                input.LatchFromKeyboard();
                if (juice.hitStop > 0.0f)
                    juice.hitStop -= static_cast<float>(frameDt);
                else
                    accumulator += frameDt;
                sfx::engine = 0.15f + 0.85f * std::min(currBoat.speed / tuning.maxSpeed, 1.2f) / 1.2f;
                sfx::hiss = std::min(std::abs(currBoat.slipAngle) * 1.5f, 1.0f);

                while (accumulator >= kFixedDt)
                {
                    if (session.state != driftwood::AppState::Playing)
                    {
                        accumulator = 0.0;
                        break;
                    }

                    if (debugOn)
                    {
                        if (input.resetTuningPressed)
                            tuning = boats::Tuning(session.profile);
                        tuning.ApplySteps(input.fwdDragStep, input.latDragStep, input.turnTorqueStep);
                    }

                    if (input.resetPressed)
                    {
                        launchCurrentStage(session.run.seed);
                        input.ConsumeOneShot();
                        accumulator = 0.0;
                        break;
                    }

                    prevBoat = currBoat;
                    currBoat.inShallows = IsBoatInShallows(currBoat, map);
                    const float fwdDragMult = currBoat.inShallows ? tuning.shallowsForwardDragMult : 1.0f;

                    const bool wasBoosting = currBoat.boosting;
                    StepBoat(currBoat, input, tuning, static_cast<float>(kFixedDt), fwdDragMult);
                    if (ResolveArchipelagoCollision(currBoat, map, tuning).tookDamage)
                    {
                        juice.Hit();
                        session.run.DropCombo();
                    }
                    const bool sliding = std::abs(currBoat.slipAngle) >= 0.14f && currBoat.speed >= tuning.minSlipSpeed;
                    const int32_t before = session.run.driftEarned;
                    session.run.TickCombo(sliding, static_cast<float>(kFixedDt));
                    if (session.run.driftEarned > before)
                        juice.Bank(currBoat.pos, session.run.driftEarned - before);
                    if (currBoat.boosting && !wasBoosting)
                        juice.Boost();
                    input.ConsumeOneShot();

                    session.run.elapsedTime += static_cast<float>(kFixedDt);

                    // 1. Collect risky outer-apex pickups
                    const auto [gotCount, gotValue] = CollectNearbyPickups(currBoat, map);
                    if (gotCount > 0)
                    {
                        session.run.pickupsCollected += gotCount;
                        session.run.pickupEarned += gotValue;
                        juice.Pickup(currBoat.pos, gotValue);
                    }

                    // 2. Spine-progress-gated drift currency (prevents farming in place)
                    const float progress = map.ComputeSpineProgress({currBoat.pos.x, currBoat.pos.y});
                    if (progress > session.run.maxSpineProgress)
                    {
                        const float deltaProg = progress - session.run.maxSpineProgress;
                        session.run.maxSpineProgress = progress;

                        const float absSlip = std::abs(currBoat.slipAngle);
                        constexpr float kDriftEarnMinSlip = 0.14f; // ~8 deg sustained slip
                        if (absSlip >= kDriftEarnMinSlip && currBoat.speed >= tuning.minSlipSpeed)
                        {
                            const float slipFactor = std::clamp((absSlip - kDriftEarnMinSlip) / 0.65f, 0.25f, 1.5f);
                            const float stageMult = 1.0f + 0.15f * static_cast<float>(session.run.stage - 1);
                            session.run.driftBankFrac += deltaProg * 50.0f * slipFactor * stageMult * session.run.ComboMult();
                        }
                    }

                    // 3. Zero-hull fail rule: immediate run end, keep drift/pickups, forfeit stage bonus
                    if (currBoat.hullHp <= 0.0f)
                    {
                        currBoat.hullHp = 0.0f;
                        session.EndRun(driftwood::RunEndReason::Wrecked);
                        hasSave = driftwood::SaveProfileAtomic(session.profile) || hasSave;
                        accumulator = 0.0;
                        break;
                    }

                    // 4. Swept finish-line crossing: award stage bonus, advance stage, save
                    if (HasCrossedFinishGate(prevBoat.pos.x, prevBoat.pos.y,
                                             currBoat.pos.x, currBoat.pos.y,
                                             map))
                    {
                        session.EndRun(driftwood::RunEndReason::Finished);
                        hasSave = driftwood::SaveProfileAtomic(session.profile) || hasSave;
                        accumulator = 0.0;
                        break;
                    }

                    wake.EmitForBoat(currBoat, tuning, static_cast<float>(kFixedDt));
                    wake.Update(static_cast<float>(kFixedDt));
                    accumulator -= kFixedDt;
                }
            }
        }
        else
        {
            accumulator = 0.0;
        }

        const float alpha = (session.state == driftwood::AppState::Playing)
                                ? static_cast<float>(accumulator / kFixedDt)
                                : 1.0f;
        const BoatState renderBoat = InterpolateBoat(prevBoat, currBoat, alpha);

        Vector2 lookDir = {
            renderBoat.vel.x / std::max(tuning.maxSpeed, 1.0f),
            renderBoat.vel.y / std::max(tuning.maxSpeed, 1.0f)};
        const float lookLen = std::hypot(lookDir.x, lookDir.y);
        if (lookLen > 1.0f)
        {
            lookDir.x /= lookLen;
            lookDir.y /= lookLen;
        }
        pixelCam.Update(renderBoat.pos, lookDir, static_cast<float>(frameDt));

        // 1. Render world into 482x272 off-screen buffer
        const Vector2 sh = juice.Shake(uiClock);
        pixelCam.cam.target.x += sh.x;
        pixelCam.cam.target.y += sh.y;
        BeginTextureMode(target);
        ClearBackground(theme::Active().grass);
        BeginMode2D(pixelCam.cam);
        DrawArchipelago(mapTex, map);
        DrawMarkersAndSpine(map, showSpine);
        DrawPickups(map, uiClock);
        wake.Draw();
        DrawBoat(renderBoat, tuning, showHud && session.state == driftwood::AppState::Playing, session.profile.boat);
        juice.DrawPopup();
        EndMode2D();
        EndTextureMode();

        // 2. Blit to 960x540 window + state-specific UI
        const Rectangle destRec = pixelCam.GetUpscaleDestRect(kBufferWidth, kBufferHeight, kScale);
        ui::BeginLayer(uiLayer);

        if (session.state == driftwood::AppState::Playing)
        {
            if (showHud)
            {
                hud::Draw(fonts.bold, renderBoat, tuning, map, session.run, kWindowWidth, kWindowHeight);
                if (session.run.elapsedTime < 5.0f)
                    DrawCenteredText(fonts.italic, "WASD drive   Space boost   R restart   Tab HUD   Esc title", 72.0f, 14.0f, Fade(WHITE, 0.85f));
                if (debugOn)
                    DrawUiText(fonts.regular, TextFormat("seed %llu  wake %zu  slip %+.0f  keys 1-6 tune, 0 reset", static_cast<unsigned long long>(session.run.seed), wake.ActiveCount(), renderBoat.slipAngle * RAD2DEG), 160.0f, 40.0f, 14.0f, YELLOW);
            }
        }
        else if (session.state == driftwood::AppState::Title)
        {
            DrawRectangle(0, 0, kWindowWidth, kWindowHeight, Fade(BLACK, 0.52f));
            ui::Panel({250.0f, 80.0f, 460.0f, 128.0f});
            DrawCenteredText(fonts.bold, "DRIFTWOOD", 100.0f, 60.0f, Color{255, 224, 140, 255}, 2.0f);
            DrawCenteredText(
                fonts.regular,
                TextFormat("Stage %d    Bank %d    Best %d",
                           session.profile.currentStage,
                           session.profile.driftwood,
                           session.profile.highestStageCleared),
                182.0f, 17.0f, Color{210, 235, 245, 255});

            const float bx = kWindowWidth * 0.5f - 160.0f;
            bool startNew = false;
            if (confirmNew)
            {
                DrawCenteredText(fonts.regular, "Erase stage, boats, unlocks and driftwood?", 225.0f, 20.0f, WHITE);
                if (DrawButton(fonts, {bx, 260.0f, 320.0f, 46.0f}, "Erase and start [Y]", false) || IsKeyPressed(KEY_Y))
                    startNew = true;
                else if (DrawButton(fonts, {bx, 318.0f, 320.0f, 46.0f}, "Keep my save [Esc]", true) || IsKeyPressed(KEY_ESCAPE))
                    confirmNew = false;
            }
            else if (hasSave)
            {
                if (DrawButton(fonts, {bx, 218.0f, 320.0f, 46.0f}, TextFormat("Continue, stage %d [Enter]", session.profile.currentStage), true) ||
                    IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE))
                    launchCurrentStage();
                else if (DrawButton(fonts, {bx, 270.0f, 320.0f, 46.0f}, "New game [N]", false) || IsKeyPressed(KEY_N))
                    confirmNew = true;
                else if (DrawButton(fonts, {bx, 322.0f, 320.0f, 46.0f}, "Upgrade dock [U]", false) || IsKeyPressed(KEY_U))
                    session.OpenDock();
                else if (DrawButton(fonts, {bx, 374.0f, 320.0f, 46.0f}, "Boat shop [B]", false) || IsKeyPressed(KEY_B))
                {
                    shopSelected = session.profile.boat;
                    session.state = driftwood::AppState::BoatShop;
                }
            }
            else if (DrawButton(fonts, {bx, 260.0f, 320.0f, 46.0f}, "New game [Enter]", true) ||
                     IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE))
                startNew = true;

            if (!confirmNew && !startNew && session.state == driftwood::AppState::Title)
            {
                const int cleared = session.profile.highestStageCleared;
                const char *label = theme::Unlocked(theme::active, cleared)
                                        ? TextFormat("Theme: %s [T]", theme::Active().name)
                                        : TextFormat("Locked: clear stage %d [T]", theme::kUnlockStage[theme::active]);
                if (DrawButton(fonts, {bx, 426.0f, 320.0f, 46.0f}, label, false) || IsKeyPressed(KEY_T))
                {
                    theme::active = (theme::active + 1) % theme::kCount;
                    if (theme::Unlocked(theme::active, cleared))
                    {
                        session.profile.theme = theme::active;
                        if (hasSave)
                            driftwood::SaveProfileAtomic(session.profile);
                    }
                    UnloadTexture(mapTex);
                    mapTex = BakeArchipelagoTexture(map);
                }
            }

            if (startNew)
            {
                session.profile = driftwood::PlayerProfile{};
                hasSave = driftwood::SaveProfileAtomic(session.profile);
                confirmNew = false;
                launchCurrentStage();
            }

            DrawCenteredText(fonts.italic, "WASD / Arrows to Drift   |   Space / Shift to Boost", 500.0f, 20.0f, Fade(WHITE, 0.80f));
        }
        else if (session.state == driftwood::AppState::RunSummary)
        {
            DrawRectangle(0, 0, kWindowWidth, kWindowHeight, Fade(BLACK, 0.66f));
            const Rectangle panel = {kWindowWidth * 0.5f - 230.0f, 92.0f, 460.0f, 356.0f};
            ui::Panel(panel, ui::kWoodDark);

            const bool won = (session.run.endReason == driftwood::RunEndReason::Finished);
            DrawCenteredText(fonts.bold,
                             won ? TextFormat("STAGE %d CLEARED!", session.run.stage) : "HULL WRECKED!",
                             110.0f, 34.0f, won ? Color{130, 245, 190, 255} : Color{255, 105, 90, 255}, 1.5f);

            const float lx = panel.x + 32.0f;
            DrawUiText(fonts.regular, TextFormat("Time: %.1f s   |   Progress: %.0f%%", session.run.elapsedTime, session.run.maxSpineProgress * 100.0f),
                       lx, 164.0f, 17.0f, LIGHTGRAY);
            DrawUiText(fonts.regular, TextFormat("Drift Earnings:         +%d DW", session.run.driftEarned), lx, 198.0f, 17.0f, WHITE);
            DrawUiText(fonts.regular, TextFormat("Outer-Apex Pickups:     +%d DW (%d/%d)", session.run.pickupEarned, session.run.pickupsCollected, session.run.pickupsTotal),
                       lx, 224.0f, 17.0f, WHITE);
            DrawUiText(won ? fonts.regular : fonts.italic,
                       won
                           ? TextFormat("Stage Completion Bonus: +%d DW", session.run.stageBonusEarned)
                           : "Stage Completion Bonus:  FORFEITED",
                       lx, 250.0f, 17.0f, won ? Color{130, 245, 190, 255} : Color{255, 125, 110, 255});

            DrawLine(static_cast<int>(lx), 282, static_cast<int>(panel.x + panel.width) - 32, 282, Fade(WHITE, 0.30f));
            DrawUiText(fonts.bold, TextFormat(won ? "Total Run Earnings:     +%d DW" : "Salvaged (50%%):     +%d DW", session.run.banked), lx, 294.0f, 19.0f, Color{255, 220, 120, 255});
            DrawUiText(fonts.regular, TextFormat("Bank Balance:           %d DW", session.profile.driftwood), lx, 322.0f, 17.0f, Color{200, 235, 250, 255});

            const Rectangle nextBtn = {panel.x + 28.0f, 372.0f, 196.0f, 46.0f};
            const Rectangle dockBtn = {panel.x + 236.0f, 372.0f, 196.0f, 46.0f};

            if (DrawButton(fonts, nextBtn, won ? TextFormat("STAGE %d [ENTER]", session.profile.currentStage) : "RETRY [ENTER]", true) ||
                (summaryAge > 0.35f && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE))))
            {
                launchCurrentStage();
            }
            if (DrawButton(fonts, dockBtn, "UPGRADE DOCK [U]", false) || IsKeyPressed(KEY_U))
            {
                session.OpenDock();
            }
        }
        else if (session.state == driftwood::AppState::BoatShop)
        {
            session.profile.driftwood = 99999; // TEST ONLY: delete this line when done
            DrawRectangle(0, 0, kWindowWidth, kWindowHeight, Fade(BLACK, 0.6f));
            if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A) || DrawButton(fonts, {120, 220, 90, 60}, "<", false))
                shopSelected = (shopSelected + boats::kCount - 1) % boats::kCount;
            if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D) || DrawButton(fonts, {750, 220, 90, 60}, ">", false))
                shopSelected = (shopSelected + 1) % boats::kCount;
            const boats::Model &m = boats::kModels[shopSelected];
            const bool owned = session.profile.ownedBoats & (1 << shopSelected);
            ui::Panel({250, 90, 460, 300}, ui::kWoodDark);
            DrawCenteredText(fonts.bold, TextFormat("%s  %d/%d", m.name, shopSelected + 1, boats::kCount), 108, 40, ui::kGold);
            boats::Draw(shopSelected, {480, 230}, -PI * 0.5f + std::sin(uiClock * 2.0f) * 0.25f, 6.0f);
            DrawCenteredText(fonts.regular, TextFormat("Speed %d%%   Hull %d%%", 85 + 5 * shopSelected, 70 + 10 * shopSelected), 352, 20, WHITE);
            DrawCenteredText(fonts.regular, TextFormat("Bank: %d driftwood", session.profile.driftwood), 50, 20, WHITE);
            const char *action = session.profile.boat == shopSelected ? "Equipped"
                                 : owned ? "Equip [Enter]" : TextFormat("Buy %d DW [Enter]", m.price);
            const bool can = owned || session.profile.driftwood >= m.price;
            if ((DrawButton(fonts, {320, 408, 320, 48}, action, can, can) || (can && IsKeyPressed(KEY_ENTER))) &&
                boats::BuyOrEquip(session.profile, shopSelected))
            {
                sfx::Play(sfx::Bank);
                tuning = boats::Tuning(session.profile);
                driftwood::SaveProfileAtomic(session.profile);
            }
            if (DrawButton(fonts, {320, 466, 320, 48}, "Back [Esc]", false) || IsKeyPressed(KEY_ESCAPE))
                session.ReturnToTitle();
        }
        else if (session.state == driftwood::AppState::DockUpgrades)
        {
            DrawRectangle(0, 0, kWindowWidth, kWindowHeight, Fade(BLACK, 0.72f));
            DrawCenteredText(fonts.bold, "UPGRADE DOCK", 26.0f, 36.0f, Color{255, 224, 140, 255}, 1.5f);
            DrawCenteredText(
                fonts.regular,
                TextFormat("BANK: %d DRIFTWOOD   |   NEXT STAGE: %d",
                           session.profile.driftwood,
                           session.profile.currentStage),
                68.0f, 17.0f, Color{200, 235, 250, 255});

            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W))
                dockSelected = (dockSelected + 4) % 5;
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))
                dockSelected = (dockSelected + 1) % 5;

            for (int i = 0; i < static_cast<int>(driftwood::UpgradeSlot::Count); ++i)
            {
                const auto slot = static_cast<driftwood::UpgradeSlot>(i);
                const int32_t lvl = session.profile.upgrades.Get(slot);
                const int32_t cost = driftwood::UpgradeCostForLevel(lvl);
                const bool maxed = (cost < 0);
                const bool canBuy = (!maxed && session.profile.driftwood >= cost);
                const bool isSel = (dockSelected == i);

                const Rectangle row = {110.0f, 108.0f + i * 64.0f, 740.0f, 54.0f};
                ui::Panel(row, isSel ? ui::kWood : ui::kWoodDark);

                DrawUiText(fonts.bold, driftwood::UpgradeName(slot), row.x + 16.0f, row.y + 7.0f, 19.0f, WHITE);
                DrawUiText(fonts.italic, driftwood::UpgradeDesc(slot), row.x + 16.0f, row.y + 30.0f, 14.0f, LIGHTGRAY);

                // Level pips
                for (int p = 0; p < driftwood::kMaxUpgradeLevel; ++p)
                {
                    const Rectangle pip = {row.x + 400.0f + p * 24.0f, row.y + 18.0f, 18.0f, 18.0f};
                    DrawRectangleRec(pip, (p < lvl) ? Color{120, 235, 200, 255} : Fade(WHITE, 0.14f));
                    DrawRectangleLinesEx(pip, 1.0f, Fade(WHITE, 0.45f));
                }

                const Rectangle buyBtn = {row.x + 530.0f, row.y + 9.0f, 192.0f, 36.0f};
                const char *buyLabel = maxed ? "MAXED" : TextFormat("BUY (%d DW)", cost);
                const bool clickedBuy = DrawButton(fonts, buyBtn, buyLabel, isSel && canBuy, canBuy, maxed);
                const bool keyBuy = isSel && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE));

                if ((clickedBuy || keyBuy) && session.TryBuyUpgrade(slot))
                {
                    tuning = boats::Tuning(session.profile);
                    driftwood::SaveProfileAtomic(session.profile);
                }
            }

            const Rectangle backBtn = {110.0f, 456.0f, 220.0f, 46.0f};
            const Rectangle launchBtn = {630.0f, 456.0f, 220.0f, 46.0f};

            if (DrawButton(fonts, backBtn, "TITLE [ESC]", false) || IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE))
            {
                session.ReturnToTitle();
            }
            if (DrawButton(fonts, launchBtn, TextFormat("LAUNCH STAGE %d [L]", session.profile.currentStage), false) || IsKeyPressed(KEY_L))
            {
                launchCurrentStage();
            }
        }

        ui::EndLayer();

        BeginDrawing();
        ClearBackground(BLACK);
        DrawTexturePro(target.texture, sourceRec, destRec, origin, 0.0f, WHITE);
        ui::DrawLayer(uiLayer);
        EndDrawing();
    }

    sfx::Shutdown();
    if (mapTex.id != 0)
        UnloadTexture(mapTex);
    UnloadRenderTexture(target);
    UnloadRenderTexture(uiLayer);
    fonts.Unload();
    CloseWindow();
    return 0;
}
