#pragma once

#include <cstdint>

namespace neon {

/// Synthesized one-shot SFX types triggered from gameplay without heap allocations.
enum class SfxType : uint8_t {
    LaneSwitch = 0,
    OrbPerfect,
    OrbGood,
    Crash,
    OverdriveActivate,
    MetronomeClick
};

/// Stub interface for Phase 2 Google Oboe playback stream, master audio clock,
/// and zero-allocation synthesized SFX mixer.
class AudioEngine {
public:
    static constexpr int32_t kSampleRateHz = 44100;
    static constexpr int32_t kChannels = 2;

    virtual ~AudioEngine() = default;

    virtual bool init() = 0;
    virtual void shutdown() noexcept = 0;

    /// Loads interleaved stereo float32 PCM buffer (44.1 kHz) for playback.
    virtual bool loadTrackPcm(const float* stereoInterleaved,
                              std::size_t frameCount,
                              int32_t sampleRateHz) = 0;

    virtual void play() noexcept = 0;
    virtual void pause() noexcept = 0;
    virtual void stop() noexcept = 0;
    virtual void seekSec(double timeSec) noexcept = 0;

    /// Master playback clock in seconds (before calibration offset).
    virtual double getPlaybackTimeSec() const noexcept = 0;
    virtual bool isPlaying() const noexcept = 0;

    virtual void setMasterVolume(float volume) noexcept = 0;
    virtual void setSfxVolume(float volume) noexcept = 0;
    virtual void triggerSfx(SfxType sfx) noexcept = 0;
};

}  // namespace neon
