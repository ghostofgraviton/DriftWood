#pragma once

#include "FastNoiseLite.h"
#include "pcg32.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

struct Vec2f
{
    float x = 0.0f;
    float y = 0.0f;
};

struct DriftPickup
{
    Vec2f pos{};
    int32_t value = 15;
    bool collected = false;
};

struct ArchipelagoConfig
{
    int gridW = 256;
    int gridH = 256;
    float cellSize = 8.0f; // Base world size = 2048 x 2048 px

    float halfWidth = 64.0f;        // Nominal half-width at Start/Finish (world px)
    float minHalfWidth = 44.0f;     // Narrowest strait half-width (coreR = 24.2 px > boat radius)
    float maxHalfWidth = 92.0f;     // Widest lagoon half-width
    float widthNoiseFreq = 0.0022f; // Controls how often channel widens/narrows along arc length

    float coreRatio = 0.55f;       // Strictly zeroed inner channel = localHalfWidth * coreRatio
    float outerCarveRatio = 1.45f; // Carve mask reaches 1.0 at localHalfWidth * outerCarveRatio
    float spineMargin = 28.0f;     // Extra clearance between non-adjacent segments
    float edgeBorderPx = 24.0f;    // Seals outer map rim into jungle

    float stepLen = 110.0f;        // Control waypoint spacing (world px)
    float maxTurnRad = 0.62f;      // Max heading delta per control step (~35.5 deg)
    float maxYawFromNorth = 1.05f; // Bounds spine heading northward (~60 deg)
    int chaikinPasses = 2;

    float noiseFrequency = 0.0045f;
    int maxSpineAttempts = 128;

    // Elevation thresholds [0, 1]
    static constexpr float kDeepMax = 0.22f;
    static constexpr float kMidMax = 0.38f;
    static constexpr float kShallowsMax = 0.50f; // >= 0.50 is solid land
    static constexpr float kFoamMax = 0.54f;
    static constexpr float kSandMax = 0.66f;

    // v1.0 Stage progression: narrower channels (with hard playability floor),
    // sharper bends, and longer northward courses.
    static ArchipelagoConfig ForStage(int32_t stage)
    {
        ArchipelagoConfig cfg{};
        const int32_t s = std::max<int32_t>(1, stage) - 1;
        const float t = std::clamp(static_cast<float>(s) / 10.0f, 0.0f, 1.0f);

        // Progressively lengthen course (256 -> 384 cells = 2048 -> 3072 world px)
        cfg.gridH = 256 + std::min(128, s * 16);

        // Progressively narrow channel with hard playability floor (coreR >= 19.8 px > boat radius)
        cfg.halfWidth = std::max(48.0f, 64.0f - t * 16.0f);
        cfg.minHalfWidth = std::max(36.0f, 44.0f - t * 8.0f);
        cfg.maxHalfWidth = std::max(64.0f, 92.0f - t * 28.0f);

        // Increase maximum turn angles
        cfg.maxTurnRad = std::min(0.88f, 0.62f + t * 0.26f);
        cfg.maxYawFromNorth = std::min(1.18f, 1.05f + t * 0.13f);

        return cfg;
    }
};

struct Archipelago
{
    ArchipelagoConfig cfg{};
    uint64_t seed = 0;
    int attemptsUsed = 0;

    std::vector<Vec2f> spine;
    std::vector<float> spineHalfWidths; // Parallel to spine
    std::vector<float> spineArc;        // Cumulative arc length parallel to spine
    float totalSpineArc = 1.0f;

    std::vector<float> heightmap;     // [gridW * gridH], values in [0, 1]
    std::vector<DriftPickup> pickups; // Risky outer-apex Driftwood pickups

    float WorldWidth() const { return static_cast<float>(cfg.gridW) * cfg.cellSize; }
    float WorldHeight() const { return static_cast<float>(cfg.gridH) * cfg.cellSize; }
    Vec2f StartPos() const { return spine.empty() ? Vec2f{} : spine.front(); }
    Vec2f FinishPos() const { return spine.empty() ? Vec2f{} : spine.back(); }

    float HalfWidthAt(std::size_t idx) const
    {
        if (idx >= spineHalfWidths.size())
            return cfg.halfWidth;
        return spineHalfWidths[idx];
    }

    float GetCell(int gx, int gy) const
    {
        if (gx < 0 || gy < 0 || gx >= cfg.gridW || gy >= cfg.gridH)
            return 1.0f;
        return heightmap[static_cast<std::size_t>(gy) * cfg.gridW + gx];
    }

    // Bilinear elevation sample in world coordinates; out-of-bounds = solid land
    float SampleElevation(float wx, float wy) const
    {
        const float fx = wx / cfg.cellSize - 0.5f;
        const float fy = wy / cfg.cellSize - 0.5f;
        const int x0 = static_cast<int>(std::floor(fx));
        const int y0 = static_cast<int>(std::floor(fy));
        const float tx = fx - static_cast<float>(x0);
        const float ty = fy - static_cast<float>(y0);

        const float h00 = GetCell(x0, y0);
        const float h10 = GetCell(x0 + 1, y0);
        const float h01 = GetCell(x0, y0 + 1);
        const float h11 = GetCell(x0 + 1, y0 + 1);

        const float hx0 = h00 + (h10 - h00) * tx;
        const float hx1 = h01 + (h11 - h01) * tx;
        return hx0 + (hx1 - hx0) * ty;
    }

    // Returns normalized [0..1] progress along the spine via closest segment projection
    float ComputeSpineProgress(Vec2f p) const
    {
        if (spine.size() < 2 || spineArc.size() != spine.size() || totalSpineArc <= 1e-4f)
            return 0.0f;

        float bestDistSq = std::numeric_limits<float>::max();
        float bestArc = 0.0f;

        for (std::size_t i = 0; i + 1 < spine.size(); ++i)
        {
            const Vec2f a = spine[i];
            const Vec2f b = spine[i + 1];
            const float t = ProjectOnSegmentT(p, a, b);
            const Vec2f q = {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)};
            const float d2 = DistSq(p, q);
            if (d2 < bestDistSq)
            {
                bestDistSq = d2;
                bestArc = spineArc[i] + t * (spineArc[i + 1] - spineArc[i]);
            }
        }
        return std::clamp(bestArc / totalSpineArc, 0.0f, 1.0f);
    }

    Vec2f NearestSpineWaypoint(Vec2f p) const
    {
        if (spine.empty())
            return p;

        float bestDistSq = std::numeric_limits<float>::max();
        Vec2f best = spine[0];
        for (const Vec2f &wp : spine)
        {
            const float d2 = DistSq(p, wp);
            if (d2 < bestDistSq)
            {
                bestDistSq = d2;
                best = wp;
            }
        }
        return best;
    }

    static float DistSq(Vec2f a, Vec2f b)
    {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        return dx * dx + dy * dy;
    }

    static float ProjectOnSegmentT(Vec2f p, Vec2f a, Vec2f b)
    {
        const float vx = b.x - a.x;
        const float vy = b.y - a.y;
        const float lenSq = vx * vx + vy * vy;
        if (lenSq < 1e-8f)
            return 0.0f;
        return std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / lenSq, 0.0f, 1.0f);
    }

    static Vec2f ClosestPointOnSegment(Vec2f p, Vec2f a, Vec2f b)
    {
        const float t = ProjectOnSegmentT(p, a, b);
        return {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)};
    }

    static float PointSegDistSq(Vec2f p, Vec2f a, Vec2f b)
    {
        return DistSq(p, ClosestPointOnSegment(p, a, b));
    }

    static float Cross2(Vec2f a, Vec2f b, Vec2f c)
    {
        return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    }

    static bool SegmentsIntersect(Vec2f a, Vec2f b, Vec2f c, Vec2f d)
    {
        const float d1 = Cross2(a, b, c);
        const float d2 = Cross2(a, b, d);
        const float d3 = Cross2(c, d, a);
        const float d4 = Cross2(c, d, b);
        return ((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f)) &&
               ((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f));
    }

    static float SegSegDistSq(Vec2f a, Vec2f b, Vec2f c, Vec2f d)
    {
        if (SegmentsIntersect(a, b, c, d))
            return 0.0f;
        const float m1 = std::min(PointSegDistSq(a, c, d), PointSegDistSq(b, c, d));
        const float m2 = std::min(PointSegDistSq(c, a, b), PointSegDistSq(d, a, b));
        return std::min(m1, m2);
    }

    static float Smoothstep(float edge0, float edge1, float x)
    {
        const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    bool Generate(uint64_t mapSeed, const ArchipelagoConfig &config = {}, int32_t stageForPickups = 1)
    {
        cfg = config;
        seed = mapSeed;
        attemptsUsed = 0;

        Pcg32 rng;
        rng.Seed(mapSeed, 0x9e3779b97f4a7c15ULL);

        const float wW = WorldWidth();
        const float wH = WorldHeight();
        const float maxW = std::max(cfg.halfWidth, cfg.maxHalfWidth);
        const float border = maxW * cfg.outerCarveRatio + cfg.cellSize * 4.0f;
        const float minClearance = 2.0f * maxW + cfg.spineMargin;
        const float minClearanceSq = minClearance * minClearance;
        constexpr float kNorthAngle = -1.57079632679f; // -PI/2 (-Y)

        const int maxWalkSteps = std::max(64, static_cast<int>(wH / (cfg.stepLen * 0.35f)));

        std::vector<Vec2f> ctrl;
        ctrl.reserve(static_cast<std::size_t>(maxWalkSteps));

        bool spineOk = false;
        for (int attempt = 1; attempt <= cfg.maxSpineAttempts; ++attempt)
        {
            attemptsUsed = attempt;
            ctrl.clear();

            Vec2f cur{rng.RangeFloat(border + 64.0f, wW - border - 64.0f), wH - border};
            float heading = kNorthAngle + rng.RangeFloat(-0.35f, 0.35f);
            ctrl.push_back(cur);

            bool boundsOk = true;
            for (int step = 0; step < maxWalkSteps && cur.y > border + cfg.stepLen * 0.85f; ++step)
            {
                float delta = rng.RangeFloat(-cfg.maxTurnRad, cfg.maxTurnRad);

                // Smooth proportional steering away from side walls
                constexpr float kWallWarnDist = 260.0f;
                if (cur.x < border + kWallWarnDist)
                {
                    const float p = 1.0f - std::clamp((cur.x - border) / kWallWarnDist, 0.0f, 1.0f);
                    delta += p * cfg.maxTurnRad * 1.15f;
                }
                else if (cur.x > wW - border - kWallWarnDist)
                {
                    const float p = 1.0f - std::clamp((wW - border - cur.x) / kWallWarnDist, 0.0f, 1.0f);
                    delta -= p * cfg.maxTurnRad * 1.15f;
                }

                heading = std::clamp(
                    heading + delta,
                    kNorthAngle - cfg.maxYawFromNorth,
                    kNorthAngle + cfg.maxYawFromNorth);

                Vec2f next{
                    cur.x + std::cos(heading) * cfg.stepLen,
                    cur.y + std::sin(heading) * cfg.stepLen};

                if (next.x < border || next.x > wW - border)
                {
                    const float inward = (cur.x < wW * 0.5f) ? 0.32f : -0.32f;
                    heading = kNorthAngle + inward;
                    next = {
                        cur.x + std::cos(heading) * cfg.stepLen,
                        cur.y + std::sin(heading) * cfg.stepLen};
                    if (next.x < border || next.x > wW - border)
                    {
                        boundsOk = false;
                        break;
                    }
                }

                if (next.y < border)
                {
                    next.y = border;
                }
                ctrl.push_back(next);
                cur = next;
            }

            if (!boundsOk || ctrl.size() < 6)
                continue;

            if (cur.y - border > 12.0f)
            {
                const float dy = cur.y - border;
                const float denom = std::max(0.25f, -std::sin(heading));
                const float dist = dy / denom;
                const float endX = std::clamp(cur.x + std::cos(heading) * dist, border, wW - border);
                ctrl.push_back({endX, border});
            }

            std::vector<Vec2f> smoothed = ChaikinSmooth(ctrl, cfg.chaikinPasses);
            if (!ValidateSpineClearance(smoothed, minClearanceSq, minClearance * 1.25f))
                continue;

            spine = std::move(smoothed);
            spineOk = true;
            break;
        }

        if (!spineOk)
            return false;

        BuildWidthProfile(rng);
        BuildHeightmap(rng);
        BuildOuterApexPickups(stageForPickups);
        return true;
    }

private:
    static std::vector<Vec2f> ChaikinSmooth(const std::vector<Vec2f> &pts, int passes)
    {
        std::vector<Vec2f> cur = pts;
        for (int p = 0; p < passes; ++p)
        {
            if (cur.size() < 3)
                break;
            std::vector<Vec2f> next;
            next.reserve(cur.size() * 2);
            next.push_back(cur.front());
            for (std::size_t i = 0; i + 1 < cur.size(); ++i)
            {
                const Vec2f a = cur[i];
                const Vec2f b = cur[i + 1];
                next.push_back({0.75f * a.x + 0.25f * b.x, 0.75f * a.y + 0.25f * b.y});
                next.push_back({0.25f * a.x + 0.75f * b.x, 0.25f * a.y + 0.75f * b.y});
            }
            next.push_back(cur.back());
            cur = std::move(next);
        }
        return cur;
    }

    static bool ValidateSpineClearance(
        const std::vector<Vec2f> &pts,
        float minClearanceSq,
        float minArcSep)
    {
        const std::size_t n = pts.size();
        if (n < 3)
            return false;

        std::vector<float> arc(n, 0.0f);
        for (std::size_t i = 1; i < n; ++i)
        {
            arc[i] = arc[i - 1] + std::sqrt(DistSq(pts[i - 1], pts[i]));
        }

        const std::size_t segCount = n - 1;
        for (std::size_t i = 0; i < segCount; ++i)
        {
            for (std::size_t j = i + 2; j < segCount; ++j)
            {
                if (arc[j] - arc[i + 1] < minArcSep)
                    continue;
                if (SegSegDistSq(pts[i], pts[i + 1], pts[j], pts[j + 1]) < minClearanceSq)
                    return false;
            }
        }
        return true;
    }

    void BuildWidthProfile(Pcg32 &rng)
    {
        const std::size_t n = spine.size();
        spineHalfWidths.resize(n, cfg.halfWidth);
        spineArc.assign(n, 0.0f);
        totalSpineArc = 1.0f;
        if (n < 2)
            return;

        for (std::size_t i = 1; i < n; ++i)
        {
            spineArc[i] = spineArc[i - 1] + std::sqrt(DistSq(spine[i - 1], spine[i]));
        }
        totalSpineArc = std::max(spineArc.back(), 1.0f);

        FastNoiseLite widthNoise;
        widthNoise.SetSeed(static_cast<int>(rng.NextU32() & 0x7fffffffu));
        widthNoise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        widthNoise.SetFractalType(FastNoiseLite::FractalType_FBm);
        widthNoise.SetFractalOctaves(2);
        widthNoise.SetFrequency(cfg.widthNoiseFreq);

        const float ySlice = rng.RangeFloat(-500.0f, 500.0f);
        for (std::size_t i = 0; i < n; ++i)
        {
            const float n01 = 0.5f * (widthNoise.GetNoise(spineArc[i], ySlice) + 1.0f);
            // Smooth S-curve pushes values toward distinct straits and lagoons
            const float shaped = Smoothstep(0.15f, 0.85f, n01);
            const float variedW = cfg.minHalfWidth + (cfg.maxHalfWidth - cfg.minHalfWidth) * shaped;

            // Ease Start and Finish ends back toward nominal halfWidth
            const float u = spineArc[i] / totalSpineArc;
            const float endBlend = std::min(Smoothstep(0.0f, 0.08f, u), Smoothstep(1.0f, 0.92f, u));
            spineHalfWidths[i] = cfg.halfWidth + (variedW - cfg.halfWidth) * endBlend;
        }
    }

    void BuildHeightmap(Pcg32 &rng)
    {
        const int W = cfg.gridW;
        const int H = cfg.gridH;
        const float wW = WorldWidth();
        const float wH = WorldHeight();
        const float cs = cfg.cellSize;

        // 1. Rasterize per-segment variable-width carve mask (1.0 = full land, 0.0 = core channel)
        std::vector<float> carveMask(static_cast<std::size_t>(W) * H, 1.0f);

        for (std::size_t i = 0; i + 1 < spine.size(); ++i)
        {
            const Vec2f a = spine[i];
            const Vec2f b = spine[i + 1];
            const float wA = spineHalfWidths[i];
            const float wB = spineHalfWidths[i + 1];
            const float segMaxOuterR = std::max(wA, wB) * cfg.outerCarveRatio;
            const int padCells = static_cast<int>(std::ceil(segMaxOuterR / cs)) + 1;

            const int minX = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) / cs)) - padCells);
            const int maxX = std::min(W - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) / cs)) + padCells);
            const int minY = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) / cs)) - padCells);
            const int maxY = std::min(H - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) / cs)) + padCells);

            for (int gy = minY; gy <= maxY; ++gy)
            {
                const float wy = (static_cast<float>(gy) + 0.5f) * cs;
                const std::size_t row = static_cast<std::size_t>(gy) * W;
                for (int gx = minX; gx <= maxX; ++gx)
                {
                    const float wx = (static_cast<float>(gx) + 0.5f) * cs;
                    const float t = ProjectOnSegmentT({wx, wy}, a, b);
                    const Vec2f q = {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)};
                    const float d2 = DistSq({wx, wy}, q);

                    const float localHalfW = wA + (wB - wA) * t;
                    const float outerR = localHalfW * cfg.outerCarveRatio;
                    if (d2 >= outerR * outerR)
                        continue;

                    const float coreR = localHalfW * cfg.coreRatio;
                    float mask = 0.0f;
                    if (d2 > coreR * coreR)
                    {
                        mask = Smoothstep(coreR, outerR, std::sqrt(d2));
                    }

                    float &cellMask = carveMask[row + gx];
                    if (mask < cellMask)
                    {
                        cellMask = mask;
                    }
                }
            }
        }

        // 2. FastNoiseLite FBm multiplied by variable-width carve mask
        FastNoiseLite noise;
        noise.SetSeed(static_cast<int>(rng.NextU32() & 0x7fffffffu));
        noise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        noise.SetFractalType(FastNoiseLite::FractalType_FBm);
        noise.SetFractalOctaves(4);
        noise.SetFrequency(cfg.noiseFrequency);

        heightmap.resize(static_cast<std::size_t>(W) * H);

        for (int gy = 0; gy < H; ++gy)
        {
            const float wy = (static_cast<float>(gy) + 0.5f) * cs;
            const std::size_t row = static_cast<std::size_t>(gy) * W;
            for (int gx = 0; gx < W; ++gx)
            {
                const float mask = carveMask[row + gx];
                if (mask <= 0.0f)
                {
                    heightmap[row + gx] = 0.0f; // Guaranteed unobstructed core channel
                    continue;
                }

                const float wx = (static_cast<float>(gx) + 0.5f) * cs;
                const float n01 = 0.5f * (noise.GetNoise(wx, wy) + 1.0f);
                const float rawLand = std::clamp(0.32f + 0.72f * n01, 0.0f, 1.0f);
                float h = mask * rawLand;

                // Seal outer map rim into jungle
                const float edgeDist = std::min({wx, wW - wx, wy, wH - wy});
                if (edgeDist < cfg.edgeBorderPx)
                {
                    const float edgeMask = 1.0f - Smoothstep(0.0f, cfg.edgeBorderPx, edgeDist);
                    h = std::max(h, edgeMask * 0.90f);
                }

                heightmap[row + gx] = h;
            }
        }
    }

    // Places Driftwood pickups on the outside of sharp bends (risky outer-apex lines)
    void BuildOuterApexPickups(int32_t stage)
    {
        pickups.clear();
        const std::size_t n = spine.size();
        if (n < 8)
            return;

        constexpr float kMinArcSpacing = 220.0f;
        float lastPlacedArc = -kMinArcSpacing;
        const int32_t pickupVal = 8 + (std::max<int32_t>(1, stage) - 1);

        for (std::size_t i = 3; i + 3 < n; ++i)
        {
            const float u = spineArc[i] / totalSpineArc;
            if (u < 0.10f || u > 0.90f)
                continue;
            if (spineArc[i] - lastPlacedArc < kMinArcSpacing)
                continue;

            const Vec2f pPrev = spine[i - 2];
            const Vec2f pCurr = spine[i];
            const Vec2f pNext = spine[i + 2];

            Vec2f v1 = {pCurr.x - pPrev.x, pCurr.y - pPrev.y};
            Vec2f v2 = {pNext.x - pCurr.x, pNext.y - pCurr.y};
            const float l1 = std::hypot(v1.x, v1.y);
            const float l2 = std::hypot(v2.x, v2.y);
            if (l1 < 1e-3f || l2 < 1e-3f)
                continue;
            v1.x /= l1;
            v1.y /= l1;
            v2.x /= l2;
            v2.y /= l2;

            // Signed turn magnitude: positive = turning right, negative = turning left
            const float cross = v1.x * v2.y - v1.y * v2.x;
            if (std::abs(cross) < 0.14f)
                continue;

            // Outer apex is opposite the turn direction
            const Vec2f tangent = {v1.x + v2.x, v1.y + v2.y};
            const float tLen = std::hypot(tangent.x, tangent.y);
            if (tLen < 1e-3f)
                continue;
            const Vec2f rightN = {-tangent.y / tLen, tangent.x / tLen};
            const float outerSign = (cross > 0.0f) ? -1.0f : 1.0f;

            const float hw = HalfWidthAt(i);
            // Try risky outer-apex offset, stepping inward if it lands on shore
            for (float frac : {0.72f, 0.58f, 0.44f})
            {
                const Vec2f candidate = {
                    pCurr.x + rightN.x * (outerSign * hw * frac),
                    pCurr.y + rightN.y * (outerSign * hw * frac)};
                if (SampleElevation(candidate.x, candidate.y) < ArchipelagoConfig::kShallowsMax - 0.04f)
                {
                    pickups.push_back({candidate, pickupVal, false});
                    lastPlacedArc = spineArc[i];
                    break;
                }
            }
        }
    }
};
