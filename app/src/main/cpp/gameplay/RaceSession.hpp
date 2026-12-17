#pragma once

#include "audio/BeatMap.hpp"
#include "gameplay/RaceMode.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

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
    uint32_t hardcoreCleanBeats = 0;
    uint32_t hardcoreRechargeTarget = 0;
    float shieldEnergy = 1.0f;
    float overdriveFactor = 0.0f;
    float hitFlashFactor = 0.0f;
    float invulnerabilityTimerSec = 0.0f;
    float judgmentTimerSec = 0.0f;
    HitJudgment latestJudgment = HitJudgment::None;
    int32_t autopilotTargetLane = 1;
    bool isInvulnerable = false;
    bool isOverdrive = false;
    bool isFinished = false;
    bool isFailed = false;
    double elapsedSec = 0.0;
    double trackDurationSec = 0.0;

    /// Returns true during the 1.0s post-collision invulnerability flicker when visible.
    bool isVehicleFlickerVisible() const noexcept {
        if (!isInvulnerable || invulnerabilityTimerSec <= 0.0f) {
            return true;
        }
        // ~12 Hz crisp synthwave flicker
        const int32_t phase = static_cast<int32_t>(invulnerabilityTimerSec * 24.0f);
        return (phase & 1) == 0;
    }

    float effectiveMultiplier() const noexcept {
        return static_cast<float>(multiplier) * (isOverdrive ? 1.5f : 1.0f);
    }
};

/// Runtime state of a collectible Beat Orb in the BeatMap.
struct OrbEntity {
    double timeSec = 0.0;
    int32_t lane = 1;
    BeatStrength strength = BeatStrength::Normal;
    float energy = 0.5f;
    bool spawned = false;
    bool resolved = false;
    bool touchedEarlyGood = false;
};

/// Runtime state of an Obstacle Barrier in the BeatMap.
struct ObstacleEntity {
    double timeSec = 0.0;
    int32_t lane = 0;
    bool spawned = false;
    bool resolved = false;
    bool hitByPlayer = false;
};

/// Fixed-capacity orb collection record for particle bursts without heap allocation.
struct OrbBurstInfo {
    int32_t lane = 1;
    BeatStrength strength = BeatStrength::Normal;
    bool isPerfect = false;
};

/// Zero-allocation one-frame gameplay events consumed by Engine for SFX, shake, haptics, & particles.
struct RaceFrameEvents {
    static constexpr std::size_t kMaxBurstSlots = 8;

    std::array<OrbBurstInfo, kMaxBurstSlots> orbBursts{};
    uint32_t orbBurstCount = 0;
    uint32_t perfectCount = 0;
    uint32_t goodCount = 0;
    uint32_t missCount = 0;
    bool obstacleCollided = false;
    int32_t obstacleHitLane = 1;
    bool overdriveActivated = false;
    bool shieldRecharged = false;
    bool raceFailed = false;
    bool raceCompleted = false;

    void clear() noexcept {
        orbBurstCount = 0;
        perfectCount = 0;
        goodCount = 0;
        missCount = 0;
        obstacleCollided = false;
        obstacleHitLane = 1;
        overdriveActivated = false;
        shieldRecharged = false;
        raceFailed = false;
        raceCompleted = false;
    }
};

/// Active race simulation: exact 2.2s audio-clock look-ahead spawning,
/// +/-55 ms PERFECT / +/-110 ms GOOD hit windows, 1x-8x combo tiers,
/// 30-streak Overdrive state, shield energy, and 4 Race Mode rule sets.
class RaceSession {
public:
    static constexpr double kLookaheadSec = 2.2;
    static constexpr double kDespawnBehindSec = 0.25;
    static constexpr double kPerfectWindowSec = 0.055;
    static constexpr double kGoodWindowSec = 0.110;
    static constexpr double kObstacleHitWindowSec = 0.065;
    static constexpr uint32_t kOverdriveStreak = 30;
    static constexpr float kOverdriveHitWindowBoost = 1.15f;
    static constexpr float kInvulnerabilityDurationSec = 1.0f;
    static constexpr float kHitFlashDurationSec = 0.26f;
    static constexpr float kJudgmentDisplayDurationSec = 0.65f;
    static constexpr uint32_t kCrashSparkCount = 36;

    RaceSession() noexcept = default;

    /// Initializes a new race session. Allocates entity storage once per race start only.
    void start(const BeatMap& beatMap, RaceModeId mode);

    /// Initializes a live streaming race session (YouTube Mode / Pipeline B).
    /// Pre-reserves fixed entity storage once at race start so step()/appendLiveEvents() never allocate.
    void startLive(RaceModeId mode, double durationSec = 0.0);

    /// Appends newly predicted live beats/obstacles without heap allocation during gameplay.
    void appendLiveEvents(const BeatEvent* beats,
                          std::size_t beatCount,
                          const ObstacleEvent* obstacles,
                          std::size_t obstacleCount) noexcept;

    void setLiveTrackDuration(double durationSec) noexcept;
    void markLiveTrackEnded() noexcept;
    bool isLiveMode() const noexcept { return isLiveMode_; }

    /// Resynchronizes spawn/despawn cursors cleanly after an audio seek jump.
    void syncAfterSeek(double audioTimeSec) noexcept;

    /// Advances simulation at fixed step using synchronized Oboe audio clock.
    /// Allocates zero heap memory.
    void step(double audioTimeSec, float dtSec, int32_t playerLane) noexcept;

    const RaceScoreState& state() const noexcept { return state_; }
    const RaceModeConfig& modeConfig() const noexcept { return modeCfg_; }
    RaceModeId modeId() const noexcept { return modeCfg_.id; }
    int32_t autopilotTargetLane() const noexcept { return state_.autopilotTargetLane; }

    /// Computes combo multiplier tier (1x, 2x, 4x, 8x) from consecutive streak.
    static constexpr uint32_t computeComboMultiplier(uint32_t combo) noexcept {
        if (combo >= 50u) {
            return 8u;
        }
        if (combo >= 25u) {
            return 4u;
        }
        if (combo >= 10u) {
            return 2u;
        }
        return 1u;
    }

    /// Consumes and clears accumulated gameplay events since last consume call.
    RaceFrameEvents consumeEvents() noexcept {
        const RaceFrameEvents copy = pendingEvents_;
        pendingEvents_.clear();
        return copy;
    }

    const RaceFrameEvents& peekEvents() const noexcept { return pendingEvents_; }

    /// Read-only access to active spawned orbs/obstacles inside the look-ahead window.
    const std::vector<OrbEntity>& orbs() const noexcept { return orbs_; }
    const std::vector<ObstacleEntity>& obstacles() const noexcept { return obstacles_; }
    std::size_t activeOrbBegin() const noexcept { return activeOrbBegin_; }
    std::size_t activeOrbEnd() const noexcept { return spawnedOrbEnd_; }
    std::size_t activeObstacleBegin() const noexcept { return activeObsBegin_; }
    std::size_t activeObstacleEnd() const noexcept { return spawnedObsEnd_; }

    /// Computes world Z position anchored to audio clock & current forward scroll speed:
    /// z = -(eventTimeSec - audioTimeSec) * scrollSpeed (negative ahead, 0 at bumper).
    static float computeWorldZ(double eventTimeSec,
                               double audioTimeSec,
                               float scrollSpeed) noexcept {
        return static_cast<float>(-(eventTimeSec - audioTimeSec) * static_cast<double>(scrollSpeed));
    }

private:
    void awardOrbHit(OrbEntity& orb, HitJudgment judgment) noexcept;
    void recordOrbMiss(OrbEntity& orb) noexcept;
    void handleObstacleCollision(ObstacleEntity& obs) noexcept;
    void updateAutopilotLane(double audioTimeSec) noexcept;

    RaceModeConfig modeCfg_{};
    RaceScoreState state_{};
    RaceFrameEvents pendingEvents_{};

    std::vector<OrbEntity> orbs_;
    std::vector<ObstacleEntity> obstacles_;
    std::size_t activeOrbBegin_ = 0;
    std::size_t spawnedOrbEnd_ = 0;
    std::size_t activeObsBegin_ = 0;
    std::size_t spawnedObsEnd_ = 0;

    float hitFlashTimerSec_ = 0.0f;
    bool isLiveMode_ = false;
    bool liveTrackEnded_ = false;
};

}  // namespace neon
