#pragma once

#include "audio/BeatMap.hpp"

namespace neon {

/// Instantaneous highway curve/wave parameters sent to Renderer UBO binding 0.
struct TrackCurveState {
    float curveX = 0.0f;      // [-1.0, +1.0]
    float curveY = 0.0f;      // [-0.6, +0.8]
    float waveAmp = 0.25f;
    float wavePhase = 0.0f;
    float smoothEnergy = 0.0f;
};

/// Stub interface for Phase 4 phrase-driven road curvature, elevation, and energy smoothing.
class TrackGenerator {
public:
    virtual ~TrackGenerator() = default;

    virtual void reset() noexcept = 0;
    virtual void update(double audioTimeSec,
                        float dtSec,
                        float instantaneousEnergy,
                        SectionType section) noexcept = 0;
    virtual const TrackCurveState& curveState() const noexcept = 0;
};

}  // namespace neon
