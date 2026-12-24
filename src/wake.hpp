#pragma once

#include "boat.hpp"
#include "raylib.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

struct WakeParticle
{
    Vector2 pos{0.0f, 0.0f};
    Vector2 vel{0.0f, 0.0f};
    float age = 0.0f;
    float lifetime = 0.0f;
    float startSize = 2.0f;
    float endSize = 5.0f;
    bool highlight = false;
    bool active = false;
};

struct KelvinNode
{
    Vector2 pos{0.0f, 0.0f};
    Vector2 fwd{0.0f, -1.0f};
    Vector2 right{1.0f, 0.0f};
    float age = 0.0f;
    float lifetime = 0.0f;
    float expandRate = 0.0f;
    float intensity = 0.0f;
    bool hasFeather = false;
    bool hasTransverse = false;
    bool breakBefore = false;
    bool active = false;
};

template <std::size_t Capacity = 512>
class WakeRingBuffer
{
public:
    static constexpr std::size_t kKelvinCapacity = 72;

    void Clear()
    {
        for (auto &p : buffer_)
        {
            p.active = false;
        }
        for (auto &n : kelvin_)
        {
            n.active = false;
        }
        head_ = 0;
        kelvinHead_ = 0;
        kelvinCount_ = 0;
        wakeAccum_ = 0.0f;
        sprayAccum_ = 0.0f;
        kelvinEmitAccum_ = 0.0f;
        featherDistAccum_ = 0.0f;
        transverseDistAccum_ = 0.0f;
        kelvinNeedsBreak_ = true;
    }

    void EmitForBoat(const BoatState &boat, const BoatTuning &tuning, float dt)
    {
        if (boat.speed < tuning.minSlipSpeed)
        {
            wakeAccum_ = 0.0f;
            sprayAccum_ = 0.0f;
            kelvinEmitAccum_ = 0.0f;
            kelvinNeedsBreak_ = true;
            return;
        }

        const float c = std::cos(boat.angle);
        const float sn = std::sin(boat.angle);
        const Vector2 forward = {c, sn};
        const Vector2 right = {-sn, c};
        const float speedNorm = std::clamp(boat.speed / tuning.maxSpeed, 0.0f, 1.3f);

        // --- Subtle narrow Kelvin wake cone nodes ---
        const float stepDist = boat.speed * dt;
        featherDistAccum_ += stepDist;
        transverseDistAccum_ += stepDist;
        kelvinEmitAccum_ += dt;

        constexpr float kKelvinEmitInterval = 0.032f;
        if (kelvinEmitAccum_ >= kKelvinEmitInterval)
        {
            kelvinEmitAccum_ -= kKelvinEmitInterval;

            const Vector2 velFwd = {boat.vel.x / boat.speed, boat.vel.y / boat.speed};
            const Vector2 velRight = {-velFwd.y, velFwd.x};
            const Vector2 apex = {
                boat.pos.x + velFwd.x * 4.0f,
                boat.pos.y + velFwd.y * 4.0f};

            bool emitFeather = false;
            if (featherDistAccum_ >= 13.0f)
            {
                featherDistAccum_ = std::fmod(featherDistAccum_, 13.0f);
                emitFeather = true;
            }

            bool emitTransverse = false;
            if (transverseDistAccum_ >= 20.0f)
            {
                transverseDistAccum_ = std::fmod(transverseDistAccum_, 20.0f);
                emitTransverse = true;
            }

            // Narrow ~12 deg half-angle (tan(12 deg) ~= 0.21)
            const float expandRate = boat.speed * 0.21f;
            const float intensity = std::clamp(speedNorm * (boat.boosting ? 0.90f : 0.72f), 0.12f, 0.90f);
            PushKelvin(
                apex,
                velFwd,
                velRight,
                1.05f + speedNorm * 0.25f,
                expandRate,
                intensity,
                emitFeather,
                emitTransverse,
                kelvinNeedsBreak_);
            kelvinNeedsBreak_ = false;
        }

        // --- Twin stern wake + jet boost bubbles ---
        const float wakeRate = 14.0f + speedNorm * 28.0f + (boat.boosting ? 40.0f : 0.0f);
        wakeAccum_ += wakeRate * dt;
        while (wakeAccum_ >= 1.0f)
        {
            wakeAccum_ -= 1.0f;
            const float side = (NextRand01() < 0.5f) ? -1.0f : 1.0f;
            const float lateralSpread = boat.boosting ? RandRange(0.0f, 2.2f) : RandRange(2.0f, 3.6f);
            const Vector2 spawn = {
                boat.pos.x - forward.x * 7.0f + right.x * (side * lateralSpread),
                boat.pos.y - forward.y * 7.0f + right.y * (side * lateralSpread)};
            const float kickBack = boat.boosting ? RandRange(24.0f, 52.0f) : RandRange(8.0f, 20.0f);
            const float kickOut = side * RandRange(4.0f, 14.0f);
            const Vector2 vel = {
                -forward.x * kickBack + right.x * kickOut,
                -forward.y * kickBack + right.y * kickOut};
            Push(
                spawn,
                vel,
                boat.boosting ? RandRange(0.38f, 0.65f) : RandRange(0.45f, 0.85f),
                boat.boosting ? 2.5f : 1.6f,
                boat.boosting ? 5.5f : 4.2f,
                boat.boosting);
        }

        // --- Slip-angle driven carving spray on the outer sliding chine ---
        const float absSlip = std::abs(boat.slipAngle);
        constexpr float kSlipDeadzone = 0.08f; // ~4.6 deg
        if (absSlip > kSlipDeadzone)
        {
            const float slipFactor = std::clamp((absSlip - kSlipDeadzone) / 0.75f, 0.0f, 1.0f);
            const float side = (boat.slipAngle >= 0.0f) ? 1.0f : -1.0f;
            const float sprayRate = slipFactor * 95.0f * (0.35f + 0.65f * speedNorm);

            sprayAccum_ += sprayRate * dt;
            while (sprayAccum_ >= 1.0f)
            {
                sprayAccum_ -= 1.0f;
                const float along = RandRange(-6.0f, 5.5f);
                const Vector2 spawn = {
                    boat.pos.x + forward.x * along + right.x * (side * 3.8f),
                    boat.pos.y + forward.y * along + right.y * (side * 3.8f)};
                const float outward = side * RandRange(16.0f, 44.0f) * (0.5f + 0.5f * slipFactor);
                const float back = RandRange(4.0f, 20.0f);
                const Vector2 vel = {
                    right.x * outward - forward.x * back,
                    right.y * outward - forward.y * back};
                Push(
                    spawn,
                    vel,
                    RandRange(0.30f, 0.62f),
                    RandRange(1.5f, 2.8f),
                    RandRange(3.5f, 6.2f),
                    slipFactor > 0.35f);
            }
        }
        else
        {
            sprayAccum_ = 0.0f;
        }
    }

    void Update(float dt)
    {
        const float drag = std::exp(-2.8f * dt);
        for (auto &p : buffer_)
        {
            if (!p.active)
                continue;
            p.age += dt;
            if (p.age >= p.lifetime)
            {
                p.active = false;
                continue;
            }
            p.vel.x *= drag;
            p.vel.y *= drag;
            p.pos.x += p.vel.x * dt;
            p.pos.y += p.vel.y * dt;
        }

        for (auto &n : kelvin_)
        {
            if (!n.active)
                continue;
            n.age += dt;
            if (n.age >= n.lifetime)
            {
                n.active = false;
            }
        }
    }

    void Draw() const
    {
        DrawKelvinCone();

        for (const auto &p : buffer_)
        {
            if (!p.active)
                continue;
            const float t = p.age / p.lifetime;
            const float sizeF = p.startSize + (p.endSize - p.startSize) * t;
            const int size = std::max(1, static_cast<int>(std::round(sizeF)));
            const int half = size / 2;
            const float alphaF = (1.0f - t) * (1.0f - t);

            const Color base = p.highlight
                                   ? Color{240, 248, 255, static_cast<unsigned char>(235.0f * alphaF)}
                                   : Color{165, 205, 228, static_cast<unsigned char>(175.0f * alphaF)};

            DrawRectangle(
                static_cast<int>(std::round(p.pos.x)) - half,
                static_cast<int>(std::round(p.pos.y)) - half,
                size,
                size,
                base);
        }
    }

    std::size_t ActiveCount() const
    {
        std::size_t count = 0;
        for (const auto &p : buffer_)
        {
            if (p.active)
                ++count;
        }
        return count;
    }

private:
    std::array<WakeParticle, Capacity> buffer_{};
    std::size_t head_ = 0;
    float wakeAccum_ = 0.0f;
    float sprayAccum_ = 0.0f;
    uint32_t rngState_ = 0x13579BDFu;

    std::array<KelvinNode, kKelvinCapacity> kelvin_{};
    std::size_t kelvinHead_ = 0;
    std::size_t kelvinCount_ = 0;
    float kelvinEmitAccum_ = 0.0f;
    float featherDistAccum_ = 0.0f;
    float transverseDistAccum_ = 0.0f;
    bool kelvinNeedsBreak_ = true;

    static float KelvinHalfWidth(const KelvinNode &n)
    {
        return 2.0f + n.age * n.expandRate;
    }

    static Color ScaleAlpha(Color c, float factor)
    {
        const float a = std::clamp(static_cast<float>(c.a) * factor, 0.0f, 255.0f);
        return Color{c.r, c.g, c.b, static_cast<unsigned char>(a)};
    }

    void DrawKelvinCone() const
    {
        if (kelvinCount_ < 2)
            return;

        const std::size_t start = (kelvinHead_ + kKelvinCapacity - kelvinCount_) % kKelvinCapacity;
        const Color armBase = {198, 230, 248, 56};
        const Color featherBase = {216, 240, 252, 48};
        const Color transverseBase = {184, 220, 240, 30};

        // 1. Faint curved transverse ripples inside the cone
        for (std::size_t i = 0; i < kelvinCount_; ++i)
        {
            const KelvinNode &n = kelvin_[(start + i) % kKelvinCapacity];
            if (!n.active || !n.hasTransverse)
                continue;

            const float t = n.age / n.lifetime;
            const float fade = (1.0f - t) * (1.0f - t) * n.intensity;
            if (fade <= 0.03f)
                continue;

            const float w = KelvinHalfWidth(n);
            if (w < 5.0f)
                continue;

            constexpr int kArcSteps = 5;
            const float bowDepth = 1.5f + w * 0.18f;
            const Color arcCol = ScaleAlpha(transverseBase, fade);

            auto arcPoint = [&](float u) -> Vector2
            {
                const float lat = u * w * 0.80f;
                const float back = (1.0f - u * u) * bowDepth;
                return {
                    n.pos.x + n.right.x * lat - n.fwd.x * back,
                    n.pos.y + n.right.y * lat - n.fwd.y * back};
            };

            for (int s = 0; s < kArcSteps; ++s)
            {
                const float u0 = -1.0f + 2.0f * (static_cast<float>(s) / static_cast<float>(kArcSteps));
                const float u1 = -1.0f + 2.0f * (static_cast<float>(s + 1) / static_cast<float>(kArcSteps));
                DrawLineEx(arcPoint(u0), arcPoint(u1), 1.0f, arcCol);
            }
        }

        // 2. Soft light V-arms
        for (std::size_t i = 1; i < kelvinCount_; ++i)
        {
            const KelvinNode &prev = kelvin_[(start + i - 1) % kKelvinCapacity];
            const KelvinNode &curr = kelvin_[(start + i) % kKelvinCapacity];
            if (!prev.active || !curr.active || curr.breakBefore)
                continue;

            const float t = 0.5f * (prev.age / prev.lifetime + curr.age / curr.lifetime);
            const float fade = (1.0f - t) * (1.0f - t) * 0.5f * (prev.intensity + curr.intensity);
            if (fade <= 0.02f)
                continue;

            const float w0 = KelvinHalfWidth(prev);
            const float w1 = KelvinHalfWidth(curr);

            const Color armCol = ScaleAlpha(armBase, fade);
            const Color outerGlow = ScaleAlpha(armBase, fade * 0.45f);

            for (float side : {-1.0f, 1.0f})
            {
                const Vector2 p0 = {prev.pos.x + prev.right.x * (side * w0), prev.pos.y + prev.right.y * (side * w0)};
                const Vector2 p1 = {curr.pos.x + curr.right.x * (side * w1), curr.pos.y + curr.right.y * (side * w1)};

                const Vector2 g0 = {prev.pos.x + prev.right.x * (side * (w0 + 1.4f)), prev.pos.y + prev.right.y * (side * (w0 + 1.4f))};
                const Vector2 g1 = {curr.pos.x + curr.right.x * (side * (w1 + 1.4f)), curr.pos.y + curr.right.y * (side * (w1 + 1.4f))};

                DrawLineEx(g0, g1, 1.2f, outerGlow);
                DrawLineEx(p0, p1, 1.1f, armCol);
            }
        }

        // 3. Subtle light cusp featherlets along the edges
        for (std::size_t i = 0; i < kelvinCount_; ++i)
        {
            const KelvinNode &n = kelvin_[(start + i) % kKelvinCapacity];
            if (!n.active || !n.hasFeather)
                continue;

            const float t = n.age / n.lifetime;
            const float fade = (1.0f - t) * (1.0f - t) * n.intensity;
            if (fade <= 0.03f)
                continue;

            const float w = KelvinHalfWidth(n);
            const float featherLen = 3.0f + n.age * 6.5f;
            const Color fCol = ScaleAlpha(featherBase, fade);

            for (float side : {-1.0f, 1.0f})
            {
                const Vector2 outer = {
                    n.pos.x + n.right.x * (side * w),
                    n.pos.y + n.right.y * (side * w)};
                const Vector2 dir = {
                    -n.fwd.x * 0.88f - n.right.x * (side * 0.47f),
                    -n.fwd.y * 0.88f - n.right.y * (side * 0.47f)};
                const Vector2 inner = {
                    outer.x + dir.x * featherLen,
                    outer.y + dir.y * featherLen};
                DrawLineEx(outer, inner, 1.0f, fCol);
            }
        }
    }

    void PushKelvin(
        Vector2 pos,
        Vector2 fwd,
        Vector2 right,
        float lifetime,
        float expandRate,
        float intensity,
        bool hasFeather,
        bool hasTransverse,
        bool breakBefore)
    {
        KelvinNode &n = kelvin_[kelvinHead_];
        n.pos = pos;
        n.fwd = fwd;
        n.right = right;
        n.age = 0.0f;
        n.lifetime = lifetime;
        n.expandRate = expandRate;
        n.intensity = intensity;
        n.hasFeather = hasFeather;
        n.hasTransverse = hasTransverse;
        n.breakBefore = breakBefore;
        n.active = true;

        kelvinHead_ = (kelvinHead_ + 1) % kKelvinCapacity;
        if (kelvinCount_ < kKelvinCapacity)
        {
            ++kelvinCount_;
        }
    }

    void Push(Vector2 pos, Vector2 vel, float lifetime, float startSize, float endSize, bool highlight)
    {
        WakeParticle &p = buffer_[head_];
        p.pos = pos;
        p.vel = vel;
        p.age = 0.0f;
        p.lifetime = lifetime;
        p.startSize = startSize;
        p.endSize = endSize;
        p.highlight = highlight;
        p.active = true;
        head_ = (head_ + 1) % Capacity;
    }

    float NextRand01()
    {
        uint32_t x = rngState_;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rngState_ = x;
        return static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    }

    float RandRange(float lo, float hi)
    {
        return lo + (hi - lo) * NextRand01();
    }
};
