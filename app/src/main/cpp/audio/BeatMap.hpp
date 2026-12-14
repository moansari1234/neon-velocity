#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace neon {

/// Intensity classification of a detected musical onset.
enum class BeatStrength : uint8_t {
    Normal = 0,
    Strong = 1,
    Drop = 2
};

/// Structural song section driven by smoothed 2-second RMS energy.
enum class SectionType : uint8_t {
    Intro = 0,
    Build = 1,
    Drop = 2,
    Breakdown = 3
};

/// Collectible beat orb event placed on lane [0..2] at exact audio timestamp.
struct BeatEvent {
    double timeSec = 0.0;
    int32_t lane = 1;
    BeatStrength strength = BeatStrength::Normal;
    float energy = 0.5f;
};

/// Hazard barrier event spawned in non-orb lanes on heavy bass hits.
struct ObstacleEvent {
    double timeSec = 0.0;
    int32_t lane = 0;
};

/// Road curvature/energy envelope segment driven by song structure.
struct RoadSection {
    double startSec = 0.0;
    double endSec = 0.0;
    SectionType type = SectionType::Intro;
    float energy = 0.3f;
};

/// Metadata describing a built-in, local, or live-streamed track.
struct TrackMetadata {
    std::string idHash;
    std::string title;
    std::string artist;
    float bpm = 120.0f;
    double durationSec = 0.0;
    bool isBuiltIn = false;
};

/// Complete pre-analyzed beatmap with BeatEvents, ObstacleEvents, RoadSections,
/// and 2-second smoothed RMS energy envelope.
struct BeatMap {
    TrackMetadata metadata;
    std::vector<BeatEvent> beats;
    std::vector<ObstacleEvent> obstacles;
    std::vector<RoadSection> sections;
    std::vector<float> energyCurve;       // Sampled uniformly over track duration
    float energyCurveStepSec = 0.5f;

    /// Verifies the Non-Negotiable Unblockable Highway Invariant (Section 10):
    /// No timestamp window of 300 ms may simultaneously block lanes {0, 1, 2}.
    bool validateSafeLanes(double windowSec = 0.30) const noexcept;
};

}  // namespace neon
