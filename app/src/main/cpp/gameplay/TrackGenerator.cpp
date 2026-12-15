#include "gameplay/TrackGenerator.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace neon {

namespace {
constexpr float kTwoPi = 6.28318530718f;
constexpr std::array<float, 8> kPhraseCurvePattern = {
    0.00f, 0.72f, -0.78f, 0.88f, -0.52f, -0.92f, 0.64f, -0.36f
};
}  // namespace

void TrackGenerator::reset() noexcept {
    state_ = TrackCurveState{};
    state_.curveX = 0.0f;
    state_.curveY = 0.05f;
    state_.waveAmp = 0.22f;
    state_.wavePhase = 0.0f;
    state_.smoothEnergy = 0.20f;
}

void TrackGenerator::setBpm(float bpm) noexcept {
    bpm_ = std::clamp(bpm, 60.0f, 220.0f);
}

void TrackGenerator::update(double audioTimeSec,
                            float dtSec,
                            float instantaneousEnergy,
                            SectionType section) noexcept {
    if (dtSec <= 0.0f) {
        return;
    }

    const float clampedEnergy = std::clamp(instantaneousEnergy, 0.0f, 1.0f);
    const float energyRate = (clampedEnergy > state_.smoothEnergy) ? 5.5f : 1.8f;
    const float energyLerp = 1.0f - std::exp(-dtSec * energyRate);
    state_.smoothEnergy += (clampedEnergy - state_.smoothEnergy) * energyLerp;
    state_.smoothEnergy = std::clamp(state_.smoothEnergy, 0.0f, 1.0f);

    // 8-bar musical phrase length (32 beats) drives organic left/right highway bends.
    const double phraseSec = std::max(4.0, 32.0 * (60.0 / static_cast<double>(bpm_)));
    const double safeTime = std::max(0.0, audioTimeSec);
    const double phrasePos = safeTime / phraseSec;
    const std::size_t idx0 = static_cast<std::size_t>(std::floor(phrasePos)) % kPhraseCurvePattern.size();
    const std::size_t idx1 = (idx0 + 1u) % kPhraseCurvePattern.size();
    const float frac = static_cast<float>(phrasePos - std::floor(phrasePos));
    const float smoothFrac = frac * frac * (3.0f - 2.0f * frac);

    const float patternX =
        kPhraseCurvePattern[idx0] + (kPhraseCurvePattern[idx1] - kPhraseCurvePattern[idx0]) * smoothFrac;
    const float sectionCurveScale = (section == SectionType::Drop)
                                        ? 1.05f
                                        : ((section == SectionType::Intro || section == SectionType::Breakdown)
                                               ? 0.55f
                                               : 0.82f);
    const float targetCurveX = std::clamp(
        patternX * sectionCurveScale * (0.72f + 0.32f * state_.smoothEnergy),
        kMinCurveX,
        kMaxCurveX);

    // uTrackCurveY rises gently on Build/Breakdown and plunges on Drop for roller-coaster feel.
    float targetCurveY = 0.12f;
    float curveYRate = 1.0f;
    switch (section) {
        case SectionType::Intro:
            targetCurveY = 0.08f + 0.10f * std::sin(static_cast<float>(safeTime) * 0.22f);
            curveYRate = 0.9f;
            break;
        case SectionType::Build:
            targetCurveY = 0.28f + 0.44f * state_.smoothEnergy;
            curveYRate = 1.1f;
            break;
        case SectionType::Drop:
            targetCurveY = -0.38f - 0.22f * state_.smoothEnergy;
            curveYRate = 1.9f;
            break;
        case SectionType::Breakdown:
            targetCurveY = 0.18f + 0.18f * std::sin(static_cast<float>(safeTime) * 0.30f);
            curveYRate = 0.85f;
            break;
    }
    targetCurveY = std::clamp(targetCurveY, kMinCurveY, kMaxCurveY);

    const float curveXLerp = 1.0f - std::exp(-dtSec * 1.15f);
    const float curveYLerp = 1.0f - std::exp(-dtSec * curveYRate);
    state_.curveX = std::clamp(state_.curveX + (targetCurveX - state_.curveX) * curveXLerp,
                               kMinCurveX, kMaxCurveX);
    state_.curveY = std::clamp(state_.curveY + (targetCurveY - state_.curveY) * curveYLerp,
                               kMinCurveY, kMaxCurveY);

    const float sectionWaveBoost = (section == SectionType::Drop) ? 0.12f : 0.0f;
    const float targetWaveAmp = 0.16f + 0.28f * state_.smoothEnergy + sectionWaveBoost;
    const float waveLerp = 1.0f - std::exp(-dtSec * 2.5f);
    state_.waveAmp += (targetWaveAmp - state_.waveAmp) * waveLerp;

    state_.wavePhase += dtSec * (0.95f + 1.35f * state_.smoothEnergy);
    if (state_.wavePhase >= kTwoPi) {
        state_.wavePhase = std::fmod(state_.wavePhase, kTwoPi);
    }
}

glm::vec3 TrackGenerator::evaluateTrackCurve(const glm::vec3& worldPos,
                                             const TrackCurveState& state,
                                             float carZ) noexcept {
    glm::vec3 out = worldPos;
    const float dz = std::max(0.0f, -(worldPos.z - carZ));
    const float dzNorm = dz * 0.01f;
    out.x += state.curveX * dzNorm * dzNorm * 8.0f;
    out.y += state.curveY * dzNorm * dzNorm * 4.5f +
             std::sin(dz * 0.035f + state.wavePhase) * state.waveAmp;
    return out;
}

}  // namespace neon
