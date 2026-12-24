#pragma once

#include "raylib.h"
#include <cmath>

struct PixelCamera
{
    Camera2D cam{};
    Vector2 smoothTarget{0.0f, 0.0f};
    Vector2 subPixelOffset{0.0f, 0.0f};

    float lookAheadDistance = 48.0f;
    float smoothSpeed = 8.0f;

    void Init(int bufferWidth, int bufferHeight, Vector2 startPos)
    {
        smoothTarget = startPos;
        cam.offset = {bufferWidth * 0.5f, bufferHeight * 0.5f};
        cam.target = {std::floor(startPos.x), std::floor(startPos.y)};
        cam.rotation = 0.0f;
        cam.zoom = 1.0f;
        subPixelOffset = {0.0f, 0.0f};
    }

    // lookDir: normalized movement/facing vector (or {0,0} when stationary)
    void Update(Vector2 focusPos, Vector2 lookDir, float dt)
    {
        const Vector2 desired = {
            focusPos.x + lookDir.x * lookAheadDistance,
            focusPos.y + lookDir.y * lookAheadDistance};

        const float alpha = 1.0f - std::exp(-smoothSpeed * dt);
        smoothTarget.x += (desired.x - smoothTarget.x) * alpha;
        smoothTarget.y += (desired.y - smoothTarget.y) * alpha;

        cam.target.x = std::floor(smoothTarget.x);
        cam.target.y = std::floor(smoothTarget.y);

        subPixelOffset.x = smoothTarget.x - cam.target.x;
        subPixelOffset.y = smoothTarget.y - cam.target.y;
    }

    Rectangle GetUpscaleDestRect(int bufferWidth, int bufferHeight, float scale) const
    {
        return {
            -(1.0f + subPixelOffset.x) * scale,
            -(1.0f + subPixelOffset.y) * scale,
            static_cast<float>(bufferWidth) * scale,
            static_cast<float>(bufferHeight) * scale};
    }
};
