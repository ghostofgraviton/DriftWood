#pragma once

#include "boat.hpp"
#include <algorithm>
#include <cstdint>

namespace driftwood
{

    inline constexpr uint32_t kSaveVersion = 1;
    inline constexpr int32_t kMaxUpgradeLevel = 5;

    enum class AppState : uint8_t
    {
        Title,
        Playing,
        RunSummary,
        DockUpgrades,
        BoatShop
    };

    enum class RunEndReason : uint8_t
    {
        None,
        Finished,
        Wrecked
    };

    enum class UpgradeSlot : uint8_t
    {
        Engine = 0,
        Keel = 1,
        Rudder = 2,
        Hull = 3,
        Boost = 4,
        Count = 5
    };

    struct UpgradeLevels
    {
        int32_t engine = 0; // Forward thrust & max speed
        int32_t keel = 0;   // Lateral grip / drift control
        int32_t rudder = 0; // Turn torque & flow authority
        int32_t hull = 0;   // Max hull HP & impact resistance
        int32_t boost = 0;  // Boost burn duration & recharge

        int32_t Get(UpgradeSlot slot) const
        {
            switch (slot)
            {
            case UpgradeSlot::Engine:
                return engine;
            case UpgradeSlot::Keel:
                return keel;
            case UpgradeSlot::Rudder:
                return rudder;
            case UpgradeSlot::Hull:
                return hull;
            case UpgradeSlot::Boost:
                return boost;
            default:
                return 0;
            }
        }

        int32_t &Ref(UpgradeSlot slot)
        {
            switch (slot)
            {
            case UpgradeSlot::Engine:
                return engine;
            case UpgradeSlot::Keel:
                return keel;
            case UpgradeSlot::Rudder:
                return rudder;
            case UpgradeSlot::Hull:
                return hull;
            case UpgradeSlot::Boost:
                return boost;
            default:
                return engine;
            }
        }
    };

    inline const char *UpgradeName(UpgradeSlot slot)
    {
        switch (slot)
        {
        case UpgradeSlot::Engine:
            return "ENGINE";
        case UpgradeSlot::Keel:
            return "KEEL";
        case UpgradeSlot::Rudder:
            return "RUDDER";
        case UpgradeSlot::Hull:
            return "HULL";
        case UpgradeSlot::Boost:
            return "BOOST";
        default:
            return "";
        }
    }

    inline const char *UpgradeDesc(UpgradeSlot slot)
    {
        switch (slot)
        {
        case UpgradeSlot::Engine:
            return "+Thrust & Top Speed";
        case UpgradeSlot::Keel:
            return "+Lateral Grip & Drift Stability";
        case UpgradeSlot::Rudder:
            return "+Turn Torque & Low-Speed Authority";
        case UpgradeSlot::Hull:
            return "+Max Hull HP & Impact Resistance";
        case UpgradeSlot::Boost:
            return "+Burn Duration & Faster Recharge";
        default:
            return "";
        }
    }

    inline int32_t UpgradeCostForLevel(int32_t currentLevel)
    {
        if (currentLevel >= kMaxUpgradeLevel)
            return -1;
        return 40 + currentLevel * 35 + currentLevel * currentLevel * 15;
    }

    inline BoatTuning BuildTuningFromUpgrades(const UpgradeLevels &u)
    {
        BoatTuning t{};
        const float eng = static_cast<float>(std::clamp(u.engine, 0, kMaxUpgradeLevel));
        const float keel = static_cast<float>(std::clamp(u.keel, 0, kMaxUpgradeLevel));
        const float rud = static_cast<float>(std::clamp(u.rudder, 0, kMaxUpgradeLevel));
        const float hull = static_cast<float>(std::clamp(u.hull, 0, kMaxUpgradeLevel));
        const float bst = static_cast<float>(std::clamp(u.boost, 0, kMaxUpgradeLevel));

        // Engine: stronger thrust & higher top speed
        t.forwardThrust = 260.0f + eng * 18.0f;
        t.maxSpeed = 155.0f + eng * 10.0f;

        // Keel: tighter lateral grip & lower shallows penalty
        t.lateralDrag = 2.65f + keel * 0.25f;
        t.shallowsForwardDragMult = std::max(1.45f, 2.15f - keel * 0.12f);

        // Rudder: sharper turn torque & higher low-speed flow authority
        t.turnTorque = 14.0f + rud * 1.4f;
        t.rudderFlowFloor = std::min(0.65f, 0.40f + rud * 0.05f);

        // Hull: more HP & reduced impact damage
        t.maxHullHp = 100.0f + hull * 20.0f;
        t.impactDamageMult = std::max(0.60f, 1.0f - hull * 0.08f);

        // Boost: slower drain (longer burn) & faster recharge
        t.boostDrainRate = std::max(0.16f, 0.28f - bst * 0.022f);
        t.boostRechargeRate = 0.25f + bst * 0.04f;
        t.boostRechargeDelay = std::max(0.25f, 0.50f - bst * 0.045f);

        return t;
    }

    // Persistent across runs and saved to disk
    struct PlayerProfile
    {
        uint32_t saveVersion = kSaveVersion;
        int32_t driftwood = 0;
        int32_t currentStage = 1;
        int32_t highestStageCleared = 0;
        UpgradeLevels upgrades{};
        int32_t theme = 0;
        int32_t boat = 0;
        int32_t ownedBoats = 1; // bitmask
    };

    // Ephemeral per-run state; wiped on every stage launch or retry
    struct RunState
    {
        uint64_t seed = 1;
        int32_t stage = 1;
        float elapsedTime = 0.0f;
        float maxSpineProgress = 0.0f; // Monotonic [0..1] high-water mark along spine
        float driftBankFrac = 0.0f;    // Unbanked drift pot
        float comboTime = 0.0f;
        float straightTime = 0.0f;
        int32_t banked = 0;            // What actually reached the profile
        int32_t driftEarned = 0;
        int32_t pickupEarned = 0;
        int32_t stageBonusEarned = 0;
        int32_t pickupsCollected = 0;
        int32_t pickupsTotal = 0;
        RunEndReason endReason = RunEndReason::None;

        float ComboMult() const { return 1.0f + std::min(comboTime, 4.0f) * 0.25f; }

        void BankDrift()
        {
            const int32_t whole = static_cast<int32_t>(driftBankFrac);
            driftEarned += whole;
            driftBankFrac -= static_cast<float>(whole);
            comboTime = 0.0f;
        }

        void DropCombo()
        {
            driftBankFrac = 0.0f;
            comboTime = 0.0f;
        }

        void TickCombo(bool sliding, float dt)
        {
            if (sliding)
            {
                comboTime += dt;
                straightTime = 0.0f;
            }
            else if ((straightTime += dt) > 0.4f)
            {
                BankDrift();
            }
        }

        int32_t TotalEarned() const
        {
            return driftEarned + pickupEarned + stageBonusEarned;
        }

        void ResetForStage(int32_t newStage, uint64_t newSeed, int32_t totalPickups)
        {
            seed = newSeed;
            stage = std::max<int32_t>(1, newStage);
            elapsedTime = 0.0f;
            maxSpineProgress = 0.0f;
            driftBankFrac = 0.0f;
            comboTime = 0.0f;
            straightTime = 0.0f;
            banked = 0;
            driftEarned = 0;
            pickupEarned = 0;
            stageBonusEarned = 0;
            pickupsCollected = 0;
            pickupsTotal = totalPickups;
            endReason = RunEndReason::None;
        }
    };

    inline uint64_t SeedForStage(int32_t stage)
    {
        return static_cast<uint64_t>(std::max<int32_t>(1, stage));
    }

    inline int32_t StageCompletionBonus(int32_t stage)
    {
        return 30 + (std::max<int32_t>(1, stage) - 1) * 10;
    }

    struct GameSession
    {
        AppState state = AppState::Title;
        PlayerProfile profile{};
        RunState run{};

        void StartRun(uint64_t seedOverride, int32_t totalPickups)
        {
            const uint64_t seed = (seedOverride != 0) ? seedOverride : SeedForStage(profile.currentStage);
            run.ResetForStage(profile.currentStage, seed, totalPickups);
            state = AppState::Playing;
        }

        // Commits run earnings to PlayerProfile and transitions to RunSummary
        void EndRun(RunEndReason reason)
        {
            if (state != AppState::Playing || reason == RunEndReason::None)
                return;

            run.endReason = reason;
            if (reason == RunEndReason::Finished)
                run.BankDrift();
            else
                run.DropCombo();
            if (reason == RunEndReason::Finished)
            {
                run.stageBonusEarned = StageCompletionBonus(run.stage);
                profile.highestStageCleared = std::max(profile.highestStageCleared, run.stage);
                profile.currentStage = run.stage + 1;
            }
            else
            {
                // Zero-hull fail rule: salvage half of drift + pickups, forfeit stage bonus, stay on same stage
                run.stageBonusEarned = 0;
            }
            run.banked = (reason == RunEndReason::Finished) ? run.TotalEarned() : run.TotalEarned() / 2;
            profile.driftwood += run.banked;
            state = AppState::RunSummary;
        }

        bool TryBuyUpgrade(UpgradeSlot slot)
        {
            int32_t &lvl = profile.upgrades.Ref(slot);
            const int32_t cost = UpgradeCostForLevel(lvl);
            if (cost < 0 || profile.driftwood < cost)
                return false;

            profile.driftwood -= cost;
            lvl += 1;
            return true;
        }

        void OpenDock()
        {
            if (state == AppState::Title || state == AppState::RunSummary)
            {
                state = AppState::DockUpgrades;
            }
        }

        void ReturnToTitle()
        {
            state = AppState::Title;
        }
    };

} // namespace driftwood
