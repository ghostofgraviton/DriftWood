#pragma once
#include "raylib.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

// Procedural chiptune audio. Shared with the audio thread only through atomics.
namespace sfx
{
    enum Event { Coin, Thud, Boost, Click, Bank, kEvents };
    inline std::atomic<float> engine{0.0f}, hiss{0.0f};
    inline std::atomic<unsigned> events{0};
    inline std::atomic<int> chain{0};
    inline std::atomic<bool> muted{false};
    inline AudioStream stream{};
    inline void Play(Event e) { events.fetch_or(1u << e); }

    inline void Fill(void *data, unsigned int frames)
    {
        static float t[kEvents] = {9, 9, 9, 9, 9}, phase = 0, putt = 0, tone = 0, eng = 0, wash = 0, low = 0, pitch = 1;
        static uint32_t rng = 1;
        const unsigned ev = events.exchange(0);
        for (int i = 0; i < kEvents; ++i)
            if (ev & (1u << i)) t[i] = 0;
        if (ev & (1u << Coin)) pitch = std::pow(2.0f, std::min(chain.load(), 12) / 12.0f);
        constexpr float dt = 1.0f / 44100.0f;
        auto square = [](float p) { return std::fmod(p, 1.0f) < 0.5f ? 1.0f : -1.0f; };
        short *out = static_cast<short *>(data);
        for (unsigned int i = 0; i < frames; ++i)
        {
            eng += (engine.load() - eng) * 0.002f;
            wash += (hiss.load() - wash) * 0.001f;
            rng = rng * 1664525u + 1013904223u;
            const float noise = (rng >> 16) / 32768.0f - 1.0f;
            low += (noise - low) * (t[Boost] < 0.5f ? 0.04f + t[Boost] * 0.6f : 0.08f);
            phase = std::fmod(phase + (55.0f + 110.0f * eng) * dt, 1.0f);
            putt = std::fmod(putt + (7.0f + 26.0f * eng) * dt, 1.0f);
            float v = (std::abs(phase - 0.5f) * 4.0f - 1.0f) * (1.0f - putt) * 0.13f * std::min(eng * 4.0f, 1.0f) + low * 0.28f * wash;
            if (t[Coin] < 0.18f) // two-note pickup, climbs with the chain
                v += square(tone += (t[Coin] < 0.06f ? 988.0f : 1319.0f) * pitch * dt) * 0.10f * (1.0f - t[Coin] / 0.18f);
            if (t[Thud] < 0.3f)
                v += (square(t[Thud] * (110.0f - 200.0f * t[Thud])) * 0.25f + noise * 0.25f) * (1.0f - t[Thud] / 0.3f);
            if (t[Boost] < 0.5f)
                v += low * 0.9f * (1.0f - t[Boost] / 0.5f);
            if (t[Click] < 0.04f)
                v += square(t[Click] * 700.0f) * 0.10f;
            if (t[Bank] < 0.3f)
                v += square(t[Bank] * (523.0f + 262.0f * static_cast<int>(t[Bank] / 0.075f))) * 0.09f;
            for (float &x : t) x = std::min(x + dt, 9.0f);
            out[i] = muted ? 0 : static_cast<short>(std::clamp(v, -1.0f, 1.0f) * 30000);
        }
    }

    inline void Init()
    {
        InitAudioDevice();
        if (!IsAudioDeviceReady()) return;
        SetAudioStreamBufferSizeDefault(1024); // ~23 ms, so effects land with the action
        stream = LoadAudioStream(44100, 16, 1);
        SetAudioStreamCallback(stream, Fill);
        PlayAudioStream(stream);
    }

    inline void Shutdown()
    {
        if (!IsAudioDeviceReady()) return;
        UnloadAudioStream(stream);
        CloseAudioDevice();
    }
} // namespace sfx

struct Juice
{
    float hitStop = 0, shake = 0, popAge = 9, chainTimer = 0;
    int chain = 0, popValue = 0;
    Vector2 popPos{};

    void Pop(Vector2 pos, int value) { popPos = pos; popValue = value; popAge = 0; }
    void Pickup(Vector2 pos, int value)
    {
        chain = chainTimer > 0 ? chain + 1 : 0;
        chainTimer = 5.0f;
        Pop(pos, value);
        sfx::chain = chain;
        sfx::Play(sfx::Coin);
        shake = std::max(shake, 2.0f);
    }
    void Bank(Vector2 pos, int value) { Pop(pos, value); sfx::Play(sfx::Bank); }
    void Boost() { shake = 4.0f; sfx::Play(sfx::Boost); }
    void Hit() { hitStop = 0.08f; shake = 7.0f; sfx::Play(sfx::Thud); }
    void Update(float dt)
    {
        popAge += dt;
        chainTimer -= dt;
        shake *= std::exp(-11.0f * dt);
    }
    Vector2 Shake(float clock) const
    {
        return {std::round(std::sin(clock * 83.0f) * shake), std::round(std::cos(clock * 71.0f) * shake)};
    }
    void DrawPopup() const
    {
        if (popAge < 0.7f)
            DrawText(TextFormat("+%d", popValue), popPos.x - 6, popPos.y - 14 - std::sqrt(popAge) * 22, popAge < 0.1f ? 20 : 10, Fade(GOLD, 1 - popAge / 0.7f));
    }
};
