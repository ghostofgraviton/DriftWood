#pragma once

#include <cstdint>

struct Pcg32
{
    uint64_t state = 0x853c49e6748fea9bULL;
    uint64_t inc = 0xda3e39cb94b95bdbULL;

    void Seed(uint64_t initState, uint64_t initSeq = 0xda3e39cb94b95bdbULL)
    {
        state = 0u;
        inc = (initSeq << 1u) | 1u;
        NextU32();
        state += initState;
        NextU32();
    }

    uint32_t NextU32()
    {
        const uint64_t oldState = state;
        state = oldState * 6364136223846793005ULL + inc;
        const uint32_t xorshifted = static_cast<uint32_t>(((oldState >> 18u) ^ oldState) >> 27u);
        const uint32_t rot = static_cast<uint32_t>(oldState >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((~rot + 1u) & 31u));
    }

    float NextFloat()
    {
        return static_cast<float>(NextU32() >> 8u) * (1.0f / 16777216.0f);
    }

    float RangeFloat(float minVal, float maxVal)
    {
        return minVal + (maxVal - minVal) * NextFloat();
    }

    uint32_t RangeU32(uint32_t bound)
    {
        if (bound == 0u)
            return 0u;
        const uint32_t threshold = (~bound + 1u) % bound;
        for (;;)
        {
            const uint32_t r = NextU32();
            if (r >= threshold)
                return r % bound;
        }
    }
};

