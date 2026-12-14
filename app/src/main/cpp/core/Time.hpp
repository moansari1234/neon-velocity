#pragma once

#include <algorithm>
#include <chrono>

namespace neon {

/// Monotonic high-resolution game clock with spiral-of-death delta clamping
/// and audio latency calibration offset support.
class Clock {
public:
    using SteadyClock = std::chrono::steady_clock;

    static constexpr double kMaxFrameDeltaSec = 0.05;  // 50 ms clamp (20 FPS floor)

    Clock() noexcept
        : startTime_(SteadyClock::now())
        , lastTick_(startTime_) {}

    /// Resets tick baseline (e.g., on app resume) so delta doesn't spike.
    void resetTick() noexcept {
        lastTick_ = SteadyClock::now();
    }

    /// Advances the clock and returns clamped frame delta in seconds.
    double tick() noexcept {
        const auto now = SteadyClock::now();
        const std::chrono::duration<double> dt = now - lastTick_;
        lastTick_ = now;
        return std::clamp(dt.count(), 0.0, kMaxFrameDeltaSec);
    }

    /// Total elapsed monotonic seconds since Clock construction.
    double elapsedSec() const noexcept {
        const std::chrono::duration<double> elapsed = SteadyClock::now() - startTime_;
        return elapsed.count();
    }

    void setAudioCalibrationOffsetSec(double offsetSec) noexcept {
        audioCalibrationOffsetSec_ = std::clamp(offsetSec, -0.25, 0.25);
    }

    double audioCalibrationOffsetSec() const noexcept {
        return audioCalibrationOffsetSec_;
    }

    /// Computes synchronized audio-visual timestamp from raw Oboe playback time.
    double syncedAudioTime(double rawOboeStreamTimeSec) const noexcept {
        return rawOboeStreamTimeSec + audioCalibrationOffsetSec_;
    }

private:
    SteadyClock::time_point startTime_;
    SteadyClock::time_point lastTick_;
    double audioCalibrationOffsetSec_ = 0.0;
};

}  // namespace neon
