#pragma once

#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "progression/SaveManager.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace neon {

/// Post-race letter rank grades from HANDOFF.md Section 7.1.
enum class RankGrade : uint8_t {
    D = 0,
    C,
    B,
    A,
    S,
    SPlus
};

/// Input metrics for calculating Beat Credits, XP, rank, and level-up rewards.
struct RunSummaryInput {
    RaceModeId mode = RaceModeId::Standard;
    uint32_t perfects = 0;
    uint32_t goods = 0;
    uint32_t totalOrbs = 0;
    uint32_t obstacleHits = 0;
    double songPlayedSec = 0.0;
    bool isDnf = false;
    bool isFirstClear = false;
    bool isFreshTrack = false;
    uint32_t currentLevel = 1;
    uint64_t currentXpIntoLevel = 0;
};

/// Calculated reward breakdown displayed on the Post-Race Summary screen.
struct RewardBreakdown {
    float accuracyRatio = 0.0f;
    float durationScale = 0.15f;
    float rankMultiplier = 0.75f;
    RankGrade rank = RankGrade::D;
    uint32_t baseCredits = 0;
    uint32_t firstClearBonus = 0;
    uint32_t freshTrackBonus = 0;
    uint32_t levelUpBonus = 0;
    uint32_t totalCredits = 0;
    uint32_t xpEarned = 0;
    uint32_t newLevel = 1;
    uint64_t remainingXpIntoLevel = 0;
    uint32_t levelsGained = 0;
};

/// Balanced progression economy, rank evaluator, unlock/equip validator, and profile mutator.
class ProgressionSystem {
public:
    static constexpr uint32_t kFirstClearBonusCredits = 200;
    static constexpr uint32_t kLevelUpBonusCredits = 250;
    static constexpr float kFreshTrackBonusRatio = 0.15f;

    ProgressionSystem() noexcept = default;
    ~ProgressionSystem() = default;

    RankGrade computeRank(float accuracyRatio, uint32_t obstacleHits) const noexcept;
    float rankMultiplier(RankGrade rank) const noexcept;
    static uint64_t xpRequiredForLevel(uint32_t level) noexcept;
    RewardBreakdown evaluateRun(const RunSummaryInput& input) const noexcept;

    /// Evaluates run rewards using `profile` state, applies credits/XP/level/highScores/history,
    /// and returns the itemized breakdown.
    RewardBreakdown applyRunToProfile(PlayerProfile& profile,
                                      const std::string& trackHash,
                                      bool isBuiltInTrack,
                                      const RunSummaryInput& input,
                                      uint64_t finalScore,
                                      uint32_t maxCombo,
                                      bool* outIsNewBest = nullptr) const;

    static const char* rankToString(RankGrade rank) noexcept;
    static RankGrade rankFromString(std::string_view str) noexcept;
    static const char* milestoneTitleForLevel(uint32_t level) noexcept;

    static bool isVehicleUnlocked(const PlayerProfile& profile, VehicleId id) noexcept;
    static bool isMapUnlocked(const PlayerProfile& profile, MapId id) noexcept;
    static bool isPaletteUnlocked(const PlayerProfile& profile, PaletteId id) noexcept;

    /// Unlocks item if affordable and not yet unlocked; idempotent if already unlocked (no extra charge).
    static bool unlockVehicle(PlayerProfile& profile, VehicleId id);
    static bool unlockMap(PlayerProfile& profile, MapId id);
    static bool unlockPalette(PlayerProfile& profile, PaletteId id);

    /// Equips item only if already unlocked; returns false without modifying profile otherwise.
    static bool equipVehicle(PlayerProfile& profile, VehicleId id);
    static bool equipMap(PlayerProfile& profile, MapId id);
    static bool equipPalette(PlayerProfile& profile, PaletteId id);

    static bool isFreshTrack(const PlayerProfile& profile, std::string_view trackHash) noexcept;
    static bool isFirstBuiltInClear(const PlayerProfile& profile,
                                    std::string_view trackHash,
                                    bool isBuiltInTrack) noexcept;
};

}  // namespace neon
