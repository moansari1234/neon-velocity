#pragma once

#include "audio/BeatMap.hpp"
#include "gameplay/RaceMode.hpp"

#include <cstdint>

namespace neon {

/// Configuration parameters for spectral flux onset detection and BPM autocorrelation.
struct AnalyzerConfig {
    int32_t sampleRateHz = 44100;
    float sensitivityLambda = 1.45f;
    float refractoryMsStandard = 160.0f;
    float refractoryMsHardcore = 115.0f;
    float minBpm = 75.0f;
    float maxBpm = 175.0f;
    double safeLaneWindowSec = 0.30;
};

/// Stub interface for Phase 2 OfflineBeatAnalyzer (Pipeline A).
class OfflineBeatAnalyzer {
public:
    virtual ~OfflineBeatAnalyzer() = default;

    virtual BeatMap analyzeMonoPcm(const float* monoSamples,
                                   std::size_t sampleCount,
                                   const TrackMetadata& metadata,
                                   RaceModeId mode,
                                   const AnalyzerConfig& config = {}) = 0;
};

}  // namespace neon
