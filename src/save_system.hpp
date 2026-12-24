#pragma once

#include "game_state.hpp"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace driftwood
{

    inline std::filesystem::path GetSaveDirectory()
    {
#if defined(_WIN32)
        if (const char *appData = std::getenv("APPDATA"); appData && appData[0] != '\0')
        {
            return std::filesystem::path(appData) / "Driftwood";
        }
        return std::filesystem::current_path() / "DriftwoodSave";
#elif defined(__APPLE__)
        if (const char *home = std::getenv("HOME"); home && home[0] != '\0')
        {
            return std::filesystem::path(home) / "Library" / "Application Support" / "Driftwood";
        }
        return std::filesystem::current_path() / "DriftwoodSave";
#else
        if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && xdg[0] != '\0')
        {
            return std::filesystem::path(xdg) / "driftwood";
        }
        if (const char *home = std::getenv("HOME"); home && home[0] != '\0')
        {
            return std::filesystem::path(home) / ".local" / "share" / "driftwood";
        }
        return std::filesystem::current_path() / "DriftwoodSave";
#endif
    }

    inline std::filesystem::path GetSaveFilePath()
    {
        return GetSaveDirectory() / "profile.dat";
    }

    inline bool SaveProfileAtomic(const PlayerProfile &p)
    {
        std::error_code ec;
        const std::filesystem::path dir = GetSaveDirectory();
        std::filesystem::create_directories(dir, ec);
        if (ec)
            return false;

        const std::filesystem::path finalPath = dir / "profile.dat";
        const std::filesystem::path tempPath = dir / "profile.dat.tmp";

        {
            std::ofstream out(tempPath, std::ios::out | std::ios::trunc | std::ios::binary);
            if (!out.is_open())
                return false;

            out << "version=" << kSaveVersion << "\n"
                << "theme=" << p.theme << "\n"
                << "boat=" << p.boat << "\n"
                << "boats=" << p.ownedBoats << "\n"
                << "driftwood=" << std::max<int32_t>(0, p.driftwood) << "\n"
                << "currentStage=" << std::max<int32_t>(1, p.currentStage) << "\n"
                << "highestStageCleared=" << std::max<int32_t>(0, p.highestStageCleared) << "\n"
                << "engine=" << std::clamp(p.upgrades.engine, 0, kMaxUpgradeLevel) << "\n"
                << "keel=" << std::clamp(p.upgrades.keel, 0, kMaxUpgradeLevel) << "\n"
                << "rudder=" << std::clamp(p.upgrades.rudder, 0, kMaxUpgradeLevel) << "\n"
                << "hull=" << std::clamp(p.upgrades.hull, 0, kMaxUpgradeLevel) << "\n"
                << "boost=" << std::clamp(p.upgrades.boost, 0, kMaxUpgradeLevel) << "\n";

            out.flush();
            if (!out.good())
            {
                out.close();
                std::filesystem::remove(tempPath, ec);
                return false;
            }
        }

#if defined(_WIN32)
        const std::wstring srcW = tempPath.wstring();
        const std::wstring dstW = finalPath.wstring();
        if (!MoveFileExW(srcW.c_str(), dstW.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            std::filesystem::remove(tempPath, ec);
            return false;
        }
        return true;
#else
        std::filesystem::rename(tempPath, finalPath, ec);
        if (ec)
        {
            std::filesystem::remove(tempPath, ec);
            return false;
        }
        return true;
#endif
    }

    inline bool LoadProfile(PlayerProfile &outProfile)
    {
        const std::filesystem::path path = GetSaveFilePath();
        std::ifstream in(path, std::ios::in | std::ios::binary);
        if (!in.is_open())
            return false;

        PlayerProfile loaded{};
        bool sawVersion = false;
        std::string line;

        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            const std::size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;

            const std::string key = line.substr(0, eq);
            const std::string valStr = line.substr(eq + 1);
            try
            {
                if (key == "version")
                {
                    loaded.saveVersion = static_cast<uint32_t>(std::stoul(valStr));
                    sawVersion = true;
                }
                else if (key == "theme")
                {
                    loaded.theme = std::clamp(std::stoi(valStr), 0, 4);
                }
                else if (key == "boat")
                {
                    loaded.boat = std::clamp(std::stoi(valStr), 0, 10);
                }
                else if (key == "boats")
                {
                    loaded.ownedBoats = (std::stoi(valStr) & 0x7FF) | 1;
                }
                else if (key == "driftwood")
                {
                    loaded.driftwood = std::max<int32_t>(0, std::stoi(valStr));
                }
                else if (key == "currentStage")
                {
                    loaded.currentStage = std::max<int32_t>(1, std::stoi(valStr));
                }
                else if (key == "highestStageCleared")
                {
                    loaded.highestStageCleared = std::max<int32_t>(0, std::stoi(valStr));
                }
                else if (key == "engine")
                {
                    loaded.upgrades.engine = std::clamp(std::stoi(valStr), 0, kMaxUpgradeLevel);
                }
                else if (key == "keel")
                {
                    loaded.upgrades.keel = std::clamp(std::stoi(valStr), 0, kMaxUpgradeLevel);
                }
                else if (key == "rudder")
                {
                    loaded.upgrades.rudder = std::clamp(std::stoi(valStr), 0, kMaxUpgradeLevel);
                }
                else if (key == "hull")
                {
                    loaded.upgrades.hull = std::clamp(std::stoi(valStr), 0, kMaxUpgradeLevel);
                }
                else if (key == "boost")
                {
                    loaded.upgrades.boost = std::clamp(std::stoi(valStr), 0, kMaxUpgradeLevel);
                }
            }
            catch (...)
            {
                return false;
            }
        }

        if (!sawVersion || loaded.saveVersion != kSaveVersion)
            return false;

        if (!(loaded.ownedBoats & (1 << loaded.boat)))
            loaded.boat = 0;
        outProfile = loaded;
        return true;
    }

} // namespace driftwood
