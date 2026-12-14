#pragma once

#include "audio/BeatMap.hpp"
#include "gameplay/RaceMode.hpp"

#include <cstdint>

namespace neon {

/// Timing judgment for collectible Beat Orbs.
enum class HitJudgment : uint8_t {
    None = 0,
    Perfect,  // +/- 55 ms -> 100 pts
    Good,     // +/- 110 ms -> 60 pts
    Miss
};

/// Live race telemetry snapshot shared with HUD, Renderer, and PostProcess.
struct RaceScoreState {
    uint64_t score = 0;
    uint32_t combo = 0;
    uint32_t maxCombo = 0;
    uint32_t multiplier = 1;  // 1x, 2x, 4x, 8x (+50% in Overdrive)
    uint32_t perfectCount = 0;
    uint32_t goodCount = 0;
    uint32_t missCount = 0;
    uint32_t hitCount = 0;
    uint32_t totalOrbsSeen = 0;
    float shieldEnergy = 1.0f;
    float overdriveFactor = 0.0f;
    bool isOverdrive = false;
    bool isFinished = false;
    bool isFailed = false;
    double elapsedSec = 0.0;
    double trackDurationSec = 0.0;
};

/// Stub interface for Phase 3 active race look-ahead spawner, hit detection, and scoring.
class RaceSession {
public:
    static constexpr double kLookaheadSec = 2.2;
    static constexpr double kPerfectWindowSec = 0.055;
    static constexpr double kGoodWindowSec = 0.110;

    virtual ~RaceSession() = default;

    virtual void start(const BeatMap& beatMap, RaceModeId mode) = 0;
    virtual void step(double audioTimeSec, float dtSec, int32_t playerLane) noexcept = 0;
    virtual const RaceScoreState& state() const noexcept = 0;
};

}  // namespace neon
