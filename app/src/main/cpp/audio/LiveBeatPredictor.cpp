#include "audio/LiveBeatPredictor.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace neon {

namespace {

constexpr float kInt16ToFloat = 1.0f / 32768.0f;
constexpr float kMinBpm = 75.0f;
constexpr float kMaxBpm = 175.0f;
constexpr float kManualMinBpm = 60.0f;
constexpr float kManualMaxBpm = 200.0f;

inline float int16ToFloat(int16_t s) noexcept {
    return std::clamp(static_cast<float>(s) * kInt16ToFloat, -1.0f, 1.0f);
}

}  // namespace

LiveBeatPredictor::LiveBeatPredictor() noexcept = default;

LiveBeatPredictor::~LiveBeatPredictor() {
    shutdown();
}

void LiveBeatPredictor::init(int32_t targetSampleRateHz) {
    targetSampleRateHz_ = std::max<int32_t>(8000, targetSampleRateHz);
    fft_.init(targetSampleRateHz_);
    initialized_ = true;
    reset();
}

void LiveBeatPredictor::shutdown() noexcept {
    fft_.shutdown();
    initialized_ = false;
}

void LiveBeatPredictor::reset() noexcept {
    producerResetFlag_.store(true, std::memory_order_release);
    consumerResetFlag_.store(true, std::memory_order_release);
    lockedBpm_.store(120.0f, std::memory_order_release);
    liveEnergy_.store(0.0f, std::memory_order_release);
    liveBassPulse_.store(0.0f, std::memory_order_release);
    resetConsumerState();
}

void LiveBeatPredictor::resetConsumerState() noexcept {
    latestSpectrum_ = SpectrumFrame{};
    pcmWindow_.fill(0.0f);
    hopFill_ = 0;
    currMags_.fill(0.0f);
    prevMags_.fill(0.0f);

    bassFluxRing_.fill(0.0f);
    fullFluxRing_.fill(0.0f);
    fluxWriteIdx_ = 0;
    fluxCount_ = 0;
    framesSinceTempoEst_ = 0;
    lastPcmProcessedSec_ = -100.0;

    rmsPeakEma_ = 0.15f;
    bassPeakEma_ = 0.10f;
    centroidEma_ = 600.0;

    bpmLocked_ = false;
    beatGridInitialized_ = false;
    anchorBeatTimeSec_ = 0.0;
    nextBeatTimeSec_ = 0.0;
    lastEmittedBeatTimeSec_ = -10.0;
    lastObstacleTimeSec_ = -10.0;
    beatEmitCounter_ = 0;
    obstacleEmitCounter_ = 0;

    currentLane_ = 1;
    runRemaining_ = 4;
    runDirection_ = 1;

    tapTimes_.fill(0.0);
    tapCount_ = 0;

    recentBeats_.fill(BeatEvent{});
    recentBeatWriteIdx_ = 0;
    recentBeatCount_ = 0;

    recentObstacles_.fill(ObstacleEvent{});
    recentObstacleWriteIdx_ = 0;
    recentObstacleCount_ = 0;
}

void LiveBeatPredictor::setCaptureMode(LiveCaptureMode mode) noexcept {
    captureMode_.store(mode, std::memory_order_release);
}

void LiveBeatPredictor::setRaceMode(RaceModeId mode) noexcept {
    raceMode_.store(mode, std::memory_order_release);
}

void LiveBeatPredictor::pushLivePcm(const int16_t* samples,
                                    std::size_t count,
                                    int32_t sampleRateHz) noexcept {
    if (!samples || count == 0u || sampleRateHz <= 0) {
        return;
    }

    if (producerResetFlag_.exchange(false, std::memory_order_acq_rel)) {
        resamplePos_ = 0.0;
        prevInputSample_ = 0.0f;
        hasPrevInputSample_ = false;
        lastInputSampleRate_ = sampleRateHz;
    }

    if (sampleRateHz != lastInputSampleRate_) {
        resamplePos_ = 0.0;
        prevInputSample_ = 0.0f;
        hasPrevInputSample_ = false;
        lastInputSampleRate_ = sampleRateHz;
    }

    std::array<float, 512> outChunk{};
    std::size_t outFill = 0;

    if (sampleRateHz == targetSampleRateHz_) {
        for (std::size_t i = 0; i < count; ++i) {
            outChunk[outFill++] = int16ToFloat(samples[i]);
            if (outFill == outChunk.size()) {
                ringBuffer_.pushBatch(outChunk.data(), outFill);
                outFill = 0;
            }
        }
        if (outFill > 0u) {
            ringBuffer_.pushBatch(outChunk.data(), outFill);
        }
        return;
    }

    const double step = static_cast<double>(sampleRateHz) /
                        static_cast<double>(std::max<int32_t>(8000, targetSampleRateHz_));
    const auto countSigned = static_cast<std::ptrdiff_t>(count);

    while (resamplePos_ < static_cast<double>(count)) {
        const auto idx0 = static_cast<std::ptrdiff_t>(std::floor(resamplePos_));
        const auto idx1 = idx0 + 1;
        if (idx1 >= countSigned) {
            break;
        }
        const float frac = static_cast<float>(resamplePos_ - static_cast<double>(idx0));
        const float s0 = (idx0 < 0 && hasPrevInputSample_)
                             ? prevInputSample_
                             : int16ToFloat(samples[static_cast<std::size_t>(std::max<std::ptrdiff_t>(0, idx0))]);
        const float s1 = int16ToFloat(samples[static_cast<std::size_t>(idx1)]);
        outChunk[outFill++] = s0 + (s1 - s0) * frac;

        if (outFill == outChunk.size()) {
            ringBuffer_.pushBatch(outChunk.data(), outFill);
            outFill = 0;
        }
        resamplePos_ += step;
    }

    if (outFill > 0u) {
        ringBuffer_.pushBatch(outChunk.data(), outFill);
    }

    prevInputSample_ = int16ToFloat(samples[count - 1u]);
    hasPrevInputSample_ = true;
    resamplePos_ -= static_cast<double>(count);
}

void LiveBeatPredictor::update(double currentTimeSec,
                               BeatEvent* outNewBeats,
                               std::size_t maxNewBeats,
                               std::size_t& outCount) noexcept {
    std::size_t unusedObstacles = 0;
    update(currentTimeSec, outNewBeats, maxNewBeats, outCount, nullptr, 0u, unusedObstacles);
}

void LiveBeatPredictor::update(double currentTimeSec,
                               BeatEvent* outNewBeats,
                               std::size_t maxNewBeats,
                               std::size_t& outBeatCount,
                               ObstacleEvent* outNewObstacles,
                               std::size_t maxNewObstacles,
                               std::size_t& outObstacleCount) noexcept {
    outBeatCount = 0u;
    outObstacleCount = 0u;

    if (!initialized_) {
        init(44100);
    }

    if (consumerResetFlag_.exchange(false, std::memory_order_acq_rel)) {
        std::array<float, 512> drainBuf{};
        while (ringBuffer_.popBatch(drainBuf.data(), drainBuf.size()) > 0u) {
        }
        resetConsumerState();
    }

    bool processedAnyPcm = false;
    std::array<float, 512> popBuf{};
    while (true) {
        const std::size_t needed = FFTConstants::kHopSize - hopFill_;
        const std::size_t got = ringBuffer_.popBatch(popBuf.data(), needed);
        if (got == 0u) {
            break;
        }
        processedAnyPcm = true;
        std::memcpy(pcmWindow_.data() + FFTConstants::kHopSize + hopFill_,
                    popBuf.data(),
                    got * sizeof(float));
        hopFill_ += got;

        if (hopFill_ == FFTConstants::kHopSize) {
            processSingleFftFrame(currentTimeSec);
            std::memmove(pcmWindow_.data(),
                         pcmWindow_.data() + FFTConstants::kHopSize,
                         FFTConstants::kHopSize * sizeof(float));
            hopFill_ = 0u;
        }
    }

    if (processedAnyPcm) {
        lastPcmProcessedSec_ = currentTimeSec;
    }

    const LiveCaptureMode mode = captureMode_.load(std::memory_order_acquire);
    if (mode == LiveCaptureMode::TapBpmFallback &&
        (!processedAnyPcm && (currentTimeSec - lastPcmProcessedSec_) > 0.25)) {
        synthesizeFallbackSpectrum(currentTimeSec);
    }

    if (mode == LiveCaptureMode::Inactive) {
        return;
    }

    if (mode == LiveCaptureMode::MediaProjectionActive && !bpmLocked_) {
        return;
    }

    emitPredictiveEvents(currentTimeSec,
                         outNewBeats,
                         maxNewBeats,
                         outBeatCount,
                         outNewObstacles,
                         maxNewObstacles,
                         outObstacleCount);
}

void LiveBeatPredictor::processSingleFftFrame(double currentTimeSec) noexcept {
    fft_.processFrameWithMagnitudes(pcmWindow_.data(), latestSpectrum_, currMags_.data());

    const float binSpacingHz =
        static_cast<float>(targetSampleRateHz_) / static_cast<float>(FFTConstants::kWindowSize);
    const std::size_t bassBinMin = std::max<std::size_t>(
        1u, static_cast<std::size_t>(std::floor(20.0f / binSpacingHz)));
    const std::size_t bassBinMax = std::min<std::size_t>(
        FFTConstants::kNumBins - 1u, static_cast<std::size_t>(std::ceil(250.0f / binSpacingHz)));
    const std::size_t fullBinMax = std::min<std::size_t>(
        FFTConstants::kNumBins - 1u, static_cast<std::size_t>(std::ceil(12000.0f / binSpacingHz)));

    float bFlux = 0.0f;
    float fFlux = 0.0f;
    for (std::size_t k = 1u; k <= fullBinMax; ++k) {
        const float diff = currMags_[k] - prevMags_[k];
        if (diff > 0.0f) {
            fFlux += diff;
            if (k >= bassBinMin && k <= bassBinMax) {
                bFlux += diff;
            }
        }
    }
    prevMags_ = currMags_;

    bassFluxRing_[fluxWriteIdx_] = bFlux;
    fullFluxRing_[fluxWriteIdx_] = fFlux;
    fluxWriteIdx_ = (fluxWriteIdx_ + 1u) % kFluxHistorySize;
    if (fluxCount_ < kFluxHistorySize) {
        ++fluxCount_;
    }

    // Update smoothed energy and bass pulse indicators
    const float rawRms = latestSpectrum_.rmsEnergy;
    const float rawBass = latestSpectrum_.subBass + latestSpectrum_.bass;
    rmsPeakEma_ = (rawRms > rmsPeakEma_)
                      ? (rmsPeakEma_ * 0.75f + rawRms * 0.25f)
                      : std::max(0.05f, rmsPeakEma_ * 0.996f);
    bassPeakEma_ = (rawBass > bassPeakEma_)
                       ? (bassPeakEma_ * 0.70f + rawBass * 0.30f)
                       : std::max(0.04f, bassPeakEma_ * 0.993f);

    const float normEnergy = std::clamp(rawRms / rmsPeakEma_, 0.0f, 1.0f);
    const float normBass = std::clamp(rawBass / bassPeakEma_, 0.0f, 1.0f);
    const float prevEnergy = liveEnergy_.load(std::memory_order_relaxed);
    const float prevBass = liveBassPulse_.load(std::memory_order_relaxed);
    liveEnergy_.store(prevEnergy * 0.80f + normEnergy * 0.20f, std::memory_order_release);
    liveBassPulse_.store(prevBass * 0.65f + normBass * 0.35f, std::memory_order_release);

    centroidEma_ = centroidEma_ * 0.90 + static_cast<double>(latestSpectrum_.spectralCentroidHz) * 0.10;

    ++framesSinceTempoEst_;
    // ~1.5s minimum history (130 frames), re-estimate every ~0.5s (43 frames)
    if (fluxCount_ >= 130u && framesSinceTempoEst_ >= 43u) {
        framesSinceTempoEst_ = 0u;
        estimateTempoAndPhase(currentTimeSec);
    }
}

void LiveBeatPredictor::estimateTempoAndPhase(double currentTimeSec) noexcept {
    const std::size_t n = fluxCount_;
    if (n < 64u) {
        return;
    }

    std::array<float, kFluxHistorySize> linearBass{};
    std::array<float, kFluxHistorySize> linearFull{};
    const std::size_t startIdx = (fluxCount_ < kFluxHistorySize) ? 0u : fluxWriteIdx_;

    double sumBass = 0.0;
    double sumFull = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t ringIdx = (startIdx + i) % kFluxHistorySize;
        linearBass[i] = bassFluxRing_[ringIdx];
        linearFull[i] = fullFluxRing_[ringIdx];
        sumBass += static_cast<double>(linearBass[i]);
        sumFull += static_cast<double>(linearFull[i]);
    }

    const auto& driver = (sumBass > sumFull * 0.10) ? linearBass : linearFull;

    std::array<float, kFluxHistorySize> smooth{};
    double energySum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const float l = (i > 0u) ? driver[i - 1u] : driver[i];
        const float c = driver[i];
        const float r = (i + 1u < n) ? driver[i + 1u] : driver[i];
        smooth[i] = 0.25f * l + 0.50f * c + 0.25f * r;
        energySum += static_cast<double>(smooth[i]) * static_cast<double>(smooth[i]);
    }
    if (energySum <= 1e-9) {
        return;
    }

    const double framesPerSec =
        static_cast<double>(targetSampleRateHz_) / static_cast<double>(FFTConstants::kHopSize);
    const double framePeriodSec = 1.0 / framesPerSec;

    const std::size_t maxSingleLag = static_cast<std::size_t>(
        std::ceil((60.0 * framesPerSec) / static_cast<double>(kMinBpm)));
    const std::size_t maxLag = std::min<std::size_t>(n - 2u, maxSingleLag * 4u + 4u);

    std::array<double, kFluxHistorySize> acf{};
    for (std::size_t lag = 1u; lag <= maxLag; ++lag) {
        double sum = 0.0;
        const std::size_t count = n - lag;
        for (std::size_t t = 0; t < count; ++t) {
            sum += static_cast<double>(smooth[t]) * static_cast<double>(smooth[t + lag]);
        }
        acf[lag] = sum / static_cast<double>(count);
    }

    auto sampleAcf = [&](double lagFloat) noexcept -> double {
        if (lagFloat < 1.0 || lagFloat >= static_cast<double>(maxLag)) {
            return 0.0;
        }
        const auto k0 = static_cast<std::size_t>(lagFloat);
        const std::size_t k1 = std::min(k0 + 1u, maxLag);
        const double frac = lagFloat - static_cast<double>(k0);
        return acf[k0] * (1.0 - frac) + acf[k1] * frac;
    };

    const float currentBpm = lockedBpm_.load(std::memory_order_acquire);
    float bestBpm = currentBpm;
    double bestScore = -1.0;
    constexpr std::array<double, 4> kHarmonicWeights = {0.52, 0.25, 0.14, 0.09};

    for (double bpm = static_cast<double>(kMinBpm);
         bpm <= static_cast<double>(kMaxBpm) + 0.01;
         bpm += 0.25) {
        const double periodFrames = (60.0 * framesPerSec) / bpm;
        double combScore = 0.0;
        double weightSum = 0.0;
        for (std::size_t h = 0; h < kHarmonicWeights.size(); ++h) {
            const double lag = periodFrames * static_cast<double>(h + 1u);
            if (lag >= static_cast<double>(n) * 0.72 || lag >= static_cast<double>(maxLag)) {
                break;
            }
            combScore += kHarmonicWeights[h] * sampleAcf(lag);
            weightSum += kHarmonicWeights[h];
        }
        if (weightSum <= 0.0) {
            continue;
        }
        combScore /= weightSum;

        // Gentle tempo prior around 120 BPM + octave hysteresis around locked BPM
        const double octaveDist = std::log2(bpm / 120.0);
        const double tempoPrior =
            0.90 + 0.10 * std::exp(-0.5 * (octaveDist / 0.75) * (octaveDist / 0.75));
        double hysteresis = 1.0;
        if (bpmLocked_ && currentBpm > 1.0f) {
            const double relDiff = std::abs(bpm - static_cast<double>(currentBpm)) /
                                   static_cast<double>(currentBpm);
            if (relDiff < 0.06) {
                hysteresis = 1.06;
            }
        }

        const double totalScore = combScore * tempoPrior * hysteresis;
        if (totalScore > bestScore) {
            bestScore = totalScore;
            bestBpm = static_cast<float>(bpm);
        }
    }

    bestBpm = std::clamp(bestBpm, kMinBpm, kMaxBpm);
    lockedBpm_.store(bestBpm, std::memory_order_release);
    bpmLocked_ = true;

    // Cross-correlate against recent flux peaks to estimate beat phase
    const double periodSec = 60.0 / static_cast<double>(bestBpm);
    const double periodFrames = periodSec * framesPerSec;

    auto sampleFlux = [&](double idxFloat) noexcept -> double {
        if (idxFloat < 0.0 || idxFloat >= static_cast<double>(n - 1u)) {
            return 0.0;
        }
        const auto i0 = static_cast<std::size_t>(idxFloat);
        const std::size_t i1 = std::min(i0 + 1u, n - 1u);
        const double frac = idxFloat - static_cast<double>(i0);
        return static_cast<double>(smooth[i0]) * (1.0 - frac) +
               static_cast<double>(smooth[i1]) * frac;
    };

    constexpr int kPhaseSteps = 64;
    double bestPhiFrames = 0.0;
    double bestPhaseScore = -1.0;
    for (int s = 0; s < kPhaseSteps; ++s) {
        const double phiFrames =
            (static_cast<double>(s) / static_cast<double>(kPhaseSteps)) * periodFrames;
        double score = 0.0;
        for (int m = 0; m < 10; ++m) {
            const double idx = static_cast<double>(n - 1u) - phiFrames -
                               static_cast<double>(m) * periodFrames;
            if (idx < 0.0) {
                break;
            }
            score += sampleFlux(idx);
        }
        if (score > bestPhaseScore) {
            bestPhaseScore = score;
            bestPhiFrames = phiFrames;
        }
    }

    const double latestBeatSec = currentTimeSec - bestPhiFrames * framePeriodSec;
    anchorBeatTimeSec_ = latestBeatSec;

    if (!beatGridInitialized_) {
        double t = latestBeatSec;
        while (t < currentTimeSec) {
            t += periodSec;
        }
        nextBeatTimeSec_ = t;
        beatGridInitialized_ = true;
    } else {
        const auto k = static_cast<int64_t>(
            std::llround((nextBeatTimeSec_ - latestBeatSec) / periodSec));
        double aligned = latestBeatSec + static_cast<double>(k) * periodSec;
        if (aligned <= lastEmittedBeatTimeSec_ + 0.45 * periodSec) {
            aligned += periodSec;
        }
        const double diff = aligned - nextBeatTimeSec_;
        if (std::abs(diff) > 0.010) {
            nextBeatTimeSec_ += 0.5 * diff;
        }
    }
}

void LiveBeatPredictor::synthesizeFallbackSpectrum(double currentTimeSec) noexcept {
    const float bpm = std::clamp(lockedBpm_.load(std::memory_order_acquire),
                                 kManualMinBpm, kManualMaxBpm);
    const double periodSec = 60.0 / static_cast<double>(bpm);
    double rel = currentTimeSec - anchorBeatTimeSec_;
    rel = rel - std::floor(rel / periodSec) * periodSec;
    const float phase01 = static_cast<float>(rel / periodSec);
    const float pulse = std::exp(-phase01 * 5.0f);

    liveBassPulse_.store(pulse, std::memory_order_release);
    liveEnergy_.store(0.35f + 0.45f * pulse, std::memory_order_release);

    latestSpectrum_.subBass = 0.70f * pulse;
    latestSpectrum_.bass = 0.85f * pulse;
    latestSpectrum_.mid = 0.35f + 0.25f * pulse;
    latestSpectrum_.high = 0.20f + 0.20f * pulse;
    latestSpectrum_.rmsEnergy = 0.25f + 0.45f * pulse;
    latestSpectrum_.spectralCentroidHz = 450.0f + 700.0f * pulse;

    for (std::size_t b = 0; b < FFTConstants::kNumBands; ++b) {
        const float bandNorm = static_cast<float>(b) / static_cast<float>(FFTConstants::kNumBands - 1u);
        const float bassWeight = std::exp(-bandNorm * 3.0f);
        latestSpectrum_.bands[b] =
            std::clamp((0.20f + 0.75f * pulse) * (0.35f + 0.65f * bassWeight), 0.0f, 1.0f);
    }
}

void LiveBeatPredictor::emitPredictiveEvents(double currentTimeSec,
                                             BeatEvent* outNewBeats,
                                             std::size_t maxNewBeats,
                                             std::size_t& outBeatCount,
                                             ObstacleEvent* outNewObstacles,
                                             std::size_t maxNewObstacles,
                                             std::size_t& outObstacleCount) noexcept {
    const float bpm = std::clamp(lockedBpm_.load(std::memory_order_acquire),
                                 kManualMinBpm, kManualMaxBpm);
    const double periodSec = 60.0 / static_cast<double>(bpm);
    const double horizonSec = currentTimeSec + kLookaheadSec;

    if (!beatGridInitialized_) {
        double t = anchorBeatTimeSec_;
        if (t < currentTimeSec) {
            const double steps = std::ceil((currentTimeSec - t) / periodSec);
            t += steps * periodSec;
        }
        nextBeatTimeSec_ = std::max(currentTimeSec, t);
        beatGridInitialized_ = true;
    }

    // If currentTimeSec jumped forward significantly, fast-forward nextBeatTimeSec_ to >= currentTimeSec
    if (nextBeatTimeSec_ < currentTimeSec - 0.05) {
        const double steps = std::ceil((currentTimeSec - nextBeatTimeSec_) / periodSec);
        nextBeatTimeSec_ += steps * periodSec;
    }

    const RaceModeConfig modeCfg = getRaceModeConfig(raceMode_.load(std::memory_order_acquire));
    const double minObstacleSpacing =
        (modeCfg.obstacleDensity > 0.0f)
            ? std::max(0.24, 0.36 / static_cast<double>(modeCfg.obstacleDensity))
            : 999.0;

    const float energy = liveEnergy_.load(std::memory_order_acquire);
    const float bass = liveBassPulse_.load(std::memory_order_acquire);
    const LiveCaptureMode capMode = captureMode_.load(std::memory_order_acquire);

    while (nextBeatTimeSec_ <= horizonSec + 1e-6) {
        const double tBeat = nextBeatTimeSec_;
        nextBeatTimeSec_ += periodSec;

        if (tBeat < lastEmittedBeatTimeSec_ + 0.12) {
            continue;
        }

        // Skip weak off-beats in very quiet sections during live audio capture
        if (capMode == LiveCaptureMode::MediaProjectionActive &&
            energy < 0.08f && (beatEmitCounter_ % 2u) == 1u) {
            ++beatEmitCounter_;
            continue;
        }

        if (outNewBeats && outBeatCount < maxNewBeats) {
            const int32_t lane = advanceBeatLane(tBeat, latestSpectrum_.spectralCentroidHz);

            BeatStrength strength = BeatStrength::Normal;
            if (energy > 0.78f && bass > 0.65f) {
                strength = BeatStrength::Drop;
            } else if (bass > 0.45f) {
                strength = BeatStrength::Strong;
            }

            const BeatEvent ev{tBeat, lane, strength, std::clamp(energy, 0.15f, 1.0f)};
            outNewBeats[outBeatCount++] = ev;

            recentBeats_[recentBeatWriteIdx_] = ev;
            recentBeatWriteIdx_ = (recentBeatWriteIdx_ + 1u) % kRecentBeatHistory;
            if (recentBeatCount_ < kRecentBeatHistory) {
                ++recentBeatCount_;
            }

            lastEmittedBeatTimeSec_ = tBeat;
            ++beatEmitCounter_;

            // High-energy half-beat subdivision on drops
            if (energy > 0.75f && periodSec >= 0.42 &&
                modeCfg.id != RaceModeId::Zen &&
                outBeatCount < maxNewBeats &&
                (tBeat + 0.5 * periodSec) <= horizonSec) {
                const double tSub = tBeat + 0.5 * periodSec;
                const int32_t subLane = advanceBeatLane(tSub, latestSpectrum_.spectralCentroidHz);
                const BeatEvent subEv{tSub, subLane, BeatStrength::Normal, energy};
                outNewBeats[outBeatCount++] = subEv;

                recentBeats_[recentBeatWriteIdx_] = subEv;
                recentBeatWriteIdx_ = (recentBeatWriteIdx_ + 1u) % kRecentBeatHistory;
                if (recentBeatCount_ < kRecentBeatHistory) {
                    ++recentBeatCount_;
                }
                lastEmittedBeatTimeSec_ = tSub;
                ++beatEmitCounter_;
            }

            // Emit safe-lane ObstacleEvent if RaceMode permits
            if (modeCfg.obstacleDensity > 0.0f &&
                tBeat >= 1.5 &&
                (tBeat - lastObstacleTimeSec_) >= minObstacleSpacing &&
                outNewObstacles != nullptr &&
                outObstacleCount < maxNewObstacles) {
                int32_t obsLane = -1;
                if (tryPickSafeObstacleLane(tBeat, obsLane)) {
                    const ObstacleEvent obs{tBeat, obsLane};
                    outNewObstacles[outObstacleCount++] = obs;

                    recentObstacles_[recentObstacleWriteIdx_] = obs;
                    recentObstacleWriteIdx_ = (recentObstacleWriteIdx_ + 1u) % kRecentObstacleHistory;
                    if (recentObstacleCount_ < kRecentObstacleHistory) {
                        ++recentObstacleCount_;
                    }
                    lastObstacleTimeSec_ = tBeat;
                    ++obstacleEmitCounter_;
                }
            }
        } else {
            break;
        }
    }
}

int32_t LiveBeatPredictor::advanceBeatLane(double beatTimeSec, float centroidHz) noexcept {
    if (beatEmitCounter_ == 0u) {
        currentLane_ = 1;
        --runRemaining_;
        return currentLane_;
    }

    if (runRemaining_ <= 0) {
        if (static_cast<double>(centroidHz) > centroidEma_ * 1.03) {
            runDirection_ = +1;
        } else if (static_cast<double>(centroidHz) < centroidEma_ * 0.97) {
            runDirection_ = -1;
        }
        runRemaining_ = 3 + static_cast<int32_t>(beatEmitCounter_ % 4u);  // 3..6 orbs
    }

    if (currentLane_ == 0 && runDirection_ < 0) {
        runDirection_ = +1;
    } else if (currentLane_ == 2 && runDirection_ > 0) {
        runDirection_ = -1;
    }

    int32_t nextLane = std::clamp(currentLane_ + runDirection_, 0, 2);
    if ((beatTimeSec - lastEmittedBeatTimeSec_) < 0.280) {
        nextLane = std::clamp(nextLane, currentLane_ - 1, currentLane_ + 1);
    }

    currentLane_ = nextLane;
    --runRemaining_;
    return currentLane_;
}

bool LiveBeatPredictor::tryPickSafeObstacleLane(double beatTimeSec, int32_t& outLane) const noexcept {
    uint32_t orbMask = 0u;
    for (std::size_t i = 0; i < recentBeatCount_; ++i) {
        const BeatEvent& b = recentBeats_[i];
        if (std::abs(b.timeSec - beatTimeSec) <= 0.14) {
            orbMask |= (1u << static_cast<uint32_t>(std::clamp(b.lane, 0, 2)));
        }
    }

    uint32_t windowBlockedMask = 0u;
    for (std::size_t i = 0; i < recentObstacleCount_; ++i) {
        const ObstacleEvent& obs = recentObstacles_[i];
        if (std::abs(obs.timeSec - beatTimeSec) <= kSafeLaneWindowSec + 1e-6) {
            windowBlockedMask |= (1u << static_cast<uint32_t>(std::clamp(obs.lane, 0, 2)));
        }
    }

    const int32_t startOffset = static_cast<int32_t>(obstacleEmitCounter_ % 3u);
    for (int32_t k = 0; k < 3; ++k) {
        const int32_t lane = (startOffset + k) % 3;
        const uint32_t laneBit = 1u << static_cast<uint32_t>(lane);
        if ((orbMask & laneBit) != 0u) {
            continue;
        }
        if (((windowBlockedMask | laneBit) & 0x7u) == 0x7u) {
            continue;  // Would violate Unblockable Highway Invariant
        }
        outLane = lane;
        return true;
    }
    return false;
}

void LiveBeatPredictor::registerTapBpm(double tapTimeSec) noexcept {
    if (tapCount_ > 0u) {
        const double prevTap = tapTimes_[(tapCount_ - 1u) % kMaxTapHistory];
        if ((tapTimeSec - prevTap) > 2.5 || tapTimeSec < prevTap) {
            tapCount_ = 0u;
        }
    }

    tapTimes_[tapCount_ % kMaxTapHistory] = tapTimeSec;
    ++tapCount_;

    const std::size_t validTaps = std::min(tapCount_, kMaxTapHistory);
    if (validTaps >= 2u) {
        std::array<double, kMaxTapHistory - 1u> intervals{};
        std::size_t intervalCount = 0u;
        const std::size_t oldest = (tapCount_ > kMaxTapHistory) ? (tapCount_ - kMaxTapHistory) : 0u;
        for (std::size_t i = 1u; i < validTaps; ++i) {
            const double tPrev = tapTimes_[(oldest + i - 1u) % kMaxTapHistory];
            const double tCurr = tapTimes_[(oldest + i) % kMaxTapHistory];
            const double dt = tCurr - tPrev;
            if (dt > 0.25 && dt <= 2.5) {
                intervals[intervalCount++] = dt;
            }
        }
        if (intervalCount > 0u) {
            for (std::size_t i = 1u; i < intervalCount; ++i) {
                const double key = intervals[i];
                std::size_t j = i;
                while (j > 0u && intervals[j - 1u] > key) {
                    intervals[j] = intervals[j - 1u];
                    --j;
                }
                intervals[j] = key;
            }
            const double medianDt = intervals[intervalCount / 2u];
            const float bpm = std::clamp(static_cast<float>(60.0 / medianDt),
                                         kManualMinBpm,
                                         kManualMaxBpm);
            lockedBpm_.store(bpm, std::memory_order_release);
            bpmLocked_ = true;
        }
    }

    // Align predictive grid phase directly to tapTimeSec
    const float bpm = std::clamp(lockedBpm_.load(std::memory_order_acquire),
                                 kManualMinBpm,
                                 kManualMaxBpm);
    const double periodSec = 60.0 / static_cast<double>(bpm);
    anchorBeatTimeSec_ = tapTimeSec;

    double alignedNext = tapTimeSec;
    while (alignedNext <= lastEmittedBeatTimeSec_ + 0.45 * periodSec) {
        alignedNext += periodSec;
    }
    nextBeatTimeSec_ = alignedNext;
    beatGridInitialized_ = true;
}

void LiveBeatPredictor::setManualBpm(float bpm) noexcept {
    const float clamped = std::clamp(bpm, kManualMinBpm, kManualMaxBpm);
    lockedBpm_.store(clamped, std::memory_order_release);
    bpmLocked_ = true;
}

float LiveBeatPredictor::lockedBpm() const noexcept {
    return lockedBpm_.load(std::memory_order_acquire);
}

float LiveBeatPredictor::liveEnergy01() const noexcept {
    return liveEnergy_.load(std::memory_order_acquire);
}

float LiveBeatPredictor::liveBassPulse01() const noexcept {
    return liveBassPulse_.load(std::memory_order_acquire);
}

LiveCaptureMode LiveBeatPredictor::captureMode() const noexcept {
    return captureMode_.load(std::memory_order_acquire);
}

const SpectrumFrame& LiveBeatPredictor::latestSpectrum() const noexcept {
    return latestSpectrum_;
}

}  // namespace neon
