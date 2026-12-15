#pragma once

#include "audio/BeatMap.hpp"

#include <glm/glm.hpp>

namespace neon {

/// Instantaneous highway curve/wave parameters sent to Renderer UBO binding 0.
struct TrackCurveState {
    float curveX = 0.0f;      // [-1.0, +1.0]
    float curveY = 0.0f;      // [-0.6, +0.8]
    float waveAmp = 0.25f;
    float wavePhase = 0.0f;
    float smoothEnergy = 0.20f;
};

/// Song-driven highway curvature, elevation hills, and wave generator.
/// Drives uTrackCurveX (8-bar phrase interpolation) and uTrackCurveY (build rise / drop plunge).
class TrackGenerator {
public:
    static constexpr float kMinCurveX = -1.0f;
    static constexpr float kMaxCurveX = 1.0f;
    static constexpr float kMinCurveY = -0.60f;
    static constexpr float kMaxCurveY = 0.80f;

    TrackGenerator() noexcept = default;

    void reset() noexcept;
    void setBpm(float bpm) noexcept;

    void update(double audioTimeSec,
                float dtSec,
                float instantaneousEnergy,
                SectionType section) noexcept;

    const TrackCurveState& curveState() const noexcept { return state_; }

    /// Exact CPU mirror of the shared GLSL applyTrackCurve(worldPos) formula (HANDOFF Section 4.2).
    static glm::vec3 evaluateTrackCurve(const glm::vec3& worldPos,
                                        const TrackCurveState& state,
                                        float carZ = 0.0f) noexcept;

private:
    TrackCurveState state_{};
    float bpm_ = 120.0f;
};

}  // namespace neon
