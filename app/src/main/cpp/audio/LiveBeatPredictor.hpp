#pragma once

#include "audio/BeatMap.hpp"
#include "audio/FFTProcessor.hpp"
#include "core/SpscRingBuffer.hpp"
#include "gameplay/RaceMode.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace neon {

/// Status of live audio capture / Tap-BPM fallback for YouTube Mode (Pipeline B).
enum class LiveCaptureMode : uint8_t {
    Inactive = 0,
    MediaProjectionActive,
    TapBpmFallback
};

/// Real-time FFT, 6-second spectral-flux autocorrelation BPM, phase lock,
/// and 2.2s lookahead predictive BeatEvent / ObstacleEvent generator (Pipeline B).
/// Zero heap allocations inside pushLivePcm() and update().
class LiveBeatPredictor {
public:
    static constexpr double kLookaheadSec = 2.2;
    static constexpr double kSafeLaneWindowSec = 0.30;
    static constexpr std::size_t kRingCapacity = 32768;
    static constexpr std::size_t kFluxHistorySize = 518;  // ~6.0s at 44100 Hz / 512 hop
    static constexpr std::size_t kMaxTapHistory = 8;
    static constexpr std::size_t kRecentBeatHistory = 16;
    static constexpr std::size_t kRecentObstacleHistory = 32;

    LiveBeatPredictor() noexcept;
    ~LiveBeatPredictor();

    LiveBeatPredictor(const LiveBeatPredictor&) = delete;
    LiveBeatPredictor& operator=(const LiveBeatPredictor&) = delete;

    void init(int32_t targetSampleRateHz = 44100);
    void shutdown() noexcept;
    void reset() noexcept;

    void setCaptureMode(LiveCaptureMode mode) noexcept;
    void setRaceMode(RaceModeId mode) noexcept;

    /// Producer-thread entry point: converts int16 PCM to float [-1, 1], resamples to
    /// targetSampleRateHz_, and pushes into the lock-free SPSC ring buffer. Zero allocations.
    void pushLivePcm(const int16_t* samples, std::size_t count, int32_t sampleRateHz) noexcept;

    /// Consumer-thread update (beats only).
    void update(double currentTimeSec,
                BeatEvent* outNewBeats,
                std::size_t maxNewBeats,
                std::size_t& outCount) noexcept;

    /// Consumer-thread update (beats + safe-lane obstacles). Zero heap allocations.
    void update(double currentTimeSec,
                BeatEvent* outNewBeats,
                std::size_t maxNewBeats,
                std::size_t& outBeatCount,
                ObstacleEvent* outNewObstacles,
                std::size_t maxNewObstacles,
                std::size_t& outObstacleCount) noexcept;

    void registerTapBpm(double tapTimeSec) noexcept;
    void setManualBpm(float bpm) noexcept;

    float lockedBpm() const noexcept;
    float liveEnergy01() const noexcept;
    float liveBassPulse01() const noexcept;
    LiveCaptureMode captureMode() const noexcept;
    const SpectrumFrame& latestSpectrum() const noexcept;

private:
    void resetConsumerState() noexcept;
    void processSingleFftFrame(double currentTimeSec) noexcept;
    void estimateTempoAndPhase(double currentTimeSec) noexcept;
    void synthesizeFallbackSpectrum(double currentTimeSec) noexcept;
    void emitPredictiveEvents(double currentTimeSec,
                              BeatEvent* outNewBeats,
                              std::size_t maxNewBeats,
                              std::size_t& outBeatCount,
                              ObstacleEvent* outNewObstacles,
                              std::size_t maxNewObstacles,
                              std::size_t& outObstacleCount) noexcept;
    int32_t advanceBeatLane(double beatTimeSec, float centroidHz) noexcept;
    bool tryPickSafeObstacleLane(double beatTimeSec, int32_t& outLane) const noexcept;

    SpscRingBuffer<float, kRingCapacity> ringBuffer_{};
    FFTProcessor fft_{};
    SpectrumFrame latestSpectrum_{};

    int32_t targetSampleRateHz_ = 44100;
    bool initialized_ = false;

    std::atomic<LiveCaptureMode> captureMode_{LiveCaptureMode::Inactive};
    std::atomic<RaceModeId> raceMode_{RaceModeId::Standard};
    std::atomic<float> lockedBpm_{120.0f};
    std::atomic<float> liveEnergy_{0.0f};
    std::atomic<float> liveBassPulse_{0.0f};

    std::atomic<bool> producerResetFlag_{false};
    std::atomic<bool> consumerResetFlag_{false};

    // Producer-only resampler state
    double resamplePos_ = 0.0;
    float prevInputSample_ = 0.0f;
    bool hasPrevInputSample_ = false;
    int32_t lastInputSampleRate_ = 44100;

    // Consumer-only FFT & spectral flux circular history
    std::array<float, FFTConstants::kWindowSize> pcmWindow_{};
    std::size_t hopFill_ = 0;
    std::array<float, FFTConstants::kNumBins> currMags_{};
    std::array<float, FFTConstants::kNumBins> prevMags_{};

    std::array<float, kFluxHistorySize> bassFluxRing_{};
    std::array<float, kFluxHistorySize> fullFluxRing_{};
    std::size_t fluxWriteIdx_ = 0;
    std::size_t fluxCount_ = 0;
    std::size_t framesSinceTempoEst_ = 0;
    double lastPcmProcessedSec_ = -100.0;

    // Envelope & centroid trackers
    float rmsPeakEma_ = 0.15f;
    float bassPeakEma_ = 0.10f;
    double centroidEma_ = 600.0;

    // Tempo & predictive grid state
    bool bpmLocked_ = false;
    bool beatGridInitialized_ = false;
    double anchorBeatTimeSec_ = 0.0;
    double nextBeatTimeSec_ = 0.0;
    double lastEmittedBeatTimeSec_ = -10.0;
    double lastObstacleTimeSec_ = -10.0;
    std::size_t beatEmitCounter_ = 0;
    std::size_t obstacleEmitCounter_ = 0;

    // Lane run state
    int32_t currentLane_ = 1;
    int32_t runRemaining_ = 4;
    int32_t runDirection_ = 1;

    // Tap-BPM state
    std::array<double, kMaxTapHistory> tapTimes_{};
    std::size_t tapCount_ = 0;

    // Fixed rings for Unblockable Highway Invariant
    std::array<BeatEvent, kRecentBeatHistory> recentBeats_{};
    std::size_t recentBeatWriteIdx_ = 0;
    std::size_t recentBeatCount_ = 0;

    std::array<ObstacleEvent, kRecentObstacleHistory> recentObstacles_{};
    std::size_t recentObstacleWriteIdx_ = 0;
    std::size_t recentObstacleCount_ = 0;
};

}  // namespace neon
