#pragma once

#include "audio/BeatMap.hpp"
#include "audio/FFTProcessor.hpp"

#include <cstdint>

namespace neon {

/// Status of live audio capture / Tap-BPM fallback for YouTube Mode (Pipeline B).
enum class LiveCaptureMode : uint8_t {
    Inactive = 0,
    MediaProjectionActive,
    TapBpmFallback
};

/// Stub interface for Phase 6 real-time FFT + 6-second autocorrelation BPM + phase lock.
class LiveBeatPredictor {
public:
    static constexpr double kLookaheadSec = 2.2;

    virtual ~LiveBeatPredictor() = default;

    virtual void reset() noexcept = 0;
    virtual void pushLivePcm(const int16_t* samples, std::size_t count, int32_t sampleRateHz) noexcept = 0;
    virtual void update(double currentTimeSec,
                        BeatEvent* outNewBeats,
                        std::size_t maxNewBeats,
                        std::size_t& outCount) noexcept = 0;
    virtual void registerTapBpm(double tapTimeSec) noexcept = 0;
    virtual void setManualBpm(float bpm) noexcept = 0;

    virtual float lockedBpm() const noexcept = 0;
    virtual LiveCaptureMode captureMode() const noexcept = 0;
    virtual const SpectrumFrame& latestSpectrum() const noexcept = 0;
};

}  // namespace neon
