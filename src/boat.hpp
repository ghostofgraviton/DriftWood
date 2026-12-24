#pragma once

#include "raylib.h"
#include <algorithm>
#include <cmath>

inline float WrapAngle(float angle)
{
    return std::remainder(angle, 2.0f * PI);
}

struct BoatTuning
{
    float forwardThrust = 260.0f;
    float reverseThrust = 120.0f;
    float forwardDrag = 1.35f;
    float lateralDrag = 2.00f;
    float shallowsForwardDragMult = 2.15f;
    float turnTorque = 14.0f;
    float rudderFlowFloor = 0.40f;
    float angularDrag = 6.0f;

    float maxSpeed = 155.0f;
    float maxReverseSpeed = 70.0f;
    float minSlipSpeed = 18.0f;

    float boostThrustMult = 1.65f;
    float boostMaxSpeedMult = 1.20f;
    float boostTurnTorqueMult = 0.62f;
    float boostDrainRate = 0.28f; // ~3.6 s full burn
    float boostRechargeRate = 0.25f;
    float boostRechargeDelay = 0.50f;
    float boostMinStartCharge = 0.15f;
    float boostEmptyFlashDuration = 1.25f;

    float maxHullHp = 100.0f;
    float impactDamageMult = 1.0f;
    float invulnDuration = 0.65f;
    float damageFlashDuration = 0.30f;

    void Reset()
    {
        *this = BoatTuning{};
    }

    void ApplySteps(int fwdStep, int latStep, int turnStep)
    {
        forwardDrag = std::clamp(forwardDrag + fwdStep * 0.10f, 0.10f, 8.00f);
        lateralDrag = std::clamp(lateralDrag + latStep * 0.20f, 0.20f, 12.00f);
        turnTorque = std::clamp(turnTorque + turnStep * 1.00f, 2.00f, 40.00f);
    }
};

struct LatchedInput
{
    // Continuous states (sampled per frame)
    bool throttle = false;
    bool reverse = false;
    bool steerLeft = false;
    bool steerRight = false;
    bool boostHeld = false;

    // One-shot states (OR-latched before fixed-step loop, cleared on step)
    bool boostPressed = false;
    bool resetPressed = false;
    bool resetTuningPressed = false;
    bool nextSeedPressed = false;

    // Discrete debug tuning steps (accumulated until a fixed step consumes them)
    int fwdDragStep = 0;
    int latDragStep = 0;
    int turnTorqueStep = 0;

    void LatchFromKeyboard()
    {
        throttle = IsKeyDown(KEY_W) || IsKeyDown(KEY_UP);
        reverse = IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN);
        steerLeft = IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT);
        steerRight = IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT);
        boostHeld = IsKeyDown(KEY_SPACE) || IsKeyDown(KEY_LEFT_SHIFT);

        boostPressed |= IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_LEFT_SHIFT);
        resetPressed |= IsKeyPressed(KEY_R);
        resetTuningPressed |= IsKeyPressed(KEY_ZERO);
        nextSeedPressed |= IsKeyPressed(KEY_N);

        if (IsKeyPressed(KEY_ONE))
            fwdDragStep -= 1;
        if (IsKeyPressed(KEY_TWO))
            fwdDragStep += 1;
        if (IsKeyPressed(KEY_THREE))
            latDragStep -= 1;
        if (IsKeyPressed(KEY_FOUR))
            latDragStep += 1;
        if (IsKeyPressed(KEY_FIVE))
            turnTorqueStep -= 1;
        if (IsKeyPressed(KEY_SIX))
            turnTorqueStep += 1;
    }

    void ConsumeOneShot()
    {
        boostPressed = false;
        resetPressed = false;
        resetTuningPressed = false;
        nextSeedPressed = false;
        fwdDragStep = 0;
        latDragStep = 0;
        turnTorqueStep = 0;
    }
};

struct BoatState
{
    Vector2 pos{0.0f, 0.0f};
    Vector2 vel{0.0f, 0.0f};
    float angle = -PI * 0.5f; // Facing up (-Y)
    float angularVel = 0.0f;
    float speed = 0.0f;
    float slipAngle = 0.0f; // Radians; forced to 0 below minSlipSpeed
    float boostCharge = 1.0f;
    float rechargeTimer = 0.0f;
    bool boosting = false;

    float boostEmptyFlashTimer = 0.0f; // Counts down when boost empties
    float effectClock = 0.0f;          // Drives dial flash pulse timing

    float hullHp = 100.0f;
    float invulnTimer = 0.0f;
    float impactFlashTimer = 0.0f;
    bool inShallows = false;
};

inline void UpdateBoatSpeedAndSlip(BoatState &s, const BoatTuning &t)
{
    s.speed = std::hypot(s.vel.x, s.vel.y);
    if (s.speed < t.minSlipSpeed)
    {
        s.slipAngle = 0.0f;
        return;
    }

    const float nc = std::cos(s.angle);
    const float nsn = std::sin(s.angle);
    const float newFwd = s.vel.x * nc + s.vel.y * nsn;
    const float newLat = s.vel.x * (-nsn) + s.vel.y * nc;
    s.slipAngle = std::atan2(newLat, std::max(std::abs(newFwd), 1e-4f));
}

inline void StepBoat(
    BoatState &s,
    const LatchedInput &in,
    const BoatTuning &t,
    float dt,
    float forwardDragMult = 1.0f)
{
    s.effectClock += dt;

    if (s.invulnTimer > 0.0f)
    {
        s.invulnTimer = std::max(0.0f, s.invulnTimer - dt);
    }
    if (s.impactFlashTimer > 0.0f)
    {
        s.impactFlashTimer = std::max(0.0f, s.impactFlashTimer - dt);
    }

    // 1. Rechargeable Boost state machine
    if (in.boostPressed && !s.boosting && s.boostCharge >= t.boostMinStartCharge)
    {
        s.boosting = true;
        s.boostEmptyFlashTimer = 0.0f;
    }

    if (s.boosting)
    {
        if (!in.boostHeld || s.boostCharge <= 0.0f)
        {
            s.boosting = false;
            s.rechargeTimer = t.boostRechargeDelay;
        }
        else
        {
            s.boostCharge = std::max(0.0f, s.boostCharge - t.boostDrainRate * dt);
            if (s.boostCharge <= 0.0f)
            {
                s.boosting = false;
                s.rechargeTimer = t.boostRechargeDelay;
                s.boostEmptyFlashTimer = t.boostEmptyFlashDuration;
            }
        }
    }
    else
    {
        if (s.rechargeTimer > 0.0f)
        {
            s.rechargeTimer = std::max(0.0f, s.rechargeTimer - dt);
        }
        else
        {
            s.boostCharge = std::min(1.0f, s.boostCharge + t.boostRechargeRate * dt);
        }
    }

    if (s.boostEmptyFlashTimer > 0.0f)
    {
        s.boostEmptyFlashTimer = std::max(0.0f, s.boostEmptyFlashTimer - dt);
    }

    // 2. Boat-local basis (screen space: Y down, right = starboard)
    const float c = std::cos(s.angle);
    const float sn = std::sin(s.angle);
    const Vector2 forward = {c, sn};
    const Vector2 right = {-sn, c};

    float vFwd = s.vel.x * forward.x + s.vel.y * forward.y;
    float vLat = s.vel.x * right.x + s.vel.y * right.y;

    // 3. Thrust (boost drives forward thrust with multiplier)
    if (s.boosting)
    {
        vFwd += t.forwardThrust * t.boostThrustMult * dt;
    }
    else if (in.throttle && !in.reverse)
    {
        vFwd += t.forwardThrust * dt;
    }
    else if (in.reverse && !in.throttle)
    {
        vFwd -= t.reverseThrust * dt;
    }

    // 4. Exponential drag in boat-local space (shallows multiply forward drag)
    vFwd *= std::exp(-(t.forwardDrag * forwardDragMult) * dt);
    vLat *= std::exp(-t.lateralDrag * dt);

    // 5. Speed cap (slight max-speed bump on boost; smooth bleed when boost ends)
    const float capFwd = t.maxSpeed * (s.boosting ? t.boostMaxSpeedMult : 1.0f);
    if (vFwd > capFwd)
    {
        vFwd = capFwd + (vFwd - capFwd) * std::exp(-8.0f * dt);
    }
    else if (vFwd < -t.maxReverseSpeed)
    {
        vFwd = -t.maxReverseSpeed;
    }

    // 6. Reconstruct world velocity & integrate position
    s.vel.x = forward.x * vFwd + right.x * vLat;
    s.vel.y = forward.y * vFwd + right.y * vLat;
    s.pos.x += s.vel.x * dt;
    s.pos.y += s.vel.y * dt;

    // 7. Rudder/jet torque (temporary turn-torque reduction while boosting)
    const float speedForTurn = std::hypot(s.vel.x, s.vel.y);
    const float steer = (in.steerRight ? 1.0f : 0.0f) - (in.steerLeft ? 1.0f : 0.0f);
    const float flowAuthority = std::clamp(speedForTurn / 55.0f, t.rudderFlowFloor, 1.0f);
    const float effTurnTorque = t.turnTorque * (s.boosting ? t.boostTurnTorqueMult : 1.0f);
    s.angularVel += steer * effTurnTorque * flowAuthority * dt;
    s.angularVel *= std::exp(-t.angularDrag * dt);
    s.angle = WrapAngle(s.angle + s.angularVel * dt);

    // 8. Speed & slip angle relative to new heading (clamped to 0 below threshold)
    UpdateBoatSpeedAndSlip(s, t);
}

inline BoatState InterpolateBoat(const BoatState &prev, const BoatState &curr, float alpha)
{
    BoatState out = curr;
    out.pos.x = prev.pos.x + (curr.pos.x - prev.pos.x) * alpha;
    out.pos.y = prev.pos.y + (curr.pos.y - prev.pos.y) * alpha;
    out.vel.x = prev.vel.x + (curr.vel.x - prev.vel.x) * alpha;
    out.vel.y = prev.vel.y + (curr.vel.y - prev.vel.y) * alpha;
    out.speed = prev.speed + (curr.speed - prev.speed) * alpha;
    out.slipAngle = prev.slipAngle + (curr.slipAngle - prev.slipAngle) * alpha;
    out.boostCharge = prev.boostCharge + (curr.boostCharge - prev.boostCharge) * alpha;
    out.boostEmptyFlashTimer = prev.boostEmptyFlashTimer + (curr.boostEmptyFlashTimer - prev.boostEmptyFlashTimer) * alpha;
    out.effectClock = prev.effectClock + (curr.effectClock - prev.effectClock) * alpha;
    out.hullHp = prev.hullHp + (curr.hullHp - prev.hullHp) * alpha;
    out.invulnTimer = prev.invulnTimer + (curr.invulnTimer - prev.invulnTimer) * alpha;
    out.impactFlashTimer = prev.impactFlashTimer + (curr.impactFlashTimer - prev.impactFlashTimer) * alpha;
    out.angle = WrapAngle(prev.angle + WrapAngle(curr.angle - prev.angle) * alpha);
    return out;
}
