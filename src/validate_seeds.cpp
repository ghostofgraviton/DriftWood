#include "archipelago.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace
{
    struct FloodBuffers
    {
        std::vector<uint8_t> land;
        std::vector<uint8_t> blocked;
        std::vector<uint8_t> visited;
        std::vector<int> queue;

        void EnsureSize(int total)
        {
            land.resize(static_cast<std::size_t>(total));
            blocked.resize(static_cast<std::size_t>(total));
            visited.resize(static_cast<std::size_t>(total));
            queue.resize(static_cast<std::size_t>(total));
        }
    };

    bool ValidatePassable(const Archipelago &map, float boatRadiusPx, FloodBuffers &buf)
    {
        const int W = map.cfg.gridW;
        const int H = map.cfg.gridH;
        const int total = W * H;
        buf.EnsureSize(total);

        // 1. Raw land mask
        for (int i = 0; i < total; ++i)
        {
            const uint8_t isLand = (map.heightmap[i] >= ArchipelagoConfig::kShallowsMax) ? 1u : 0u;
            buf.land[i] = isLand;
            buf.blocked[i] = isLand;
            buf.visited[i] = 0u;
        }

        // 2. Dilate boundary land cells by ceil(boatRadiusPx / cellSize)
        const int r = static_cast<int>(std::ceil(boatRadiusPx / map.cfg.cellSize));
        const int r2 = r * r;

        for (int y = 0; y < H; ++y)
        {
            for (int x = 0; x < W; ++x)
            {
                if (!buf.land[y * W + x])
                    continue;

                const bool isBoundary = (x == 0 || !buf.land[y * W + (x - 1)]) ||
                                        (x == W - 1 || !buf.land[y * W + (x + 1)]) ||
                                        (y == 0 || !buf.land[(y - 1) * W + x]) ||
                                        (y == H - 1 || !buf.land[(y + 1) * W + x]);
                if (!isBoundary)
                    continue;

                const int y0 = std::max(0, y - r);
                const int y1 = std::min(H - 1, y + r);
                const int x0 = std::max(0, x - r);
                const int x1 = std::min(W - 1, x + r);
                for (int ny = y0; ny <= y1; ++ny)
                {
                    const int dy = ny - y;
                    for (int nx = x0; nx <= x1; ++nx)
                    {
                        const int dx = nx - x;
                        if (dx * dx + dy * dy <= r2)
                        {
                            buf.blocked[ny * W + nx] = 1u;
                        }
                    }
                }
            }
        }

        // 3. BFS from Start cell to Finish cell
        auto toCell = [&](Vec2f p) -> std::pair<int, int>
        {
            const int gx = std::clamp(static_cast<int>(p.x / map.cfg.cellSize), 0, W - 1);
            const int gy = std::clamp(static_cast<int>(p.y / map.cfg.cellSize), 0, H - 1);
            return {gx, gy};
        };

        const auto [sx, sy] = toCell(map.StartPos());
        const auto [fx, fy] = toCell(map.FinishPos());
        const int startIdx = sy * W + sx;
        const int finishIdx = fy * W + fx;

        if (buf.blocked[startIdx] || buf.blocked[finishIdx])
            return false;

        int qHead = 0;
        int qTail = 0;
        buf.visited[startIdx] = 1u;
        buf.queue[qTail++] = startIdx;

        static constexpr int kDx[4] = {1, -1, 0, 0};
        static constexpr int kDy[4] = {0, 0, 1, -1};

        while (qHead < qTail)
        {
            const int cur = buf.queue[qHead++];
            if (cur == finishIdx)
                return true;

            const int cx = cur % W;
            const int cy = cur / W;
            for (int k = 0; k < 4; ++k)
            {
                const int nx = cx + kDx[k];
                const int ny = cy + kDy[k];
                if (nx < 0 || ny < 0 || nx >= W || ny >= H)
                    continue;
                const int nIdx = ny * W + nx;
                if (!buf.visited[nIdx] && !buf.blocked[nIdx])
                {
                    buf.visited[nIdx] = 1u;
                    buf.queue[qTail++] = nIdx;
                }
            }
        }
        return false;
    }
} // namespace

int main()
{
    constexpr uint64_t kNumSeeds = 10000;
    constexpr float kBoatRadiusPx = 10.5f;

    ArchipelagoConfig cfg{};
    Archipelago map;
    FloodBuffers buf;

    uint64_t passed = 0;
    uint64_t failedGen = 0;
    uint64_t failedFlood = 0;
    uint64_t totalAttempts = 0;
    int maxAttempts = 0;
    int printedFails = 0;

    const auto t0 = std::chrono::steady_clock::now();
    for (uint64_t seed = 1; seed <= kNumSeeds; ++seed)
    {
        if (!map.Generate(seed, cfg))
        {
            ++failedGen;
            if (printedFails < 10)
            {
                std::printf("GEN FAIL seed=%llu\n", static_cast<unsigned long long>(seed));
                ++printedFails;
            }
            continue;
        }

        totalAttempts += static_cast<uint64_t>(map.attemptsUsed);
        if (map.attemptsUsed > maxAttempts)
            maxAttempts = map.attemptsUsed;

        if (ValidatePassable(map, kBoatRadiusPx, buf))
        {
            ++passed;
        }
        else
        {
            ++failedFlood;
            if (printedFails < 10)
            {
                std::printf("FLOOD FAIL seed=%llu\n", static_cast<unsigned long long>(seed));
                ++printedFails;
            }
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double>(t1 - t0).count();

    std::printf(
        "Seeds: %llu | Passed: %llu (%.2f%%) | GenFail: %llu | FloodFail: %llu\n",
        static_cast<unsigned long long>(kNumSeeds),
        static_cast<unsigned long long>(passed),
        100.0 * static_cast<double>(passed) / static_cast<double>(kNumSeeds),
        static_cast<unsigned long long>(failedGen),
        static_cast<unsigned long long>(failedFlood));
    std::printf(
        "Avg attempts: %.2f | Max attempts: %d | Time: %.2fs\n",
        static_cast<double>(totalAttempts) / static_cast<double>(std::max<uint64_t>(1, kNumSeeds - failedGen)),
        maxAttempts,
        secs);

    return (passed == kNumSeeds) ? 0 : 1;
}
