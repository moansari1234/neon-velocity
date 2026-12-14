#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "audio/AudioDecoder.hpp"
#include "audio/AudioEngine.hpp"
#include "audio/BeatMap.hpp"
#include "audio/FFTProcessor.hpp"
#include "audio/OfflineBeatAnalyzer.hpp"
#include "audio/SynthTrackGenerator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

using Catch::Approx;

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

std::vector<float> synthesizeClickTrack(double bpm,
                                        double durationSec,
                                        double firstBeatOffsetSec,
                                        double clickFreqHz,
                                        int32_t sampleRateHz) {
    const std::size_t totalSamples = static_cast<std::size_t>(std::llround(durationSec * sampleRateHz));
    std::vector<float> mono(totalSamples, 0.0f);
    const double periodSec = 60.0 / bpm;
    const double clickLenSec = 0.015;  // 15 ms crisp click

    for (double tBeat = firstBeatOffsetSec; tBeat < durationSec - 0.05; tBeat += periodSec) {
        const auto startIdx = static_cast<std::size_t>(std::llround(tBeat * sampleRateHz));
        const auto clickSamples = static_cast<std::size_t>(std::llround(clickLenSec * sampleRateHz));
        for (std::size_t k = 0; k < clickSamples && (startIdx + k) < totalSamples; ++k) {
            const double tLocal = static_cast<double>(k) / static_cast<double>(sampleRateHz);
            const double env = std::exp(-tLocal / 0.004);
            mono[startIdx + k] = static_cast<float>(0.90 * env * std::sin(kTwoPi * clickFreqHz * tLocal));
        }
    }
    return mono;
}

std::vector<uint8_t> buildTestWavBytes(const std::vector<float>& stereoInterleaved,
                                       int32_t sampleRateHz) {
    const uint32_t dataBytes = static_cast<uint32_t>(stereoInterleaved.size() * sizeof(float));
    std::vector<uint8_t> bytes(44u + dataBytes, 0u);
    auto write16 = [&](std::size_t off, uint16_t v) {
        bytes[off] = static_cast<uint8_t>(v & 0xFFu);
        bytes[off + 1u] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    };
    auto write32 = [&](std::size_t off, uint32_t v) {
        bytes[off] = static_cast<uint8_t>(v & 0xFFu);
        bytes[off + 1u] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        bytes[off + 2u] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        bytes[off + 3u] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };
    std::memcpy(bytes.data(), "RIFF", 4);
    write32(4, 36u + dataBytes);
    std::memcpy(bytes.data() + 8, "WAVE", 4);
    std::memcpy(bytes.data() + 12, "fmt ", 4);
    write32(16, 16u);
    write16(20, 3u);  // IEEE_FLOAT
    write16(22, 2u);  // Stereo
    write32(24, static_cast<uint32_t>(sampleRateHz));
    write32(28, static_cast<uint32_t>(sampleRateHz) * 8u);
    write16(32, 8u);
    write16(34, 32u);
    std::memcpy(bytes.data() + 36, "data", 4);
    write32(40, dataBytes);
    std::memcpy(bytes.data() + 44, stereoInterleaved.data(), dataBytes);
    return bytes;
}

struct ScopedTempDir {
    std::filesystem::path path;
    explicit ScopedTempDir(const std::string& suffix) {
        std::error_code ec;
        path = std::filesystem::temp_directory_path(ec) / ("neon_velocity_" + suffix);
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path, ec);
    }
    ~ScopedTempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

}  // namespace

TEST_CASE("OfflineBeatAnalyzer detects synthetic 120 BPM click track within +-1.5 BPM and +-20 ms",
          "[phase2][audio][sync]") {
    constexpr int32_t kSampleRate = 44100;
    constexpr double kTargetBpm = 120.0;
    constexpr double kDurationSec = 16.0;
    constexpr double kPeriodSec = 0.500;

    // Test classic 1000 Hz metronome click and 85 Hz bass click across multiple phase offsets
    struct ClickCase {
        double freqHz;
        double firstBeatSec;
    };
    for (const ClickCase& tc : {ClickCase{85.0, 0.500}, ClickCase{1000.0, 0.500}, ClickCase{1000.0, 0.137}}) {
        const std::vector<float> mono =
            synthesizeClickTrack(kTargetBpm, kDurationSec, tc.firstBeatSec, tc.freqHz, kSampleRate);

        neon::TrackMetadata meta;
        meta.idHash = "click_120";
        meta.title = "120 BPM Click";
        meta.bpm = 90.0f;  // Deliberately distinct from 120 so analyzer must detect 120 BPM itself

        neon::OfflineBeatAnalyzer analyzer;
        const neon::BeatMap map = analyzer.analyzeMonoPcm(
            mono.data(), mono.size(), meta, neon::RaceModeId::Standard);

        INFO("Click frequency: " << tc.freqHz << " Hz, offset: " << tc.firstBeatSec
                                 << "s, detected BPM: " << map.metadata.bpm);
        REQUIRE(std::abs(map.metadata.bpm - static_cast<float>(kTargetBpm)) <= 1.5f);

        // Verify every synthesized beat is matched within +-20 ms
        std::size_t expectedBeatCount = 0;
        double maxAbsErrorMs = 0.0;
        for (double expectedT = tc.firstBeatSec; expectedT < kDurationSec - 0.05; expectedT += kPeriodSec) {
            ++expectedBeatCount;
            double bestErrSec = std::numeric_limits<double>::max();
            for (const auto& ev : map.beats) {
                bestErrSec = std::min(bestErrSec, std::abs(ev.timeSec - expectedT));
            }
            const double errMs = bestErrSec * 1000.0;
            maxAbsErrorMs = std::max(maxAbsErrorMs, errMs);
            INFO("Expected beat at " << expectedT << "s, closest error " << errMs << " ms");
            REQUIRE(errMs <= 20.0);
        }

        // No spurious extra beats should be injected in silence gaps
        REQUIRE(map.beats.size() == expectedBeatCount);
        REQUIRE(maxAbsErrorMs <= 20.0);

        // Also enforce lane jump rule (< 280 ms -> <= 1 lane)
        for (std::size_t i = 1; i < map.beats.size(); ++i) {
            if ((map.beats[i].timeSec - map.beats[i - 1u].timeSec) < 0.280) {
                REQUIRE(std::abs(map.beats[i].lane - map.beats[i - 1u].lane) <= 1);
            }
        }
        REQUIRE(map.validateSafeLanes(0.30));
    }
}

TEST_CASE("BeatMap::validateSafeLanes detects 3-lane walls inside 300 ms window",
          "[phase2][audio][invariant]") {
    neon::BeatMap badMap;
    badMap.obstacles = {
        {2.00, 0},
        {2.14, 1},
        {2.29, 2},  // 0.29s span covers lanes {0, 1, 2}
    };
    REQUIRE_FALSE(badMap.validateSafeLanes(0.30));

    neon::BeatMap goodMap;
    goodMap.obstacles = {
        {2.00, 0},
        {2.14, 1},
        {2.35, 2},  // 2.35 - 2.00 = 0.35s > 0.30s -> never all 3 blocked simultaneously
    };
    REQUIRE(goodMap.validateSafeLanes(0.30));
}

TEST_CASE("Unblockable Highway invariant holds across all 5 generated synthwave tracks",
          "[phase2][audio][synth][invariant]") {
    neon::SynthTrackGenerator synth;
    neon::OfflineBeatAnalyzer analyzer;

    constexpr neon::RaceModeId kModes[] = {
        neon::RaceModeId::Standard,
        neon::RaceModeId::Hardcore,
        neon::RaceModeId::Zen,
        neon::RaceModeId::Cinematic,
    };

    for (std::size_t i = 0; i < neon::SynthTrackGenerator::kTrackCount; ++i) {
        const neon::SynthTrackId id = neon::SynthTrackGenerator::trackIdFromIndex(i);
        const neon::SynthTrackDescriptor desc = synth.getDescriptor(id);

        std::vector<float> stereo;
        REQUIRE(synth.synthesizeTrackToPcm(id, stereo, 44100));
        REQUIRE(stereo.size() >= static_cast<std::size_t>(desc.durationSec * 44100.0 * 1.99));

        const std::size_t frames = stereo.size() / 2u;
        std::vector<float> mono(frames, 0.0f);
        for (std::size_t f = 0; f < frames; ++f) {
            mono[f] = 0.5f * (stereo[f * 2u] + stereo[f * 2u + 1u]);
            REQUIRE(std::isfinite(mono[f]));
        }

        neon::TrackMetadata meta;
        meta.idHash = desc.idHash;
        meta.title = desc.title;
        meta.artist = "Neon Velocity Synth";
        meta.bpm = desc.bpm;
        meta.durationSec = desc.durationSec;
        meta.isBuiltIn = true;

        for (neon::RaceModeId mode : kModes) {
            const neon::BeatMap map =
                analyzer.analyzeMonoPcm(mono.data(), mono.size(), meta, mode);

            INFO("Track: " << desc.title << " (" << desc.bpm << " BPM), mode: "
                           << neon::getRaceModeConfig(mode).name
                           << ", detected BPM: " << map.metadata.bpm
                           << ", beats: " << map.beats.size()
                           << ", obstacles: " << map.obstacles.size());

            REQUIRE_FALSE(map.beats.empty());
            REQUIRE_FALSE(map.energyCurve.empty());
            REQUIRE_FALSE(map.sections.empty());

            // Non-negotiable 300 ms Unblockable Highway Invariant
            REQUIRE(map.validateSafeLanes(0.30));

            if (mode == neon::RaceModeId::Zen || mode == neon::RaceModeId::Cinematic) {
                REQUIRE(map.obstacles.empty());
            } else {
                REQUIRE_FALSE(map.obstacles.empty());
            }

            // Verify detected BPM stays close to synthesized tempo
            REQUIRE(std::abs(map.metadata.bpm - desc.bpm) <= 3.0f);
        }
    }
}

TEST_CASE("SynthTrackGenerator WAV cache, AudioDecoder resampling, and BeatMap JSON cache round-trip",
          "[phase2][audio][cache]") {
    ScopedTempDir tmp("phase2_cache");
    const std::string cacheDir = tmp.path.string();

    neon::SynthTrackGenerator synth;
    std::string wavPath;
    REQUIRE(synth.ensureCachedWav(neon::SynthTrackId::NeonHorizon, cacheDir, wavPath));
    REQUIRE(std::filesystem::exists(wavPath));

    // Verify deterministic cache hit returns exact same path
    std::string wavPathSecond;
    REQUIRE(synth.ensureCachedWav(neon::SynthTrackId::NeonHorizon, cacheDir, wavPathSecond));
    REQUIRE(wavPathSecond == wavPath);

    // Decode cached WAV back to 44.1 kHz float PCM
    neon::AudioDecoder decoder;
    neon::DecodedAudio decoded;
    REQUIRE(decoder.decodeFile(wavPath, decoded));
    REQUIRE(decoded.sampleRateHz == 44100);
    REQUIRE(decoded.durationSec == Approx(135.0).margin(0.05));
    REQUIRE(decoded.stereoInterleaved.size() == decoded.monoSamples.size() * 2u);

    // Test 48 kHz -> 44.1 kHz WAV resampling via decodeMemory
    std::vector<float> test48k(48000u * 2u, 0.0f);
    for (std::size_t i = 0; i < 48000u; ++i) {
        const float s = 0.5f * std::sin(static_cast<float>(kTwoPi * 440.0 * i / 48000.0));
        test48k[i * 2u] = s;
        test48k[i * 2u + 1u] = s;
    }
    const std::vector<uint8_t> wav48k = buildTestWavBytes(test48k, 48000);
    neon::DecodedAudio resampled;
    REQUIRE(decoder.decodeMemory(wav48k.data(), wav48k.size(), "wav", resampled));
    REQUIRE(resampled.sampleRateHz == 44100);
    REQUIRE(resampled.durationSec == Approx(1.0).margin(0.01));
    REQUIRE(resampled.monoSamples.size() == 44100u);

    // Test BeatMap JSON caching round-trip
    neon::OfflineBeatAnalyzer analyzer;
    neon::TrackMetadata meta;
    meta.idHash = "test_neon_horizon";
    meta.title = "Neon Horizon";
    meta.bpm = 108.0f;
    meta.durationSec = resampled.durationSec;
    meta.isBuiltIn = true;

    const neon::BeatMap computed = analyzer.analyzeOrLoadCached(
        decoded.monoSamples.data(),
        std::min<std::size_t>(decoded.monoSamples.size(), 44100u * 12u),
        meta,
        neon::RaceModeId::Standard,
        cacheDir);
    REQUIRE_FALSE(computed.beats.empty());

    const std::string key =
        neon::OfflineBeatAnalyzer::computeCacheKey(meta.idHash, neon::RaceModeId::Standard);
    const std::filesystem::path cachedJson =
        std::filesystem::path(cacheDir) / "beatmaps" / (key + ".json");
    REQUIRE(std::filesystem::exists(cachedJson));

    neon::BeatMap loaded;
    REQUIRE(neon::OfflineBeatAnalyzer::loadBeatMapJson(cachedJson.string(), loaded));
    REQUIRE(loaded.beats.size() == computed.beats.size());
    REQUIRE(loaded.obstacles.size() == computed.obstacles.size());
    REQUIRE(loaded.metadata.bpm == Approx(computed.metadata.bpm));
    REQUIRE(loaded.validateSafeLanes(0.30));
}

TEST_CASE("FFTProcessor resolves frequency bands and 32-band equalizer accurately",
          "[phase2][audio][fft]") {
    neon::FFTProcessor fft;
    fft.init(44100);
    REQUIRE(fft.isInitialized());

    std::array<float, neon::FFTConstants::kWindowSize> win{};
    for (std::size_t i = 0; i < win.size(); ++i) {
        win[i] = std::sin(static_cast<float>(kTwoPi * 60.0 * i / 44100.0));
    }
    neon::SpectrumFrame lowFrame{};
    fft.processFrame(win.data(), lowFrame);
    REQUIRE(lowFrame.subBass > 0.5f);
    REQUIRE(lowFrame.subBass > lowFrame.high * 4.0f);
    REQUIRE(lowFrame.spectralCentroidHz < 160.0f);
    REQUIRE(lowFrame.bands[5] > 0.4f);   // 57-70 Hz band
    REQUIRE(lowFrame.bands[5] > lowFrame.bands[25]);

    for (std::size_t i = 0; i < win.size(); ++i) {
        win[i] = std::sin(static_cast<float>(kTwoPi * 4000.0 * i / 44100.0));
    }
    neon::SpectrumFrame highFrame{};
    fft.processFrame(win.data(), highFrame);
    REQUIRE(highFrame.high > 0.5f);
    REQUIRE(highFrame.high > highFrame.subBass * 4.0f);
    REQUIRE(highFrame.spectralCentroidHz == Approx(4000.0f).margin(80.0f));
    REQUIRE(highFrame.bands[25] > 0.5f);  // 3716-4578 Hz band
    REQUIRE(highFrame.bands[25] > highFrame.bands[5]);
}

TEST_CASE("AudioEngine clock, seek, pause, and zero-alloc SFX mixer",
          "[phase2][audio][engine]") {
    neon::AudioEngine engine;
    std::vector<float> track(44100u * 4u * 2u, 0.25f);  // 4 seconds stereo
    REQUIRE(engine.loadTrackPcm(track.data(), 44100u * 4u, 44100));
    REQUIRE(engine.getTrackDurationSec() == Approx(4.0));
    REQUIRE(engine.getPlaybackTimeSec() == Approx(0.0));

    engine.seekSec(1.5);
    REQUIRE(engine.getPlaybackTimeSec() == Approx(1.5));

    engine.play();
    REQUIRE(engine.isPlaying());

    std::vector<float> outMix(2048u * 2u, 0.0f);
    engine.renderMixFrames(outMix.data(), 2048);
    REQUIRE(engine.getPlaybackTimeSec() == Approx(1.5 + 2048.0 / 44100.0).margin(0.001));

    // Verify SFX triggers mix cleanly even while paused
    engine.pause();
    REQUIRE_FALSE(engine.isPlaying());
    engine.triggerSfx(neon::SfxType::LaneSwitch);
    engine.triggerSfx(neon::SfxType::OrbPerfect);
    engine.triggerSfx(neon::SfxType::Crash);
    engine.renderMixFrames(outMix.data(), 1024);

    float maxAbs = 0.0f;
    for (std::size_t i = 0; i < 1024u * 2u; ++i) {
        REQUIRE(std::isfinite(outMix[i]));
        maxAbs = std::max(maxAbs, std::abs(outMix[i]));
    }
    REQUIRE(maxAbs > 0.05f);
    REQUIRE(maxAbs <= 1.0f);

    // Pop live tap samples from SPSC ring buffer
    std::array<float, 2048> tapped{};
    const std::size_t popped = engine.popLiveMonoSamples(tapped.data(), tapped.size());
    REQUIRE(popped > 0u);
}
