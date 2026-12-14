#pragma once

#include "audio/BeatMap.hpp"
#include "gameplay/RaceMode.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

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

/// Offline spectral flux onset detector, BPM autocorrelator, Unblockable Highway
/// BeatMap builder, and JSON cache serializer (Pipeline A).
class OfflineBeatAnalyzer {
public:
    OfflineBeatAnalyzer() noexcept = default;
    ~OfflineBeatAnalyzer() = default;

    BeatMap analyzeMonoPcm(const float* monoSamples,
                           std::size_t sampleCount,
                           const TrackMetadata& metadata,
                           RaceModeId mode,
                           const AnalyzerConfig& config = {});

    BeatMap analyzeOrLoadCached(const float* monoSamples,
                                std::size_t sampleCount,
                                const TrackMetadata& metadata,
                                RaceModeId mode,
                                const std::string& cacheDir,
                                const AnalyzerConfig& config = {});

    static std::string computeSha256Hex(const uint8_t* data, std::size_t sizeBytes);
    static std::string computeFileHash(const std::string& filePath, const std::string& displayName);
    static std::string computeCacheKey(const std::string& idHash, RaceModeId mode);

    static bool saveBeatMapJson(const BeatMap& beatMap, const std::string& jsonPath);
    static bool loadBeatMapJson(const std::string& jsonPath, BeatMap& outBeatMap);
};

}  // namespace neon
