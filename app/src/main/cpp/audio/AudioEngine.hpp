#pragma once

#include "core/SpscRingBuffer.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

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

/// Google Oboe low-latency stereo playback stream, master audio clock,
/// and zero-allocation synthesized SFX mixer.
class AudioEngine {
public:
    static constexpr int32_t kSampleRateHz = 44100;
    static constexpr int32_t kChannels = 2;
    static constexpr std::size_t kMaxSfxVoices = 16;
    static constexpr std::size_t kLiveTapCapacity = 8192;
    static constexpr uint32_t kInvalidSlot = 0xFFFFFFFFu;

    AudioEngine() noexcept;
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool init();
    void shutdown() noexcept;

    /// Checks for stream disconnect recovery on the engine thread (non-blocking).
    void maintainStream() noexcept;

    /// Suspends or resumes the underlying hardware stream for Android lifecycle events.
    void suspendStream() noexcept;
    void resumeStream() noexcept;

    /// Loads interleaved stereo float32 PCM buffer for playback (resamples to 44.1 kHz if needed).
    bool loadTrackPcm(const float* stereoInterleaved,
                      std::size_t frameCount,
                      int32_t sampleRateHz);

    void play() noexcept;
    void pause() noexcept;
    void stop() noexcept;
    void seekSec(double timeSec) noexcept;

    void setLooping(bool looping) noexcept;
    bool isLooping() const noexcept;
    bool isTrackFinished() const noexcept;
    double getTrackDurationSec() const noexcept;

    /// Master playback clock in seconds (before calibration offset).
    double getPlaybackTimeSec() const noexcept;
    bool isPlaying() const noexcept;
    bool isStreamActive() const noexcept;

    void setMasterVolume(float volume) noexcept;
    void setSfxVolume(float volume) noexcept;
    void setDuckGain(float gain) noexcept;
    float masterVolume() const noexcept;
    float sfxVolume() const noexcept;
    float duckGain() const noexcept;

    /// Triggers a zero-allocation synthesized SFX voice (safe from any thread).
    void triggerSfx(SfxType sfx) noexcept;

    /// Lock-free mixer core invoked by Oboe onAudioReady (and directly by desktop tests).
    /// Zero heap allocations, zero locks, zero blocking calls.
    void renderMixFrames(float* outStereoInterleaved, int32_t numFrames) noexcept;

    /// Pops recently mixed mono track samples for live FFT visualization.
    std::size_t popLiveMonoSamples(float* outSamples, std::size_t maxSamples) noexcept;

private:
    struct TrackSlot {
        std::vector<float> pcm;
        std::atomic<const float*> ptr{nullptr};
        std::atomic<std::size_t> frameCount{0};
    };

    struct SfxVoice {
        bool active = false;
        SfxType type = SfxType::LaneSwitch;
        uint32_t sampleIndex = 0;
        uint32_t durationSamples = 0;
        float phaseA = 0.0f;
        float phaseB = 0.0f;
        float phaseC = 0.0f;
        uint32_t noiseState = 0x12345678u;
        float gain = 1.0f;
    };

    struct ClockSnapshot {
        uint64_t framePos = 0;
        uint64_t epoch = 0;
        int64_t monotonicNs = 0;
        double latencySec = 0.0;
        bool playing = false;
    };

    void spawnSfxVoicesAudioThread() noexcept;
    void synthesizeVoiceSample(SfxVoice& voice, float& outL, float& outR) noexcept;
    void publishClockSnapshot(uint64_t framePos, uint64_t epoch, bool isPlaying) noexcept;

#ifdef __ANDROID__
    struct OboeBackend;
    std::unique_ptr<OboeBackend> oboe_;
#endif

    std::array<TrackSlot, 2> slots_{};
    std::atomic<uint32_t> activeSlot_{0};
    std::atomic<uint32_t> callbackActiveSlot_{kInvalidSlot};

    std::atomic<uint64_t> playheadFrame_{0};
    std::atomic<uint64_t> seekEpoch_{1};
    std::atomic<bool> playing_{false};
    std::atomic<bool> looping_{false};
    std::atomic<bool> trackFinished_{false};
    std::atomic<bool> initialized_{false};
    std::atomic<bool> shuttingDown_{false};
    std::atomic<bool> streamRunning_{false};
    std::atomic<bool> streamNeedsRestart_{false};
    std::atomic<bool> suspended_{false};
    std::atomic<int64_t> lastRestartAttemptNs_{0};
    std::atomic<float> masterVolume_{0.85f};
    std::atomic<float> sfxVolume_{0.90f};
    std::atomic<float> duckGain_{1.0f};
    std::atomic<double> outputLatencySec_{0.0};
    std::mutex loadMutex_;

    std::array<std::atomic<uint32_t>, 6> pendingSfxCounts_{};
    std::array<SfxVoice, kMaxSfxVoices> voices_{};
    uint32_t sfxSpawnCounter_ = 1u;

    std::atomic<uint64_t> clockSeq_{0};
    ClockSnapshot clockSnapshot_{};

    SpscRingBuffer<float, kLiveTapCapacity> liveTapRing_{};
};

}  // namespace neon
