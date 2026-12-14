#pragma once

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

/// Stub interface for Phase 2 deterministic procedural synthwave WAV generator.
class SynthTrackGenerator {
public:
    static constexpr std::size_t kTrackCount = 5;

    virtual ~SynthTrackGenerator() = default;

    virtual SynthTrackDescriptor getDescriptor(SynthTrackId id) const noexcept = 0;
    virtual bool synthesizeTrackToPcm(SynthTrackId id,
                                      std::vector<float>& outStereoInterleaved,
                                      int32_t sampleRateHz = 44100) = 0;
    virtual bool ensureCachedWav(SynthTrackId id,
                                 const std::string& cacheDir,
                                 std::string& outWavPath) = 0;
};

}  // namespace neon
