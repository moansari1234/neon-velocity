#pragma once

#include "gameplay/RaceMode.hpp"

#include <cstdint>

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

/// Stub interface for Phase 5 balanced progression economy & anti-exploit reward math.
class ProgressionSystem {
public:
    virtual ~ProgressionSystem() = default;

    virtual RankGrade computeRank(float accuracyRatio, uint32_t obstacleHits) const noexcept = 0;
    virtual float rankMultiplier(RankGrade rank) const noexcept = 0;
    virtual uint64_t xpRequiredForLevel(uint32_t level) const noexcept = 0;
    virtual RewardBreakdown evaluateRun(const RunSummaryInput& input) const noexcept = 0;
};

}  // namespace neon
