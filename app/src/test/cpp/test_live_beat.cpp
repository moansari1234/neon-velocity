#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "audio/BeatMap.hpp"
#include "audio/LiveBeatPredictor.hpp"
#include "core/SpscRingBuffer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <thread>
#include <vector>

using Catch::Approx;

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

std::vector<int16_t> synthesizeBassPulseInt16(double bpm,
                                              double durationSec,
                                              int32_t sampleRateHz) {
    const std::size_t totalSamples =
        static_cast<std::size_t>(std::llround(durationSec * static_cast<double>(sampleRateHz)));
    std::vector<int16_t> pcm(totalSamples, 0);
    const double periodSec = 60.0 / bpm;

    for (double tBeat = 0.0; tBeat < durationSec; tBeat += periodSec) {
        const auto startIdx =
            static_cast<std::size_t>(std::llround(tBeat * static_cast<double>(sampleRateHz)));
        const std::size_t pulseLen =
            static_cast<std::size_t>(std::llround(0.085 * static_cast<double>(sampleRateHz)));
        for (std::size_t k = 0; k < pulseLen && (startIdx + k) < totalSamples; ++k) {
            const double tLocal = static_cast<double>(k) / static_cast<double>(sampleRateHz);
            const double env = std::exp(-tLocal / 0.025);
            const double freq = 110.0 - 50.0 * (tLocal / 0.085);
            const double val = 0.85 * env * std::sin(kTwoPi * freq * tLocal);
            pcm[startIdx + k] = static_cast<int16_t>(
                std::clamp(std::llround(val * 32767.0), -32768LL, 32767LL));
        }
    }
    return pcm;
}

}  // namespace

TEST_CASE("SpscRingBuffer helpers and multi-threaded 200k stress test", "[phase6][core][spsc]") {
    neon::SpscRingBuffer<uint32_t, 8> smallRing;
    REQUIRE(smallRing.capacity() == 8);
    REQUIRE(smallRing.empty());
    REQUIRE_FALSE(smallRing.full());

    for (uint32_t i = 0; i < 8; ++i) {
        REQUIRE(smallRing.push(i));
    }
    REQUIRE(smallRing.full());
    REQUIRE_FALSE(smallRing.empty());
    REQUIRE_FALSE(smallRing.push(999));

    uint32_t popped = 0;
    REQUIRE(smallRing.pop(popped));
    REQUIRE(popped == 0);
    REQUIRE_FALSE(smallRing.full());

    smallRing.clear();
    REQUIRE(smallRing.empty());

    // Multi-threaded 200,000-element sequential stress test across wrap-arounds
    constexpr uint32_t kTotalItems = 200000;
    neon::SpscRingBuffer<uint32_t, 1024> mtRing;

    std::thread producer([&]() {
        uint32_t nextVal = 0;
        std::array<uint32_t, 37> batch{};
        while (nextVal < kTotalItems) {
            const std::size_t n = std::min<std::size_t>(batch.size(), kTotalItems - nextVal);
            for (std::size_t i = 0; i < n; ++i) {
                batch[i] = nextVal + static_cast<uint32_t>(i);
            }
            const std::size_t pushed = mtRing.pushBatch(batch.data(), n);
            nextVal += static_cast<uint32_t>(pushed);
            if (pushed == 0) {
                std::this_thread::yield();
            }
        }
    });

    uint32_t expected = 0;
    std::array<uint32_t, 29> outBatch{};
    while (expected < kTotalItems) {
        const std::size_t poppedCount = mtRing.popBatch(outBatch.data(), outBatch.size());
        for (std::size_t i = 0; i < poppedCount; ++i) {
            REQUIRE(outBatch[i] == expected);
            ++expected;
        }
        if (poppedCount == 0) {
            std::this_thread::yield();
        }
    }

    producer.join();
    REQUIRE(expected == kTotalItems);
    REQUIRE(mtRing.empty());
}

TEST_CASE("LiveBeatPredictor locks 120 BPM & 128 BPM (48kHz -> 44.1kHz) with 2.2s lookahead",
          "[phase6][audio][live]") {
    struct BpmCase {
        double bpm;
        int32_t inputSampleRate;
    };

    for (const BpmCase& tc : {BpmCase{120.0, 44100}, BpmCase{128.0, 48000}}) {
        neon::LiveBeatPredictor predictor;
        predictor.init(44100);
        predictor.setCaptureMode(neon::LiveCaptureMode::MediaProjectionActive);
        predictor.setRaceMode(neon::RaceModeId::Standard);

        const double durationSec = 8.0;
        const std::vector<int16_t> pcm =
            synthesizeBassPulseInt16(tc.bpm, durationSec, tc.inputSampleRate);

        const double stepSec = 0.020;  // 50 Hz game loop
        const std::size_t chunkSamples =
            static_cast<std::size_t>(std::llround(stepSec * static_cast<double>(tc.inputSampleRate)));

        std::vector<neon::BeatEvent> allBeats;
        double maxHorizonLead = 0.0;
        double accumLowBands = 0.0;
        double accumHighBands = 0.0;

        for (std::size_t offset = 0, step = 0; offset < pcm.size(); offset += chunkSamples, ++step) {
            const std::size_t n = std::min(chunkSamples, pcm.size() - offset);
            predictor.pushLivePcm(pcm.data() + offset, n, tc.inputSampleRate);

            const double tSec = static_cast<double>(step + 1u) * stepSec;
            std::array<neon::BeatEvent, 16> newBeats{};
            std::size_t count = 0;
            predictor.update(tSec, newBeats.data(), newBeats.size(), count);

            const neon::SpectrumFrame& spec = predictor.latestSpectrum();
            for (std::size_t b = 0; b < 8; ++b) {
                accumLowBands += static_cast<double>(spec.bands[b]);
            }
            for (std::size_t b = 24; b < 32; ++b) {
                accumHighBands += static_cast<double>(spec.bands[b]);
            }

            for (std::size_t i = 0; i < count; ++i) {
                allBeats.push_back(newBeats[i]);
                maxHorizonLead = std::max(maxHorizonLead, newBeats[i].timeSec - tSec);
                REQUIRE(newBeats[i].timeSec <= tSec + neon::LiveBeatPredictor::kLookaheadSec + 1e-4);
            }
        }

        INFO("Target BPM: " << tc.bpm << " @ " << tc.inputSampleRate
                            << " Hz, locked BPM: " << predictor.lockedBpm());
        REQUIRE(std::abs(predictor.lockedBpm() - static_cast<float>(tc.bpm)) <= 2.0f);
        REQUIRE(allBeats.size() >= 8u);
        REQUIRE(maxHorizonLead >= 1.8);

        // Verify 32-band spectrum has stronger low-band energy than upper-band energy for bass pulse
        REQUIRE(accumLowBands > 0.0);
        REQUIRE(accumLowBands > accumHighBands * 4.0);
    }
}

TEST_CASE("LiveBeatPredictor enforces Unblockable Highway and lane-jump invariants",
          "[phase6][audio][invariant]") {
    for (const neon::RaceModeId mode : {neon::RaceModeId::Standard, neon::RaceModeId::Hardcore}) {
        for (const neon::LiveCaptureMode capMode :
             {neon::LiveCaptureMode::MediaProjectionActive, neon::LiveCaptureMode::TapBpmFallback}) {
            neon::LiveBeatPredictor predictor;
            predictor.init(44100);
            predictor.setRaceMode(mode);
            predictor.setCaptureMode(capMode);

            const std::vector<int16_t> pcm = synthesizeBassPulseInt16(132.0, 10.0, 44100);
            const std::size_t chunkSamples = 882;  // 20 ms

            if (capMode == neon::LiveCaptureMode::TapBpmFallback) {
                predictor.setManualBpm(148.0f);
            }

            neon::BeatMap collectedMap;
            for (std::size_t step = 0; step < 500; ++step) {
                const double tSec = static_cast<double>(step + 1u) * 0.020;
                if (capMode == neon::LiveCaptureMode::MediaProjectionActive) {
                    const std::size_t offset = step * chunkSamples;
                    if (offset < pcm.size()) {
                        predictor.pushLivePcm(
                            pcm.data() + offset,
                            std::min(chunkSamples, pcm.size() - offset),
                            44100);
                    }
                }

                std::array<neon::BeatEvent, 16> beats{};
                std::array<neon::ObstacleEvent, 16> obstacles{};
                std::size_t beatCount = 0;
                std::size_t obsCount = 0;
                predictor.update(tSec,
                                 beats.data(),
                                 beats.size(),
                                 beatCount,
                                 obstacles.data(),
                                 obstacles.size(),
                                 obsCount);

                for (std::size_t i = 0; i < beatCount; ++i) {
                    REQUIRE(beats[i].lane >= 0);
                    REQUIRE(beats[i].lane <= 2);
                    collectedMap.beats.push_back(beats[i]);
                }
                for (std::size_t i = 0; i < obsCount; ++i) {
                    REQUIRE(obstacles[i].lane >= 0);
                    REQUIRE(obstacles[i].lane <= 2);
                    collectedMap.obstacles.push_back(obstacles[i]);
                }
            }

            REQUIRE(collectedMap.beats.size() >= 10u);
            REQUIRE(collectedMap.obstacles.size() >= 4u);
            REQUIRE(collectedMap.validateSafeLanes(0.30));

            for (std::size_t i = 1; i < collectedMap.beats.size(); ++i) {
                if ((collectedMap.beats[i].timeSec - collectedMap.beats[i - 1u].timeSec) < 0.280) {
                    REQUIRE(std::abs(collectedMap.beats[i].lane -
                                     collectedMap.beats[i - 1u].lane) <= 1);
                }
            }
        }
    }
}

TEST_CASE("LiveBeatPredictor Tap-BPM lock, >2.5s gap reset, and setManualBpm fallback",
          "[phase6][audio][tap]") {
    neon::LiveBeatPredictor predictor;
    predictor.init(44100);
    predictor.setCaptureMode(neon::LiveCaptureMode::TapBpmFallback);
    predictor.setRaceMode(neon::RaceModeId::Standard);

    // 4 taps at 125 BPM (0.480s interval)
    predictor.registerTapBpm(1.000);
    predictor.registerTapBpm(1.480);
    predictor.registerTapBpm(1.960);
    predictor.registerTapBpm(2.440);
    REQUIRE(predictor.lockedBpm() == Approx(125.0f).margin(0.5f));

    // Tap gap > 2.5s resets history, then 2 taps at 100 BPM (0.600s interval)
    predictor.registerTapBpm(6.000);
    REQUIRE(predictor.lockedBpm() == Approx(125.0f).margin(0.5f));  // Single tap keeps current BPM
    predictor.registerTapBpm(6.600);
    REQUIRE(predictor.lockedBpm() == Approx(100.0f).margin(0.5f));

    // Manual BPM override & fallback spectrum synthesis
    predictor.setManualBpm(140.0f);
    REQUIRE(predictor.lockedBpm() == Approx(140.0f));

    std::array<neon::BeatEvent, 16> beats{};
    std::size_t count = 0;
    predictor.update(7.0, beats.data(), beats.size(), count);
    REQUIRE(count > 0u);
    REQUIRE(predictor.liveEnergy01() > 0.0f);
    REQUIRE(predictor.latestSpectrum().bass > 0.0f);

    // Reset clears tap/locked state cleanly
    predictor.reset();
    REQUIRE(predictor.lockedBpm() == Approx(120.0f));
    REQUIRE(predictor.liveEnergy01() == Approx(0.0f));
}
