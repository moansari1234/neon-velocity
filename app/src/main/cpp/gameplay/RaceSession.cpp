#include "gameplay/RaceSession.hpp"

#include <algorithm>
#include <cmath>

namespace neon {

void RaceSession::start(const BeatMap& beatMap, RaceModeId mode) {
    modeCfg_ = getRaceModeConfig(mode);
    state_ = RaceScoreState{};
    state_.shieldEnergy = modeCfg_.initialShield;
    state_.hardcoreRechargeTarget =
        (modeCfg_.hardcoreRechargeBeats > 0)
            ? static_cast<uint32_t>(modeCfg_.hardcoreRechargeBeats)
            : 0u;
    state_.trackDurationSec = beatMap.metadata.durationSec;
    state_.autopilotTargetLane = 1;

    pendingEvents_.clear();
    hitFlashTimerSec_ = 0.0f;
    isLiveMode_ = false;
    liveTrackEnded_ = false;

    orbs_.clear();
    orbs_.reserve(beatMap.beats.size());
    for (const BeatEvent& ev : beatMap.beats) {
        OrbEntity orb;
        orb.timeSec = ev.timeSec;
        orb.lane = std::clamp(ev.lane, 0, 2);
        orb.strength = ev.strength;
        orb.energy = ev.energy;
        orbs_.push_back(orb);
    }
    std::sort(orbs_.begin(), orbs_.end(), [](const OrbEntity& a, const OrbEntity& b) {
        return a.timeSec < b.timeSec;
    });

    obstacles_.clear();
    if (modeCfg_.obstacleDensity > 0.0f) {
        obstacles_.reserve(beatMap.obstacles.size());
        for (const ObstacleEvent& ev : beatMap.obstacles) {
            ObstacleEntity obs;
            obs.timeSec = ev.timeSec;
            obs.lane = std::clamp(ev.lane, 0, 2);
            obstacles_.push_back(obs);
        }
        std::sort(obstacles_.begin(), obstacles_.end(),
                  [](const ObstacleEntity& a, const ObstacleEntity& b) {
                      return a.timeSec < b.timeSec;
                  });
    }

    activeOrbBegin_ = 0;
    spawnedOrbEnd_ = 0;
    activeObsBegin_ = 0;
    spawnedObsEnd_ = 0;
}

void RaceSession::startLive(RaceModeId mode, double durationSec) {
    modeCfg_ = getRaceModeConfig(mode);
    state_ = RaceScoreState{};
    state_.shieldEnergy = modeCfg_.initialShield;
    state_.hardcoreRechargeTarget =
        (modeCfg_.hardcoreRechargeBeats > 0)
            ? static_cast<uint32_t>(modeCfg_.hardcoreRechargeBeats)
            : 0u;
    state_.trackDurationSec = (std::isfinite(durationSec) && durationSec > 0.0) ? durationSec : 0.0;
    state_.autopilotTargetLane = 1;

    pendingEvents_.clear();
    hitFlashTimerSec_ = 0.0f;
    isLiveMode_ = true;
    liveTrackEnded_ = false;

    orbs_.clear();
    if (orbs_.capacity() < 2048u) {
        orbs_.reserve(2048u);
    }
    obstacles_.clear();
    if (obstacles_.capacity() < 1024u) {
        obstacles_.reserve(1024u);
    }

    activeOrbBegin_ = 0;
    spawnedOrbEnd_ = 0;
    activeObsBegin_ = 0;
    spawnedObsEnd_ = 0;
}

void RaceSession::appendLiveEvents(const BeatEvent* beats,
                                   std::size_t beatCount,
                                   const ObstacleEvent* obstacles,
                                   std::size_t obstacleCount) noexcept {
    if (!isLiveMode_) {
        return;
    }

    if (beats && beatCount > 0u) {
        if (activeOrbBegin_ > 0u &&
            (orbs_.size() + beatCount > orbs_.capacity() || activeOrbBegin_ >= 128u)) {
            const std::size_t liveCount = orbs_.size() - activeOrbBegin_;
            if (liveCount > 0u) {
                std::copy(orbs_.begin() + static_cast<std::ptrdiff_t>(activeOrbBegin_),
                          orbs_.end(),
                          orbs_.begin());
            }
            orbs_.resize(liveCount);
            spawnedOrbEnd_ = (spawnedOrbEnd_ >= activeOrbBegin_) ? (spawnedOrbEnd_ - activeOrbBegin_) : 0u;
            activeOrbBegin_ = 0u;
        }

        for (std::size_t i = 0; i < beatCount && orbs_.size() < orbs_.capacity(); ++i) {
            const BeatEvent& ev = beats[i];
            if (!std::isfinite(ev.timeSec)) {
                continue;
            }
            if (!orbs_.empty() && ev.timeSec < orbs_.back().timeSec - 1e-4) {
                continue;
            }
            OrbEntity orb;
            orb.timeSec = ev.timeSec;
            orb.lane = std::clamp(ev.lane, 0, 2);
            orb.strength = ev.strength;
            orb.energy = ev.energy;
            orbs_.push_back(orb);
        }
    }

    if (modeCfg_.obstacleDensity > 0.0f && obstacles && obstacleCount > 0u) {
        if (activeObsBegin_ > 0u &&
            (obstacles_.size() + obstacleCount > obstacles_.capacity() || activeObsBegin_ >= 64u)) {
            const std::size_t liveCount = obstacles_.size() - activeObsBegin_;
            if (liveCount > 0u) {
                std::copy(obstacles_.begin() + static_cast<std::ptrdiff_t>(activeObsBegin_),
                          obstacles_.end(),
                          obstacles_.begin());
            }
            obstacles_.resize(liveCount);
            spawnedObsEnd_ = (spawnedObsEnd_ >= activeObsBegin_) ? (spawnedObsEnd_ - activeObsBegin_) : 0u;
            activeObsBegin_ = 0u;
        }

        for (std::size_t i = 0; i < obstacleCount && obstacles_.size() < obstacles_.capacity(); ++i) {
            const ObstacleEvent& ev = obstacles[i];
            if (!std::isfinite(ev.timeSec)) {
                continue;
            }
            if (!obstacles_.empty() && ev.timeSec < obstacles_.back().timeSec - 1e-4) {
                continue;
            }
            ObstacleEntity obs;
            obs.timeSec = ev.timeSec;
            obs.lane = std::clamp(ev.lane, 0, 2);
            obstacles_.push_back(obs);
        }
    }
}

void RaceSession::setLiveTrackDuration(double durationSec) noexcept {
    if (isLiveMode_ && std::isfinite(durationSec) && durationSec > 0.0) {
        state_.trackDurationSec = durationSec;
    }
}

void RaceSession::markLiveTrackEnded() noexcept {
    if (isLiveMode_) {
        liveTrackEnded_ = true;
    }
}

void RaceSession::syncAfterSeek(double audioTimeSec) noexcept {
    const double cutoff = audioTimeSec - kGoodWindowSec;
    activeOrbBegin_ = 0;
    while (activeOrbBegin_ < orbs_.size() && orbs_[activeOrbBegin_].timeSec < cutoff) {
        orbs_[activeOrbBegin_].resolved = true;
        orbs_[activeOrbBegin_].spawned = true;
        ++activeOrbBegin_;
    }
    for (std::size_t i = activeOrbBegin_; i < orbs_.size(); ++i) {
        orbs_[i].resolved = false;
        orbs_[i].touchedEarlyGood = false;
        orbs_[i].spawned = (orbs_[i].timeSec <= audioTimeSec + kLookaheadSec);
    }
    spawnedOrbEnd_ = activeOrbBegin_;
    while (spawnedOrbEnd_ < orbs_.size() && orbs_[spawnedOrbEnd_].timeSec <= audioTimeSec + kLookaheadSec) {
        ++spawnedOrbEnd_;
    }

    activeObsBegin_ = 0;
    while (activeObsBegin_ < obstacles_.size() &&
           obstacles_[activeObsBegin_].timeSec < audioTimeSec - kObstacleHitWindowSec) {
        obstacles_[activeObsBegin_].resolved = true;
        obstacles_[activeObsBegin_].spawned = true;
        ++activeObsBegin_;
    }
    for (std::size_t i = activeObsBegin_; i < obstacles_.size(); ++i) {
        obstacles_[i].resolved = false;
        obstacles_[i].hitByPlayer = false;
        obstacles_[i].spawned = (obstacles_[i].timeSec <= audioTimeSec + kLookaheadSec);
    }
    spawnedObsEnd_ = activeObsBegin_;
    while (spawnedObsEnd_ < obstacles_.size() &&
           obstacles_[spawnedObsEnd_].timeSec <= audioTimeSec + kLookaheadSec) {
        ++spawnedObsEnd_;
    }

    state_.elapsedSec = std::max(0.0, audioTimeSec);
    pendingEvents_.clear();
}

void RaceSession::awardOrbHit(OrbEntity& orb, HitJudgment judgment) noexcept {
    orb.resolved = true;
    ++state_.totalOrbsSeen;

    const bool wasOverdrive = state_.isOverdrive;
    ++state_.combo;
    state_.maxCombo = std::max(state_.maxCombo, state_.combo);
    state_.multiplier = computeComboMultiplier(state_.combo);

    if (state_.combo >= kOverdriveStreak) {
        state_.isOverdrive = true;
        if (!wasOverdrive) {
            pendingEvents_.overdriveActivated = true;
            state_.overdriveFactor = std::max(state_.overdriveFactor, 0.30f);
        }
    }

    const uint64_t basePts = (judgment == HitJudgment::Perfect) ? 100ULL : 60ULL;
    const uint64_t mult = static_cast<uint64_t>(state_.multiplier);
    const uint64_t points = state_.isOverdrive
                                ? ((basePts * mult * 3ULL) / 2ULL)
                                : (basePts * mult);
    state_.score += points;

    if (judgment == HitJudgment::Perfect) {
        ++state_.perfectCount;
        ++pendingEvents_.perfectCount;
    } else {
        ++state_.goodCount;
        ++pendingEvents_.goodCount;
    }

    state_.latestJudgment = judgment;
    state_.judgmentTimerSec = kJudgmentDisplayDurationSec;

    // Shield energy rules (Standard +2% regen per orb; Hardcore recharges after 40 clean beats)
    if (modeCfg_.orbShieldRegen > 0.0f) {
        state_.shieldEnergy = std::min(1.0f, state_.shieldEnergy + modeCfg_.orbShieldRegen);
    } else if (modeCfg_.id == RaceModeId::Hardcore && modeCfg_.hardcoreRechargeBeats > 0 &&
               state_.shieldEnergy < 0.5f) {
        ++state_.hardcoreCleanBeats;
        if (state_.hardcoreCleanBeats >= static_cast<uint32_t>(modeCfg_.hardcoreRechargeBeats)) {
            state_.shieldEnergy = 1.0f;
            state_.hardcoreCleanBeats = 0u;
            pendingEvents_.shieldRecharged = true;
        }
    }

    if (pendingEvents_.orbBurstCount < RaceFrameEvents::kMaxBurstSlots) {
        pendingEvents_.orbBursts[pendingEvents_.orbBurstCount++] = OrbBurstInfo{
            .lane = orb.lane,
            .strength = orb.strength,
            .isPerfect = (judgment == HitJudgment::Perfect),
        };
    }
}

void RaceSession::recordOrbMiss(OrbEntity& orb) noexcept {
    orb.resolved = true;
    ++state_.totalOrbsSeen;
    ++state_.missCount;
    ++pendingEvents_.missCount;

    state_.combo = 0;
    state_.multiplier = 1;
    state_.isOverdrive = false;
    state_.hardcoreCleanBeats = 0u;
    state_.latestJudgment = HitJudgment::Miss;
    state_.judgmentTimerSec = kJudgmentDisplayDurationSec * 0.75f;
}

void RaceSession::handleObstacleCollision(ObstacleEntity& obs) noexcept {
    obs.resolved = true;
    obs.hitByPlayer = true;
    ++state_.hitCount;

    state_.combo = 0;
    state_.multiplier = 1;
    state_.isOverdrive = false;
    state_.hardcoreCleanBeats = 0u;

    state_.invulnerabilityTimerSec = kInvulnerabilityDurationSec;
    state_.isInvulnerable = true;
    hitFlashTimerSec_ = kHitFlashDurationSec;
    state_.hitFlashFactor = 1.0f;

    pendingEvents_.obstacleCollided = true;
    pendingEvents_.obstacleHitLane = obs.lane;

    if (!modeCfg_.hasFailRule) {
        return;
    }

    if (modeCfg_.id == RaceModeId::Hardcore) {
        // 1-Hit Shield absorbs one impact and breaks; second hit before 40-beat recharge fails.
        if (state_.shieldEnergy >= 0.5f) {
            state_.shieldEnergy = 0.0f;
        } else {
            state_.shieldEnergy = 0.0f;
            state_.isFailed = true;
            state_.isFinished = true;
            pendingEvents_.raceFailed = true;
        }
        return;
    }

    // Standard mode: -25% per hit, 0% = DNF
    state_.shieldEnergy = std::max(0.0f, state_.shieldEnergy - modeCfg_.hitShieldPenalty);
    if (state_.shieldEnergy <= 1e-5f) {
        state_.shieldEnergy = 0.0f;
        state_.isFailed = true;
        state_.isFinished = true;
        pendingEvents_.raceFailed = true;
    }
}

void RaceSession::updateAutopilotLane(double audioTimeSec) noexcept {
    for (std::size_t i = activeOrbBegin_; i < orbs_.size(); ++i) {
        if (!orbs_[i].resolved && orbs_[i].timeSec >= audioTimeSec - 0.02) {
            state_.autopilotTargetLane = orbs_[i].lane;
            return;
        }
    }
}

void RaceSession::step(double audioTimeSec, float dtSec, int32_t playerLane) noexcept {
    const float clampedDt = std::max(0.0f, dtSec);
    state_.elapsedSec = std::max(0.0, audioTimeSec);

    // Always decay transient visual timers cleanly even if race ended.
    if (state_.invulnerabilityTimerSec > 0.0f) {
        state_.invulnerabilityTimerSec = std::max(0.0f, state_.invulnerabilityTimerSec - clampedDt);
        state_.isInvulnerable = (state_.invulnerabilityTimerSec > 0.0f);
    } else {
        state_.isInvulnerable = false;
    }

    if (hitFlashTimerSec_ > 0.0f) {
        hitFlashTimerSec_ = std::max(0.0f, hitFlashTimerSec_ - clampedDt);
        state_.hitFlashFactor = hitFlashTimerSec_ / kHitFlashDurationSec;
    } else {
        state_.hitFlashFactor = 0.0f;
    }

    if (state_.judgmentTimerSec > 0.0f) {
        state_.judgmentTimerSec = std::max(0.0f, state_.judgmentTimerSec - clampedDt);
        if (state_.judgmentTimerSec <= 0.0f) {
            state_.latestJudgment = HitJudgment::None;
        }
    }

    const float targetOverdrive = state_.isOverdrive ? 1.0f : 0.0f;
    const float odRate = state_.isOverdrive ? 6.0f : 8.0f;
    const float odStep = std::min(1.0f, clampedDt * odRate);
    state_.overdriveFactor += (targetOverdrive - state_.overdriveFactor) * odStep;
    if (!state_.isOverdrive && state_.overdriveFactor < 0.005f) {
        state_.overdriveFactor = 0.0f;
    }

    if (state_.isFailed || state_.isFinished) {
        return;
    }

    // 1. Exact 2.2s look-ahead spawning anchored to synchronized audio clock.
    const double spawnHorizonSec = audioTimeSec + kLookaheadSec;
    while (spawnedOrbEnd_ < orbs_.size() && orbs_[spawnedOrbEnd_].timeSec <= spawnHorizonSec) {
        orbs_[spawnedOrbEnd_].spawned = true;
        ++spawnedOrbEnd_;
    }
    while (spawnedObsEnd_ < obstacles_.size() &&
           obstacles_[spawnedObsEnd_].timeSec <= spawnHorizonSec) {
        obstacles_[spawnedObsEnd_].spawned = true;
        ++spawnedObsEnd_;
    }

    // Update Cinematic AI autopilot target lane before resolving hits.
    if (modeCfg_.isAutopilot) {
        updateAutopilotLane(audioTimeSec);
    }

    const int32_t effectiveLane =
        modeCfg_.isAutopilot ? state_.autopilotTargetLane : std::clamp(playerLane, 0, 2);

    // 2. Effective hit windows: +/-55ms PERFECT, +/-110ms GOOD,
    // scaled by mode (Hardcore -15%) and Overdrive (+15% magnetic pull).
    const double windowScale =
        static_cast<double>(modeCfg_.hitWindowScale) *
        (state_.isOverdrive ? static_cast<double>(kOverdriveHitWindowBoost) : 1.0);
    const double perfectWin = kPerfectWindowSec * windowScale;
    const double goodWin = kGoodWindowSec * windowScale;

    for (std::size_t i = activeOrbBegin_; i < spawnedOrbEnd_; ++i) {
        OrbEntity& orb = orbs_[i];
        if (orb.resolved) {
            continue;
        }

        const double signedDelta = audioTimeSec - orb.timeSec;
        const double absDelta = std::abs(signedDelta);

        if (signedDelta < -goodWin) {
            // Since orbs are sorted by timeSec, no later orbs are inside the hit window yet.
            break;
        }

        if (modeCfg_.isAutopilot) {
            // Cinematic autopilot hits beats right on beat alignment (PERFECT).
            if (signedDelta >= -0.010) {
                awardOrbHit(orb, HitJudgment::Perfect);
            }
            continue;
        }

        if (absDelta <= perfectWin) {
            if (effectiveLane == orb.lane) {
                awardOrbHit(orb, HitJudgment::Perfect);
            }
        } else if (signedDelta < 0.0 && absDelta <= goodWin) {
            // Inside early GOOD zone [-goodWin, -perfectWin): remember contact, but wait
            // to see if player stays in lane into the PERFECT window!
            if (effectiveLane == orb.lane) {
                orb.touchedEarlyGood = true;
            }
        } else if (signedDelta > 0.0 && absDelta <= goodWin) {
            // Late GOOD zone (+perfectWin, +goodWin]
            if (effectiveLane == orb.lane || orb.touchedEarlyGood) {
                awardOrbHit(orb, HitJudgment::Good);
            }
        } else if (signedDelta > goodWin) {
            if (orb.touchedEarlyGood) {
                awardOrbHit(orb, HitJudgment::Good);
            } else {
                recordOrbMiss(orb);
            }
        }
    }

    // 3. Obstacle collisions (skipped during invulnerability or Zen/Cinematic modes).
    if (modeCfg_.obstacleDensity > 0.0f) {
        for (std::size_t i = activeObsBegin_; i < spawnedObsEnd_; ++i) {
            ObstacleEntity& obs = obstacles_[i];
            if (obs.resolved) {
                continue;
            }
            const double signedDelta = audioTimeSec - obs.timeSec;
            if (signedDelta < -kObstacleHitWindowSec) {
                break;
            }
            if (std::abs(signedDelta) <= kObstacleHitWindowSec) {
                if (!state_.isInvulnerable && effectiveLane == obs.lane) {
                    handleObstacleCollision(obs);
                    if (state_.isFailed) {
                        break;
                    }
                }
            } else if (signedDelta > kObstacleHitWindowSec) {
                obs.resolved = true;
            }
        }
    }

    // 4. Advance active window lower bounds past behind-car despawn plane.
    const double despawnCutoffSec = audioTimeSec - kDespawnBehindSec;
    while (activeOrbBegin_ < spawnedOrbEnd_ &&
           orbs_[activeOrbBegin_].resolved &&
           orbs_[activeOrbBegin_].timeSec < despawnCutoffSec) {
        ++activeOrbBegin_;
    }
    while (activeObsBegin_ < spawnedObsEnd_ &&
           obstacles_[activeObsBegin_].resolved &&
           obstacles_[activeObsBegin_].timeSec < despawnCutoffSec) {
        ++activeObsBegin_;
    }

    // 5. Check clean race completion at end of track.
    bool allOrbsResolved = (spawnedOrbEnd_ >= orbs_.size());
    if (allOrbsResolved) {
        for (std::size_t i = activeOrbBegin_; i < spawnedOrbEnd_; ++i) {
            if (!orbs_[i].resolved) {
                allOrbsResolved = false;
                break;
            }
        }
    }
    if (!state_.isFailed) {
        if (isLiveMode_) {
            const bool durationReached =
                (state_.trackDurationSec > 0.0 && audioTimeSec >= state_.trackDurationSec + 0.25);
            if (allOrbsResolved && (liveTrackEnded_ || durationReached)) {
                state_.isFinished = true;
                pendingEvents_.raceCompleted = true;
            }
        } else if (state_.trackDurationSec > 0.0 &&
                   audioTimeSec >= state_.trackDurationSec &&
                   allOrbsResolved) {
            state_.isFinished = true;
            pendingEvents_.raceCompleted = true;
        }
    }
}

}  // namespace neon
