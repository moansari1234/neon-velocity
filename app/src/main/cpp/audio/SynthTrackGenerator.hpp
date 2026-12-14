#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace neon {

/// Built-in deterministic procedural synthwave tracks (HANDOFF.md Section 3.1).
enum class SynthTrackId : uint8_t {
    NeonHorizon = 0,  // 108 BPM, 135s, A Minor
    CyberDrift,       // 122 BPM, 150s, D Minor
    ChromePulse,      // 128 BPM, 160s, F Minor
    VaporGrid,        // 114 BPM, 145s, C Minor
    Overclocked       // 138 BPM, 170s, E Minor
};

struct SynthTrackDescriptor {
    SynthTrackId id = SynthTrackId::NeonHorizon;
    const char* idHash = "";
    const char* title = "";
    const char* musicalKey = "";
    float bpm = 120.0f;
    float durationSec = 135.0f;
};

/// Deterministic zero-dependency procedural synthwave track synthesizer and WAV cache.
class SynthTrackGenerator {
public:
    static constexpr std::size_t kTrackCount = 5;
    static constexpr int32_t kDefaultSampleRateHz = 44100;

    SynthTrackGenerator() noexcept = default;
    ~SynthTrackGenerator() = default;

    SynthTrackDescriptor getDescriptor(SynthTrackId id) const noexcept;
    static SynthTrackId trackIdFromIndex(std::size_t index) noexcept;

    bool synthesizeTrackToPcm(SynthTrackId id,
                              std::vector<float>& outStereoInterleaved,
                              int32_t sampleRateHz = kDefaultSampleRateHz);

    bool ensureCachedWav(SynthTrackId id,
                         const std::string& cacheDir,
                         std::string& outWavPath);
};

}  // namespace neon
