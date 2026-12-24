#pragma once

#include "archipelago.hpp"
#include "boat.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

struct HullCollisionConfig
{
    float gradEps = 4.0f;      // Finite-difference step (world px)
    float restitution = 0.35f; // Bounce elasticity on land impact
    float pushStep = 1.0f;     // Push-out increment (world px)
    int maxPushIters = 24;

    float minDamageSpeed = 40.0f; // Impact normal speed threshold (px/s)
    float baseDamage = 5.0f;      // Minimum HP loss per qualifying impact
    float damageScale = 0.18f;    // Extra HP per px/s above threshold
};

struct HullCollisionResult
{
    bool inShallows = false;
    bool hitLand = false;
    bool tookDamage = false;
    float damageAmount = 0.0f;
    Vector2 normal{0.0f, 0.0f};
};

// Matches the drawn boat hull coordinates (fx = forward, rx = starboard)
inline constexpr std::array<Vector2, 11> kBoatHullSamplePts{{
    {0.0f, 0.0f},
    {10.0f, 0.0f},   // Bow
    {6.5f, -2.25f},  // Port bow shoulder
    {6.5f, 2.25f},   // Starboard bow shoulder
    {3.0f, -4.5f},   // Port forward chine
    {3.0f, 4.5f},    // Starboard forward chine
    {-2.0f, -4.25f}, // Port midship
    {-2.0f, 4.25f},  // Starboard midship
    {-7.0f, -4.0f},  // Port stern
    {-7.0f, 4.0f},   // Starboard stern
    {-7.0f, 0.0f},   // Stern center
}};

inline Vector2 BoatLocalToWorld(const BoatState &boat, float fx, float rx)
{
    const float c = std::cos(boat.angle);
    const float sn = std::sin(boat.angle);
    return {
        boat.pos.x + c * fx - sn * rx,
        boat.pos.y + sn * fx + c * rx};
}

inline bool IsBoatInShallows(const BoatState &boat, const Archipelago &map)
{
    for (const Vector2 &lp : kBoatHullSamplePts)
    {
        const Vector2 wp = BoatLocalToWorld(boat, lp.x, lp.y);
        const float h = map.SampleElevation(wp.x, wp.y);
        if (h >= ArchipelagoConfig::kMidMax && h < ArchipelagoConfig::kShallowsMax)
            return true;
    }
    return false;
}

inline HullCollisionResult ResolveArchipelagoCollision(
    BoatState &boat,
    const Archipelago &map,
    const BoatTuning &tuning,
    const HullCollisionConfig &cfg = {})
{
    HullCollisionResult res{};

    auto sampleHull = [&](float &maxH, Vector2 &deepestPt, bool &touchesShallows)
    {
        maxH = -1.0f;
        deepestPt = boat.pos;
        touchesShallows = false;
        for (const Vector2 &lp : kBoatHullSamplePts)
        {
            const Vector2 wp = BoatLocalToWorld(boat, lp.x, lp.y);
            const float h = map.SampleElevation(wp.x, wp.y);
            if (h >= ArchipelagoConfig::kMidMax && h < ArchipelagoConfig::kShallowsMax)
            {
                touchesShallows = true;
            }
            if (h > maxH)
            {
                maxH = h;
                deepestPt = wp;
            }
        }
    };

    float maxH = 0.0f;
    Vector2 deepestPt{};
    bool touchesShallows = false;
    sampleHull(maxH, deepestPt, touchesShallows);

    boat.inShallows = touchesShallows;
    res.inShallows = touchesShallows;

    if (maxH < ArchipelagoConfig::kShallowsMax)
        return res;

    res.hitLand = true;

    // 1. Shoreline normal pointing into water = negative elevation gradient
    const float eps = cfg.gradEps;
    const float gx = (map.SampleElevation(deepestPt.x + eps, deepestPt.y) -
                      map.SampleElevation(deepestPt.x - eps, deepestPt.y)) /
                     (2.0f * eps);
    const float gy = (map.SampleElevation(deepestPt.x, deepestPt.y + eps) -
                      map.SampleElevation(deepestPt.x, deepestPt.y - eps)) /
                     (2.0f * eps);

    Vector2 n = {-gx, -gy};
    float nLen = std::hypot(n.x, n.y);

    // Fallback: normalized vector toward the nearest spine waypoint
    if (nLen < 1e-4f)
    {
        const Vec2f wp = map.NearestSpineWaypoint({boat.pos.x, boat.pos.y});
        n = {wp.x - boat.pos.x, wp.y - boat.pos.y};
        nLen = std::hypot(n.x, n.y);
    }
    if (nLen > 1e-6f)
    {
        n.x /= nLen;
        n.y /= nLen;
    }
    else
    {
        n = {0.0f, -1.0f};
    }
    res.normal = n;

    // 2. Push boat out of land
    for (int iter = 0; iter < cfg.maxPushIters; ++iter)
    {
        boat.pos.x += n.x * cfg.pushStep;
        boat.pos.y += n.y * cfg.pushStep;
        sampleHull(maxH, deepestPt, touchesShallows);
        if (maxH < ArchipelagoConfig::kShallowsMax)
            break;
    }

    boat.inShallows = touchesShallows;
    res.inShallows = touchesShallows;

    // 3. Reflect velocity only when moving into land (dot(v, n) < 0)
    const float vn = boat.vel.x * n.x + boat.vel.y * n.y;
    if (vn < 0.0f)
    {
        const float impulse = -(1.0f + cfg.restitution) * vn;
        boat.vel.x += impulse * n.x;
        boat.vel.y += impulse * n.y;
        UpdateBoatSpeedAndSlip(boat, tuning);

        // 4. Hull damage with invulnerability cooldown & Hull upgrade resistance
        const float impactSpeed = -vn;
        if (boat.invulnTimer <= 0.0f && impactSpeed >= cfg.minDamageSpeed)
        {
            res.tookDamage = true;
            const float rawDamage = cfg.baseDamage + (impactSpeed - cfg.minDamageSpeed) * cfg.damageScale;
            res.damageAmount = rawDamage * tuning.impactDamageMult;
            boat.hullHp = std::max(0.0f, boat.hullHp - res.damageAmount);
            boat.invulnTimer = tuning.invulnDuration;
            boat.impactFlashTimer = tuning.damageFlashDuration;
        }
    }

    return res;
}

// Swept segment-plane test against the finish gate perpendicular to the final spine segment.
inline bool HasCrossedFinishGate(
    float prevX,
    float prevY,
    float currX,
    float currY,
    const Archipelago &map)
{
    if (map.spine.size() < 2)
        return false;

    const Vec2f p0 = map.spine[map.spine.size() - 2];
    const Vec2f p1 = map.spine.back();

    float tx = p1.x - p0.x;
    float ty = p1.y - p0.y;
    const float len = std::hypot(tx, ty);
    if (len < 1e-4f)
        return false;
    tx /= len;
    ty /= len;

    const float dPrev = (prevX - p1.x) * tx + (prevY - p1.y) * ty;
    const float dCurr = (currX - p1.x) * tx + (currY - p1.y) * ty;

    if (!(dPrev < 0.0f && dCurr >= 0.0f))
        return false;

    const float denom = dCurr - dPrev;
    const float t = (denom > 1e-6f) ? (-dPrev / denom) : 1.0f;
    const float hitX = prevX + (currX - prevX) * t;
    const float hitY = prevY + (currY - prevY) * t;

    const float nx = -ty;
    const float ny = tx;
    const float lateralDist = std::abs((hitX - p1.x) * nx + (hitY - p1.y) * ny);

    const float gateHalfWidth = !map.spineHalfWidths.empty()
                                    ? map.spineHalfWidths.back() * 1.15f
                                    : map.cfg.halfWidth * 1.15f;
    return lateralDist <= gateHalfWidth;
}

// Collects any outer-apex pickups within radius of the boat; returns {collectedCount, totalValue}.
inline std::pair<int32_t, int32_t> CollectNearbyPickups(
    const BoatState &boat,
    Archipelago &map,
    float collectRadius = 15.0f)
{
    const float r2 = collectRadius * collectRadius;
    int32_t count = 0;
    int32_t value = 0;
    for (DriftPickup &p : map.pickups)
    {
        if (p.collected)
            continue;
        const float dx = boat.pos.x - p.pos.x;
        const float dy = boat.pos.y - p.pos.y;
        if (dx * dx + dy * dy <= r2)
        {
            p.collected = true;
            ++count;
            value += p.value;
        }
    }
    return {count, value};
}
