#include "audio/AudioEngine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#ifdef __ANDROID__
#include <android/log.h>
#include <oboe/Oboe.h>
#endif

namespace neon {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

inline float softClip(float x) noexcept {
    if (x > 1.25f) {
        return 0.99f;
    }
    if (x < -1.25f) {
        return -0.99f;
    }
    // Smooth cubic soft limiter near +/-1.0
    if (x > 0.85f) {
        const float t = (x - 0.85f) / 0.40f;
        return 0.85f + 0.14f * (t * (2.0f - t));
    }
    if (x < -0.85f) {
        const float t = (-x - 0.85f) / 0.40f;
        return -(0.85f + 0.14f * (t * (2.0f - t)));
    }
    return x;
}

inline uint32_t xorshift32(uint32_t& state) noexcept {
    uint32_t x = state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = (x != 0u) ? x : 0x9E3779B9u;
    return state;
}

inline float nextNoiseBipolar(uint32_t& state) noexcept {
    const uint32_t r = xorshift32(state);
    return (static_cast<float>(r & 0xFFFFu) / 32767.5f) - 1.0f;
}

inline int64_t steadyNowNs() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void resampleStereoLinearCubic(const float* src,
                               std::size_t srcFrames,
                               int32_t srcRate,
                               std::vector<float>& dst,
                               int32_t dstRate) {
    if (!src || srcFrames == 0 || srcRate <= 0 || dstRate <= 0) {
        dst.clear();
        return;
    }
    if (srcRate == dstRate) {
        dst.assign(src, src + srcFrames * 2u);
        return;
    }

    const double ratio = static_cast<double>(srcRate) / static_cast<double>(dstRate);
    const std::size_t dstFrames =
        std::max<std::size_t>(1u, static_cast<std::size_t>(std::llround(
                                      static_cast<double>(srcFrames) / ratio)));
    dst.resize(dstFrames * 2u);

    auto sampleAt = [&](std::ptrdiff_t idx, int ch) -> float {
        const std::ptrdiff_t clamped =
            std::clamp<std::ptrdiff_t>(idx, 0, static_cast<std::ptrdiff_t>(srcFrames) - 1);
        return src[static_cast<std::size_t>(clamped) * 2u + static_cast<std::size_t>(ch)];
    };

    for (std::size_t i = 0; i < dstFrames; ++i) {
        const double srcPos = static_cast<double>(i) * ratio;
        const auto i1 = static_cast<std::ptrdiff_t>(std::floor(srcPos));
        const float t = static_cast<float>(srcPos - static_cast<double>(i1));
        const float t2 = t * t;
        const float t3 = t2 * t;

        for (int ch = 0; ch < 2; ++ch) {
            const float p0 = sampleAt(i1 - 1, ch);
            const float p1 = sampleAt(i1, ch);
            const float p2 = sampleAt(i1 + 1, ch);
            const float p3 = sampleAt(i1 + 2, ch);

            const float a = -0.5f * p0 + 1.5f * p1 - 1.5f * p2 + 0.5f * p3;
            const float b = p0 - 2.5f * p1 + 2.0f * p2 - 0.5f * p3;
            const float c = -0.5f * p0 + 0.5f * p2;
            const float d = p1;
            dst[i * 2u + static_cast<std::size_t>(ch)] = a * t3 + b * t2 + c * t + d;
        }
    }
}

}  // namespace

#ifdef __ANDROID__
struct AudioEngine::OboeBackend final : public oboe::AudioStreamDataCallback,
                                      public oboe::AudioStreamErrorCallback {
    explicit OboeBackend(AudioEngine& owner) noexcept : owner_(owner) {}

    bool openAndStart() noexcept {
        std::lock_guard<std::mutex> lock(streamMutex_);
        return openAndStartLocked();
    }

    void suspend() noexcept {
        std::lock_guard<std::mutex> lock(streamMutex_);
        owner_.streamRunning_.store(false, std::memory_order_release);
        if (stream) {
            stream->requestPause();
            stream->requestFlush();
        }
    }

    bool resume() noexcept {
        std::lock_guard<std::mutex> lock(streamMutex_);
        if (!stream || owner_.streamNeedsRestart_.exchange(false, std::memory_order_acq_rel)) {
            if (!openAndStartLocked()) {
                if (!owner_.shuttingDown_.load(std::memory_order_acquire)) {
                    owner_.streamNeedsRestart_.store(true, std::memory_order_release);
                }
                return false;
            }
            return true;
        }
        const oboe::StreamState state = stream->getState();
        if (state == oboe::StreamState::Disconnected ||
            state == oboe::StreamState::Closed ||
            state == oboe::StreamState::Closing ||
            state == oboe::StreamState::Stopping ||
            state == oboe::StreamState::Uninitialized) {
            if (!openAndStartLocked()) {
                if (!owner_.shuttingDown_.load(std::memory_order_acquire)) {
                    owner_.streamNeedsRestart_.store(true, std::memory_order_release);
                }
                return false;
            }
            return true;
        }
        const oboe::Result res = stream->requestStart();
        if (res != oboe::Result::OK) {
            if (!openAndStartLocked()) {
                if (!owner_.shuttingDown_.load(std::memory_order_acquire)) {
                    owner_.streamNeedsRestart_.store(true, std::memory_order_release);
                }
                return false;
            }
            return true;
        }
        owner_.streamRunning_.store(true, std::memory_order_release);
        owner_.streamNeedsRestart_.store(false, std::memory_order_release);
        return true;
    }

    void closeStream() noexcept {
        std::lock_guard<std::mutex> lock(streamMutex_);
        closeStreamLocked();
    }

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* /*oboeStream*/,
                                          void* audioData,
                                          int32_t numFrames) override {
        auto* out = static_cast<float*>(audioData);
        owner_.renderMixFrames(out, numFrames);
        return oboe::DataCallbackResult::Continue;
    }

    void onErrorAfterClose(oboe::AudioStream* /*oboeStream*/, oboe::Result error) override {
        __android_log_print(ANDROID_LOG_WARN, "NeonAudioEngine",
                            "Oboe stream closed with error: %s", oboe::convertToText(error));
        owner_.streamRunning_.store(false, std::memory_order_release);
        if (!owner_.shuttingDown_.load(std::memory_order_acquire)) {
            owner_.streamNeedsRestart_.store(true, std::memory_order_release);
        }
    }

private:
    bool openAndStartLocked() noexcept {
        closeStreamLocked();

        oboe::AudioStreamBuilder builder;
        builder.setDirection(oboe::Direction::Output)
            ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
            ->setSharingMode(oboe::SharingMode::Exclusive)
            ->setFormat(oboe::AudioFormat::Float)
            ->setChannelCount(oboe::ChannelCount::Stereo)
            ->setSampleRate(AudioEngine::kSampleRateHz)
            ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
            ->setUsage(oboe::Usage::Game)
            ->setContentType(oboe::ContentType::Music)
            ->setDataCallback(this)
            ->setErrorCallback(this);

        oboe::Result result = builder.openStream(stream);
        if (result != oboe::Result::OK || !stream) {
            // Retry with Shared mode if Exclusive fails on this device
            builder.setSharingMode(oboe::SharingMode::Shared);
            result = builder.openStream(stream);
            if (result != oboe::Result::OK || !stream) {
                __android_log_print(ANDROID_LOG_ERROR, "NeonAudioEngine",
                                    "Oboe openStream failed: %s", oboe::convertToText(result));
                stream.reset();
                return false;
            }
        }

        // Keep callback bursts responsive (2x framesPerBurst avoids glitching)
        const int32_t framesPerBurst = stream->getFramesPerBurst();
        if (framesPerBurst > 0) {
            stream->setBufferSizeInFrames(framesPerBurst * 2);
        }

        const auto latencyRes = stream->calculateLatencyMillis();
        if (latencyRes) {
            owner_.outputLatencySec_.store(
                std::clamp(latencyRes.value() * 0.001, 0.0, 0.25),
                std::memory_order_release);
        } else {
            const double fallbackSec =
                (framesPerBurst > 0)
                    ? (static_cast<double>(framesPerBurst * 2) / AudioEngine::kSampleRateHz)
                    : 0.020;
            owner_.outputLatencySec_.store(fallbackSec, std::memory_order_release);
        }

        result = stream->requestStart();
        if (result != oboe::Result::OK) {
            __android_log_print(ANDROID_LOG_ERROR, "NeonAudioEngine",
                                "Oboe requestStart failed: %s", oboe::convertToText(result));
            closeStreamLocked();
            return false;
        }

        owner_.streamRunning_.store(true, std::memory_order_release);
        owner_.streamNeedsRestart_.store(false, std::memory_order_release);
        __android_log_print(ANDROID_LOG_INFO, "NeonAudioEngine",
                            "Oboe stream started: api=%d, sr=%d, burst=%d, latencyMs=%.1f",
                            static_cast<int>(stream->getAudioApi()),
                            stream->getSampleRate(),
                            framesPerBurst,
                            owner_.outputLatencySec_.load(std::memory_order_relaxed) * 1000.0);
        return true;
    }

    void closeStreamLocked() noexcept {
        owner_.streamRunning_.store(false, std::memory_order_release);
        if (stream) {
            stream->requestStop();
            stream->close();
            stream.reset();
        }
    }

    AudioEngine& owner_;
    std::mutex streamMutex_;
    std::shared_ptr<oboe::AudioStream> stream;
};
#endif  // __ANDROID__

AudioEngine::AudioEngine() noexcept = default;

AudioEngine::~AudioEngine() {
    shutdown();
}

bool AudioEngine::init() {
    shuttingDown_.store(false, std::memory_order_release);
    suspended_.store(false, std::memory_order_release);
    streamNeedsRestart_.store(false, std::memory_order_release);
    lastRestartAttemptNs_.store(0, std::memory_order_release);
    if (initialized_.load(std::memory_order_acquire)) {
        return true;
    }

#ifdef __ANDROID__
    if (!oboe_) {
        oboe_ = std::make_unique<OboeBackend>(*this);
    }
    if (!oboe_->openAndStart()) {
        oboe_.reset();
        return false;
    }
#endif

    initialized_.store(true, std::memory_order_release);
    return true;
}

void AudioEngine::shutdown() noexcept {
    shuttingDown_.store(true, std::memory_order_release);
    playing_.store(false, std::memory_order_release);
    suspended_.store(false, std::memory_order_release);

#ifdef __ANDROID__
    if (oboe_) {
        oboe_->closeStream();
        oboe_.reset();
    }
#endif

    initialized_.store(false, std::memory_order_release);
    streamRunning_.store(false, std::memory_order_release);
    streamNeedsRestart_.store(false, std::memory_order_release);
    lastRestartAttemptNs_.store(0, std::memory_order_release);
}

void AudioEngine::maintainStream() noexcept {
#ifdef __ANDROID__
    if (!initialized_.load(std::memory_order_acquire) ||
        shuttingDown_.load(std::memory_order_acquire) ||
        suspended_.load(std::memory_order_acquire) ||
        !oboe_) {
        return;
    }
    if (!streamNeedsRestart_.load(std::memory_order_acquire)) {
        return;
    }
    const int64_t nowNs = steadyNowNs();
    const int64_t prevNs = lastRestartAttemptNs_.load(std::memory_order_acquire);
    if (prevNs != 0 && (nowNs - prevNs) < 300'000'000LL) {
        return;
    }
    if (!streamNeedsRestart_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    lastRestartAttemptNs_.store(nowNs, std::memory_order_release);
    if (!oboe_->openAndStart() && !shuttingDown_.load(std::memory_order_acquire)) {
        streamNeedsRestart_.store(true, std::memory_order_release);
    }
#endif
}

void AudioEngine::suspendStream() noexcept {
    suspended_.store(true, std::memory_order_release);
#ifdef __ANDROID__
    if (oboe_) {
        oboe_->suspend();
    }
#endif
}

void AudioEngine::resumeStream() noexcept {
    suspended_.store(false, std::memory_order_release);
#ifdef __ANDROID__
    if (initialized_.load(std::memory_order_acquire) &&
        !shuttingDown_.load(std::memory_order_acquire) &&
        oboe_) {
        oboe_->resume();
    }
#endif
}

bool AudioEngine::loadTrackPcm(const float* stereoInterleaved,
                               std::size_t frameCount,
                               int32_t sampleRateHz) {
    if (!stereoInterleaved || frameCount == 0 || sampleRateHz <= 0) {
        return false;
    }

    std::lock_guard<std::mutex> loadLock(loadMutex_);
    playing_.store(false, std::memory_order_release);

    const uint32_t current = activeSlot_.load(std::memory_order_acquire);
    const uint32_t next = 1u - current;

    // Ensure any audio callback that loaded `next` before `activeSlot_` last swapped
    // has either switched away or completed before mutating `slots_[next]`.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    while (callbackActiveSlot_.load(std::memory_order_seq_cst) == next) {
        std::this_thread::yield();
    }

    TrackSlot& dst = slots_[next];
    dst.ptr.store(nullptr, std::memory_order_release);
    dst.frameCount.store(0, std::memory_order_release);

    resampleStereoLinearCubic(stereoInterleaved, frameCount, sampleRateHz, dst.pcm, kSampleRateHz);
    if (dst.pcm.empty()) {
        return false;
    }

    const std::size_t outFrames = dst.pcm.size() / 2u;
    dst.ptr.store(dst.pcm.data(), std::memory_order_release);
    dst.frameCount.store(outFrames, std::memory_order_release);

    playheadFrame_.store(0, std::memory_order_release);
    trackFinished_.store(false, std::memory_order_release);
    seekEpoch_.fetch_add(1, std::memory_order_acq_rel);
    activeSlot_.store(next, std::memory_order_seq_cst);
    liveTapRing_.clear();
    return true;
}

void AudioEngine::play() noexcept {
    if (trackFinished_.load(std::memory_order_acquire)) {
        seekSec(0.0);
    }
    playing_.store(true, std::memory_order_release);
}

void AudioEngine::pause() noexcept {
    playing_.store(false, std::memory_order_release);
}

void AudioEngine::stop() noexcept {
    playing_.store(false, std::memory_order_release);
    seekSec(0.0);
}

void AudioEngine::seekSec(double timeSec) noexcept {
    const uint32_t slot = activeSlot_.load(std::memory_order_acquire);
    const std::size_t totalFrames = slots_[slot].frameCount.load(std::memory_order_acquire);
    const double maxSec = static_cast<double>(totalFrames) / static_cast<double>(kSampleRateHz);
    const double clampedSec = std::clamp(timeSec, 0.0, maxSec);
    const uint64_t targetFrame = static_cast<uint64_t>(
        std::llround(clampedSec * static_cast<double>(kSampleRateHz)));

    seekEpoch_.fetch_add(1, std::memory_order_acq_rel);
    playheadFrame_.store(std::min<uint64_t>(targetFrame, totalFrames), std::memory_order_release);
    trackFinished_.store(totalFrames > 0 && targetFrame >= totalFrames, std::memory_order_release);
    seekEpoch_.fetch_add(1, std::memory_order_acq_rel);
}

void AudioEngine::setLooping(bool looping) noexcept {
    looping_.store(looping, std::memory_order_release);
}

bool AudioEngine::isLooping() const noexcept {
    return looping_.load(std::memory_order_acquire);
}

bool AudioEngine::isTrackFinished() const noexcept {
    return trackFinished_.load(std::memory_order_acquire);
}

double AudioEngine::getTrackDurationSec() const noexcept {
    const uint32_t slot = activeSlot_.load(std::memory_order_acquire);
    const std::size_t frames = slots_[slot].frameCount.load(std::memory_order_acquire);
    return static_cast<double>(frames) / static_cast<double>(kSampleRateHz);
}

double AudioEngine::getPlaybackTimeSec() const noexcept {
    const bool isNowPlaying = playing_.load(std::memory_order_acquire);
    const bool isHardwareActive = streamRunning_.load(std::memory_order_acquire);
    const uint64_t rawFrame = playheadFrame_.load(std::memory_order_acquire);
    const double fallbackSec = static_cast<double>(rawFrame) / static_cast<double>(kSampleRateHz);

    if (!isNowPlaying || !isHardwareActive) {
        return fallbackSec;
    }

    ClockSnapshot snap{};
    bool gotSnap = false;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const uint64_t s1 = clockSeq_.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) {
            continue;
        }
        snap = clockSnapshot_;
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint64_t s2 = clockSeq_.load(std::memory_order_relaxed);
        if (s1 == s2) {
            gotSnap = true;
            break;
        }
    }

    if (!gotSnap || !snap.playing || snap.epoch != seekEpoch_.load(std::memory_order_acquire)) {
        return fallbackSec;
    }

    const int64_t dtNs = steadyNowNs() - snap.monotonicNs;
    const double dtSec = std::clamp(static_cast<double>(dtNs) * 1e-9, 0.0, 0.045);
    const double baseSec =
        static_cast<double>(snap.framePos) / static_cast<double>(kSampleRateHz) - snap.latencySec;
    const double estSec = baseSec + dtSec;
    return std::clamp(estSec, 0.0, getTrackDurationSec());
}

bool AudioEngine::isPlaying() const noexcept {
    return playing_.load(std::memory_order_acquire);
}

bool AudioEngine::isStreamActive() const noexcept {
    return streamRunning_.load(std::memory_order_acquire);
}

void AudioEngine::setMasterVolume(float volume) noexcept {
    masterVolume_.store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_release);
}

void AudioEngine::setSfxVolume(float volume) noexcept {
    sfxVolume_.store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_release);
}

void AudioEngine::setDuckGain(float gain) noexcept {
    duckGain_.store(std::clamp(gain, 0.0f, 1.0f), std::memory_order_release);
}

float AudioEngine::masterVolume() const noexcept {
    return masterVolume_.load(std::memory_order_acquire);
}

float AudioEngine::sfxVolume() const noexcept {
    return sfxVolume_.load(std::memory_order_acquire);
}

float AudioEngine::duckGain() const noexcept {
    return duckGain_.load(std::memory_order_acquire);
}

void AudioEngine::triggerSfx(SfxType sfx) noexcept {
    const auto idx = static_cast<std::size_t>(sfx);
    if (idx < pendingSfxCounts_.size()) {
        pendingSfxCounts_[idx].fetch_add(1u, std::memory_order_relaxed);
    }
}

std::size_t AudioEngine::popLiveMonoSamples(float* outSamples, std::size_t maxSamples) noexcept {
    return liveTapRing_.popBatch(outSamples, maxSamples);
}

void AudioEngine::publishClockSnapshot(uint64_t framePos,
                                       uint64_t epoch,
                                       bool isPlaying) noexcept {
    const uint64_t seq = clockSeq_.load(std::memory_order_relaxed);
    clockSeq_.store(seq + 1u, std::memory_order_release);
    clockSnapshot_.framePos = framePos;
    clockSnapshot_.epoch = epoch;
    clockSnapshot_.monotonicNs = steadyNowNs();
    clockSnapshot_.latencySec = outputLatencySec_.load(std::memory_order_relaxed);
    clockSnapshot_.playing = isPlaying;
    clockSeq_.store(seq + 2u, std::memory_order_release);
}

void AudioEngine::spawnSfxVoicesAudioThread() noexcept {
    for (std::size_t typeIdx = 0; typeIdx < pendingSfxCounts_.size(); ++typeIdx) {
        uint32_t count = pendingSfxCounts_[typeIdx].exchange(0u, std::memory_order_acq_rel);
        if (count == 0u) {
            continue;
        }
        // Cap simultaneous duplicate triggers from the same frame burst to 2
        if (count > 2u) {
            count = 2u;
        }
        const auto sfxType = static_cast<SfxType>(typeIdx);

        for (uint32_t n = 0; n < count; ++n) {
            // Find an inactive voice, or steal the oldest voice (highest sampleIndex)
            std::size_t targetSlot = 0u;
            uint32_t oldestAge = 0u;
            bool foundFree = false;
            for (std::size_t v = 0; v < voices_.size(); ++v) {
                if (!voices_[v].active) {
                    targetSlot = v;
                    foundFree = true;
                    break;
                }
                if (voices_[v].sampleIndex >= oldestAge) {
                    oldestAge = voices_[v].sampleIndex;
                    targetSlot = v;
                }
            }
            (void)foundFree;

            SfxVoice& voice = voices_[targetSlot];
            voice.active = true;
            voice.type = sfxType;
            voice.sampleIndex = 0u;
            voice.phaseA = 0.0f;
            voice.phaseB = 0.0f;
            voice.phaseC = 0.0f;
            voice.noiseState = 0x9E3779B9u ^ (sfxSpawnCounter_ * 747796405u + 2891336453u);
            ++sfxSpawnCounter_;

            switch (sfxType) {
                case SfxType::LaneSwitch:
                    voice.durationSamples = static_cast<uint32_t>(0.070 * kSampleRateHz);
                    voice.gain = 0.34f;
                    break;
                case SfxType::OrbPerfect:
                    voice.durationSamples = static_cast<uint32_t>(0.190 * kSampleRateHz);
                    voice.gain = 0.42f;
                    break;
                case SfxType::OrbGood:
                    voice.durationSamples = static_cast<uint32_t>(0.140 * kSampleRateHz);
                    voice.gain = 0.34f;
                    break;
                case SfxType::Crash:
                    voice.durationSamples = static_cast<uint32_t>(0.300 * kSampleRateHz);
                    voice.gain = 0.65f;
                    break;
                case SfxType::OverdriveActivate:
                    voice.durationSamples = static_cast<uint32_t>(0.420 * kSampleRateHz);
                    voice.gain = 0.50f;
                    break;
                case SfxType::MetronomeClick:
                    voice.durationSamples = static_cast<uint32_t>(0.025 * kSampleRateHz);
                    voice.gain = 0.55f;
                    break;
            }
        }
    }
}

void AudioEngine::synthesizeVoiceSample(SfxVoice& voice, float& outL, float& outR) noexcept {
    if (!voice.active) {
        return;
    }
    if (voice.sampleIndex >= voice.durationSamples || voice.durationSamples == 0u) {
        voice.active = false;
        return;
    }

    const float u = static_cast<float>(voice.sampleIndex) / static_cast<float>(voice.durationSamples);
    const float invSr = 1.0f / static_cast<float>(kSampleRateHz);
    float left = 0.0f;
    float right = 0.0f;

    switch (voice.type) {
        case SfxType::LaneSwitch: {
            // Crisp synth whoosh + upward FM blip
            const float freq = 480.0f + 520.0f * (1.0f - std::exp(-u * 6.0f));
            voice.phaseA += kTwoPi * freq * invSr;
            if (voice.phaseA >= kTwoPi) {
                voice.phaseA -= kTwoPi;
            }
            const float env = std::exp(-u * 6.5f) * (1.0f - u);
            const float tone = std::sin(voice.phaseA) * 0.70f +
                               nextNoiseBipolar(voice.noiseState) * 0.22f * std::exp(-u * 9.0f);
            const float sig = tone * env * voice.gain;
            left = sig;
            right = sig;
            break;
        }
        case SfxType::OrbPerfect: {
            // Bright synthwave octave+fifth bell chime (880 / 1320 / 1760 Hz)
            const float f1 = 880.0f;
            const float f2 = 1320.0f;
            const float f3 = 1760.0f;
            voice.phaseA += kTwoPi * f1 * invSr;
            voice.phaseB += kTwoPi * f2 * invSr;
            voice.phaseC += kTwoPi * f3 * invSr;
            if (voice.phaseA >= kTwoPi) voice.phaseA -= kTwoPi;
            if (voice.phaseB >= kTwoPi) voice.phaseB -= kTwoPi;
            if (voice.phaseC >= kTwoPi) voice.phaseC -= kTwoPi;

            const float attack = std::min(1.0f, u * 45.0f);
            const float env = attack * std::exp(-u * 5.2f);
            const float core = 0.55f * std::sin(voice.phaseA) +
                               0.30f * std::sin(voice.phaseB) +
                               0.20f * std::sin(voice.phaseC);
            left = core * env * voice.gain * 0.95f;
            right = core * env * voice.gain * 1.05f;
            break;
        }
        case SfxType::OrbGood: {
            const float f1 = 660.0f;
            const float f2 = 990.0f;
            voice.phaseA += kTwoPi * f1 * invSr;
            voice.phaseB += kTwoPi * f2 * invSr;
            if (voice.phaseA >= kTwoPi) voice.phaseA -= kTwoPi;
            if (voice.phaseB >= kTwoPi) voice.phaseB -= kTwoPi;

            const float attack = std::min(1.0f, u * 35.0f);
            const float env = attack * std::exp(-u * 5.5f);
            const float sig = (0.70f * std::sin(voice.phaseA) + 0.30f * std::sin(voice.phaseB)) *
                              env * voice.gain;
            left = sig;
            right = sig;
            break;
        }
        case SfxType::Crash: {
            // Heavy pitch-dropped impact sub + gritty noise crunch
            const float subFreq = 42.0f + 125.0f * std::exp(-u * 14.0f);
            voice.phaseA += kTwoPi * subFreq * invSr;
            if (voice.phaseA >= kTwoPi) voice.phaseA -= kTwoPi;

            const float subEnv = std::exp(-u * 6.5f);
            const float noiseEnv = std::exp(-u * 9.0f);
            const float thump = std::tanh(1.8f * std::sin(voice.phaseA)) * subEnv;
            const float crunchL = nextNoiseBipolar(voice.noiseState) * noiseEnv;
            const float crunchR = nextNoiseBipolar(voice.noiseState) * noiseEnv;
            left = (0.65f * thump + 0.55f * crunchL) * voice.gain;
            right = (0.65f * thump + 0.55f * crunchR) * voice.gain;
            break;
        }
        case SfxType::OverdriveActivate: {
            // Rising synthwave power-chord sweep (A3 -> A4 + E5)
            const float baseFreq = 220.0f * (1.0f + 1.0f * u);
            voice.phaseA += kTwoPi * baseFreq * invSr;
            voice.phaseB += kTwoPi * (baseFreq * 1.5f) * invSr;
            voice.phaseC += kTwoPi * (baseFreq * 2.01f) * invSr;
            if (voice.phaseA >= kTwoPi) voice.phaseA -= kTwoPi;
            if (voice.phaseB >= kTwoPi) voice.phaseB -= kTwoPi;
            if (voice.phaseC >= kTwoPi) voice.phaseC -= kTwoPi;

            const float sawA = (voice.phaseA / kTwoPi) * 2.0f - 1.0f;
            const float sawB = (voice.phaseB / kTwoPi) * 2.0f - 1.0f;
            const float env = std::min(1.0f, u * 12.0f) * std::exp(-u * 2.6f);
            const float mix = (0.45f * sawA + 0.35f * sawB + 0.25f * std::sin(voice.phaseC)) *
                              env * voice.gain;
            left = mix;
            right = mix;
            break;
        }
        case SfxType::MetronomeClick: {
            // Sharp phase-accurate calibration tick
            voice.phaseA += kTwoPi * 1760.0f * invSr;
            if (voice.phaseA >= kTwoPi) voice.phaseA -= kTwoPi;
            const float env = std::exp(-u * 11.0f);
            const float sig = std::sin(voice.phaseA) * env * voice.gain;
            left = sig;
            right = sig;
            break;
        }
    }

    ++voice.sampleIndex;
    outL += left;
    outR += right;
}

void AudioEngine::renderMixFrames(float* outStereoInterleaved, int32_t numFrames) noexcept {
    if (!outStereoInterleaved || numFrames <= 0) {
        return;
    }

    spawnSfxVoicesAudioThread();

    uint32_t slot = activeSlot_.load(std::memory_order_acquire);
    for (;;) {
        callbackActiveSlot_.store(slot, std::memory_order_seq_cst);
        const uint32_t verifiedSlot = activeSlot_.load(std::memory_order_seq_cst);
        if (verifiedSlot == slot) {
            break;
        }
        slot = verifiedSlot;
    }

    const float* trackPcm = slots_[slot].ptr.load(std::memory_order_acquire);
    const std::size_t totalFrames = slots_[slot].frameCount.load(std::memory_order_acquire);

    const uint64_t epochBefore = seekEpoch_.load(std::memory_order_acquire);
    std::size_t frameIdx = static_cast<std::size_t>(playheadFrame_.load(std::memory_order_acquire));
    const bool isNowPlaying = playing_.load(std::memory_order_acquire);
    const bool isLoop = looping_.load(std::memory_order_acquire);
    const float duck = duckGain_.load(std::memory_order_acquire);
    const float masterVol = masterVolume_.load(std::memory_order_acquire) * duck;
    const float sfxVol = sfxVolume_.load(std::memory_order_acquire) * duck;

    std::array<float, 256> monoTapBuf{};
    std::size_t monoTapCount = 0u;
    bool reachedEnd = false;

    for (int32_t i = 0; i < numFrames; ++i) {
        float musicL = 0.0f;
        float musicR = 0.0f;

        if (isNowPlaying && trackPcm != nullptr && totalFrames > 0u) {
            if (frameIdx >= totalFrames) {
                if (isLoop) {
                    frameIdx %= totalFrames;
                } else {
                    reachedEnd = true;
                }
            }
            if (frameIdx < totalFrames) {
                const std::size_t sIdx = frameIdx * 2u;
                musicL = trackPcm[sIdx] * masterVol;
                musicR = trackPcm[sIdx + 1u] * masterVol;
                ++frameIdx;
                if (frameIdx >= totalFrames && isLoop) {
                    frameIdx = 0u;
                }
            }
        }

        float sfxL = 0.0f;
        float sfxR = 0.0f;
        for (auto& voice : voices_) {
            if (voice.active) {
                synthesizeVoiceSample(voice, sfxL, sfxR);
            }
        }
        sfxL *= sfxVol;
        sfxR *= sfxVol;

        const float mixL = softClip(musicL + sfxL);
        const float mixR = softClip(musicR + sfxR);
        outStereoInterleaved[static_cast<std::size_t>(i) * 2u] = mixL;
        outStereoInterleaved[static_cast<std::size_t>(i) * 2u + 1u] = mixR;

        // Tap track audio (or combined mix when playing) into lock-free ring buffer for FFT
        monoTapBuf[monoTapCount++] = 0.5f * (musicL + musicR);
        if (monoTapCount == monoTapBuf.size()) {
            liveTapRing_.pushBatch(monoTapBuf.data(), monoTapCount);
            monoTapCount = 0u;
        }
    }

    if (monoTapCount > 0u) {
        liveTapRing_.pushBatch(monoTapBuf.data(), monoTapCount);
    }

    // Only commit frame advance if no concurrent seekSec/loadTrackPcm changed epoch
    if (seekEpoch_.load(std::memory_order_acquire) == epochBefore) {
        playheadFrame_.store(frameIdx, std::memory_order_release);
        if (reachedEnd && !isLoop) {
            trackFinished_.store(true, std::memory_order_release);
            playing_.store(false, std::memory_order_release);
        }
        publishClockSnapshot(frameIdx, epochBefore, isNowPlaying && !reachedEnd);
    }

    callbackActiveSlot_.store(kInvalidSlot, std::memory_order_release);
}

}  // namespace neon
