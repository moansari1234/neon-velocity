#include "audio/OfflineBeatAnalyzer.hpp"

#include "audio/FFTProcessor.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

namespace neon {

namespace {

// Compact SHA-256 for deterministic BeatMap cache keys (HANDOFF Section 3.2)
class Sha256 {
public:
    Sha256() noexcept { reset(); }

    void reset() noexcept {
        state_ = {{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                   0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u}};
        totalBits_ = 0;
        bufLen_ = 0;
    }

    void update(const uint8_t* data, std::size_t len) noexcept {
        if (!data || len == 0) {
            return;
        }
        for (std::size_t i = 0; i < len; ++i) {
            block_[bufLen_++] = data[i];
            if (bufLen_ == 64u) {
                compress(block_.data());
                totalBits_ += 512ULL;
                bufLen_ = 0u;
            }
        }
    }

    std::string digestHex() noexcept {
        totalBits_ += static_cast<uint64_t>(bufLen_) * 8ULL;
        block_[bufLen_++] = 0x80u;
        if (bufLen_ > 56u) {
            while (bufLen_ < 64u) {
                block_[bufLen_++] = 0x00u;
            }
            compress(block_.data());
            bufLen_ = 0u;
        }
        while (bufLen_ < 56u) {
            block_[bufLen_++] = 0x00u;
        }
        for (int i = 7; i >= 0; --i) {
            block_[56u + static_cast<std::size_t>(7 - i)] =
                static_cast<uint8_t>((totalBits_ >> (i * 8)) & 0xFFu);
        }
        compress(block_.data());

        static constexpr char kHex[] = "0123456789abcdef";
        std::string out(64, '0');
        for (std::size_t i = 0; i < 8; ++i) {
            for (int b = 0; b < 4; ++b) {
                const uint8_t byte = static_cast<uint8_t>((state_[i] >> (24 - b * 8)) & 0xFFu);
                out[i * 8u + static_cast<std::size_t>(b) * 2u] = kHex[(byte >> 4) & 0xFu];
                out[i * 8u + static_cast<std::size_t>(b) * 2u + 1u] = kHex[byte & 0xFu];
            }
        }
        return out;
    }

private:
    static inline uint32_t rotr(uint32_t x, uint32_t n) noexcept {
        return (x >> n) | (x << (32u - n));
    }

    void compress(const uint8_t* block) noexcept {
        static constexpr std::array<uint32_t, 64> kK = {{
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
            0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
            0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
            0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
            0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
            0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        }};

        std::array<uint32_t, 64> w{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4u]) << 24) |
                   (static_cast<uint32_t>(block[i * 4u + 1u]) << 16) |
                   (static_cast<uint32_t>(block[i * 4u + 2u]) << 8) |
                   static_cast<uint32_t>(block[i * 4u + 3u]);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = state_[0];
        uint32_t b = state_[1];
        uint32_t c = state_[2];
        uint32_t d = state_[3];
        uint32_t e = state_[4];
        uint32_t f = state_[5];
        uint32_t g = state_[6];
        uint32_t h = state_[7];

        for (std::size_t i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = h + S1 + ch + kK[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = S0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    std::array<uint32_t, 8> state_{};
    std::array<uint8_t, 64> block_{};
    uint64_t totalBits_ = 0;
    std::size_t bufLen_ = 0;
};

const char* modeSuffix(RaceModeId mode) noexcept {
    switch (mode) {
        case RaceModeId::Standard:  return "standard";
        case RaceModeId::Zen:       return "zen";
        case RaceModeId::Hardcore:  return "hardcore";
        case RaceModeId::Cinematic: return "cinematic";
    }
    return "standard";
}

std::string sanitizeFilenameToken(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            out.push_back(ch);
        } else {
            out.push_back('_');
        }
    }
    if (out.empty()) {
        out = "track";
    }
    return out;
}

std::vector<float> computeAdaptiveThresholds(const std::vector<float>& flux,
                                             float lambda,
                                             int32_t halfWindowFrames) {
    const std::size_t n = flux.size();
    std::vector<float> thresholds(n, 0.0f);
    if (n == 0) {
        return thresholds;
    }

    float maxFlux = 0.0f;
    for (float v : flux) {
        maxFlux = std::max(maxFlux, v);
    }
    const float noiseFloor = std::max(1e-5f, maxFlux * 0.025f);

    std::vector<float> scratch;
    scratch.reserve(static_cast<std::size_t>(halfWindowFrames * 2 + 1));

    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t start =
            (i > static_cast<std::size_t>(halfWindowFrames))
                ? (i - static_cast<std::size_t>(halfWindowFrames))
                : 0u;
        const std::size_t end =
            std::min(n - 1u, i + static_cast<std::size_t>(halfWindowFrames));

        scratch.clear();
        double sum = 0.0;
        for (std::size_t j = start; j <= end; ++j) {
            scratch.push_back(flux[j]);
            sum += static_cast<double>(flux[j]);
        }
        const float localMean = static_cast<float>(sum / static_cast<double>(scratch.size()));
        const std::size_t midIdx = scratch.size() / 2u;
        std::nth_element(scratch.begin(),
                         scratch.begin() + static_cast<std::ptrdiff_t>(midIdx),
                         scratch.end());
        const float localMedian = scratch[midIdx];

        const float baseline = 0.45f * localMedian + 0.55f * localMean;
        thresholds[i] = lambda * baseline + noiseFloor;
    }
    return thresholds;
}

std::vector<std::size_t> pickOnsetPeaks(const std::vector<float>& flux,
                                        const std::vector<float>& thresholds,
                                        double framePeriodSec,
                                        double refractorySec) {
    std::vector<std::size_t> peaks;
    const std::size_t n = flux.size();
    if (n == 0 || thresholds.size() != n) {
        return peaks;
    }

    double lastPeakTime = -1e9;
    for (std::size_t i = 0; i < n; ++i) {
        const float curr = flux[i];
        if (curr <= thresholds[i]) {
            continue;
        }
        const float prev = (i > 0u) ? flux[i - 1u] : 0.0f;
        const float next = (i + 1u < n) ? flux[i + 1u] : 0.0f;
        if (curr < prev || curr <= next) {
            continue;
        }

        const double tSec = static_cast<double>(i) * framePeriodSec;
        if (!peaks.empty() && (tSec - lastPeakTime) < refractorySec) {
            // If this new peak is markedly stronger within refractory window, replace previous
            if (curr > flux[peaks.back()] * 1.25f) {
                peaks.back() = i;
                lastPeakTime = tSec;
            }
            continue;
        }

        peaks.push_back(i);
        lastPeakTime = tSec;
    }
    return peaks;
}

float estimateBpmAutocorrelation(const std::vector<float>& onsetSignal,
                                   double framesPerSec,
                                   float minBpm,
                                   float maxBpm,
                                   float fallbackBpm) {
    const std::size_t n = onsetSignal.size();
    if (n < 64u || framesPerSec <= 0.0) {
        return (fallbackBpm > 0.0f) ? fallbackBpm : 120.0f;
    }

    // Light 3-tap smoothing mitigates sub-hop quantization for impulse trains
    std::vector<float> smooth(n, 0.0f);
    double energySum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const float l = (i > 0u) ? onsetSignal[i - 1u] : 0.0f;
        const float c = onsetSignal[i];
        const float r = (i + 1u < n) ? onsetSignal[i + 1u] : 0.0f;
        smooth[i] = 0.25f * l + 0.50f * c + 0.25f * r;
        energySum += static_cast<double>(smooth[i]) * static_cast<double>(smooth[i]);
    }
    if (energySum <= 1e-9) {
        return (fallbackBpm > 0.0f) ? fallbackBpm : 120.0f;
    }

    const float loBpm = std::clamp(minBpm, 50.0f, 220.0f);
    const float hiBpm = std::clamp(maxBpm, loBpm + 5.0f, 240.0f);
    const std::size_t maxSingleLag = static_cast<std::size_t>(
        std::ceil((60.0 * framesPerSec) / static_cast<double>(loBpm)));
    const std::size_t maxLag = std::min(n - 2u, maxSingleLag * 4u + 4u);

    std::vector<double> acf(maxLag + 1u, 0.0);
    for (std::size_t lag = 1u; lag <= maxLag; ++lag) {
        double sum = 0.0;
        const std::size_t count = n - lag;
        for (std::size_t t = 0; t < count; ++t) {
            sum += static_cast<double>(smooth[t]) * static_cast<double>(smooth[t + lag]);
        }
        acf[lag] = sum / static_cast<double>(count);
    }

    auto sampleAcf = [&](double lagFloat) -> double {
        if (lagFloat < 1.0 || lagFloat >= static_cast<double>(maxLag)) {
            return 0.0;
        }
        const auto k0 = static_cast<std::size_t>(lagFloat);
        const std::size_t k1 = std::min(k0 + 1u, maxLag);
        const double frac = lagFloat - static_cast<double>(k0);
        return acf[k0] * (1.0 - frac) + acf[k1] * frac;
    };

    // Evaluate fine BPM comb-filter score over [loBpm, hiBpm] in 0.20 BPM steps
    float bestBpm = (fallbackBpm > 0.0f) ? fallbackBpm : 120.0f;
    double bestScore = -1.0;
    constexpr std::array<double, 4> kHarmonicWeights = {0.52, 0.25, 0.14, 0.09};

    for (double bpm = loBpm; bpm <= static_cast<double>(hiBpm) + 0.01; bpm += 0.20) {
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

        // Gentle musical tempo prior around 120 BPM only breaks octave ties
        const double octaveDist = std::log2(bpm / 120.0);
        const double tempoPrior = 0.90 + 0.10 * std::exp(-0.5 * (octaveDist / 0.75) * (octaveDist / 0.75));
        const double totalScore = combScore * tempoPrior;

        if (totalScore > bestScore) {
            bestScore = totalScore;
            bestBpm = static_cast<float>(bpm);
        }
    }

    return std::clamp(bestBpm, loBpm, hiBpm);
}

std::vector<float> buildSmoothedEnergyCurve(const std::vector<float>& frameRms,
                                            double framePeriodSec,
                                            double durationSec,
                                            float stepSec) {
    const std::size_t numSamples =
        std::max<std::size_t>(1u, static_cast<std::size_t>(std::ceil(durationSec / stepSec)));
    std::vector<float> curve(numSamples, 0.0f);
    if (frameRms.empty()) {
        return curve;
    }

    for (std::size_t s = 0; s < numSamples; ++s) {
        const double tCenter = static_cast<double>(s) * static_cast<double>(stepSec);
        const double tLo = tCenter - 1.0;
        const double tHi = tCenter + 1.0;

        const auto fLo = static_cast<std::size_t>(
            std::max<int64_t>(0, static_cast<int64_t>(std::floor(tLo / framePeriodSec))));
        const std::size_t fHi = std::min(
            frameRms.size() - 1u,
            static_cast<std::size_t>(std::max<int64_t>(0, static_cast<int64_t>(std::ceil(tHi / framePeriodSec)))));

        double sum = 0.0;
        std::size_t count = 0u;
        for (std::size_t f = fLo; f <= fHi; ++f) {
            sum += static_cast<double>(frameRms[f]);
            ++count;
        }
        curve[s] = (count > 0u) ? static_cast<float>(sum / static_cast<double>(count)) : 0.0f;
    }

    std::vector<float> sorted = curve;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t p95Idx = std::min(sorted.size() - 1u, (sorted.size() * 95u) / 100u);
    const float normRef = std::max(1e-4f, sorted[p95Idx]);

    for (float& e : curve) {
        e = std::clamp(e / normRef, 0.0f, 1.0f);
    }
    return curve;
}

std::vector<RoadSection> segmentRoadSections(const std::vector<float>& energyCurve,
                                             float stepSec,
                                             double durationSec) {
    std::vector<RoadSection> sections;
    if (energyCurve.empty() || durationSec <= 0.0) {
        return sections;
    }

    const std::size_t n = energyCurve.size();
    std::vector<SectionType> types(n, SectionType::Build);

    for (std::size_t s = 0; s < n; ++s) {
        const double t = static_cast<double>(s) * static_cast<double>(stepSec);
        const float e = energyCurve[s];
        const float eAhead = energyCurve[std::min(n - 1u, s + 3u)];
        if (t < std::min(12.0, durationSec * 0.14) && e < 0.72f) {
            types[s] = SectionType::Intro;
        } else if (e >= 0.70f) {
            types[s] = SectionType::Drop;
        } else if ((eAhead - e) > 0.10f && e >= 0.25f) {
            types[s] = SectionType::Build;
        } else if (e < 0.52f) {
            types[s] = SectionType::Breakdown;
        } else {
            types[s] = SectionType::Build;
        }
    }

    std::size_t segStart = 0u;
    while (segStart < n) {
        const SectionType type = types[segStart];
        std::size_t segEnd = segStart + 1u;
        double eSum = energyCurve[segStart];
        while (segEnd < n && types[segEnd] == type) {
            eSum += energyCurve[segEnd];
            ++segEnd;
        }
        const double startSec = static_cast<double>(segStart) * static_cast<double>(stepSec);
        const double endSec = std::min(durationSec, static_cast<double>(segEnd) * static_cast<double>(stepSec));
        const float avgEnergy = static_cast<float>(eSum / static_cast<double>(segEnd - segStart));

        if (!sections.empty() && (endSec - startSec) < 1.5 && sections.back().type != type) {
            sections.back().endSec = endSec;
        } else if (!sections.empty() && sections.back().type == type) {
            sections.back().endSec = endSec;
            sections.back().energy = 0.5f * (sections.back().energy + avgEnergy);
        } else {
            sections.push_back(RoadSection{startSec, endSec, type, avgEnergy});
        }
        segStart = segEnd;
    }

    if (!sections.empty()) {
        sections.front().startSec = 0.0;
        sections.back().endSec = durationSec;
    }
    return sections;
}

SectionType sectionAtTime(const std::vector<RoadSection>& sections, double tSec) noexcept {
    for (const auto& s : sections) {
        if (tSec >= s.startSec && tSec <= s.endSec) {
            return s.type;
        }
    }
    return SectionType::Build;
}

float energyAtTime(const std::vector<float>& curve, float stepSec, double tSec) noexcept {
    if (curve.empty() || stepSec <= 0.0f) {
        return 0.5f;
    }
    const double idxF = std::clamp(tSec / static_cast<double>(stepSec),
                                   0.0, static_cast<double>(curve.size() - 1u));
    const auto i0 = static_cast<std::size_t>(idxF);
    const std::size_t i1 = std::min(i0 + 1u, curve.size() - 1u);
    const float frac = static_cast<float>(idxF - static_cast<double>(i0));
    return curve[i0] * (1.0f - frac) + curve[i1] * frac;
}

}  // namespace

BeatMap OfflineBeatAnalyzer::analyzeMonoPcm(const float* monoSamples,
                                            std::size_t sampleCount,
                                            const TrackMetadata& metadata,
                                            RaceModeId mode,
                                            const AnalyzerConfig& config) {
    BeatMap map;
    map.metadata = metadata;
    map.energyCurveStepSec = 0.5f;

    const int32_t sampleRate = std::max(8000, config.sampleRateHz);
    if (!monoSamples || sampleCount == 0u) {
        map.metadata.durationSec = 0.0;
        return map;
    }

    const double durationSec = static_cast<double>(sampleCount) / static_cast<double>(sampleRate);
    map.metadata.durationSec = durationSec;

    constexpr std::size_t kN = FFTConstants::kWindowSize;
    constexpr std::size_t kH = FFTConstants::kHopSize;
    constexpr std::size_t kHalfN = kN / 2u;

    const double framePeriodSec = static_cast<double>(kH) / static_cast<double>(sampleRate);
    const double framesPerSec = static_cast<double>(sampleRate) / static_cast<double>(kH);
    const float binSpacingHz = static_cast<float>(sampleRate) / static_cast<float>(kN);
    const std::size_t numFrames = (sampleCount + kH - 1u) / kH;

    std::vector<float> bassFlux(numFrames, 0.0f);
    std::vector<float> fullFlux(numFrames, 0.0f);
    std::vector<float> frameRms(numFrames, 0.0f);
    std::vector<float> frameCentroid(numFrames, 0.0f);

    FFTProcessor fft;
    fft.init(sampleRate);

    std::array<float, kN> windowBuf{};
    std::array<float, FFTConstants::kNumBins> currMags{};
    std::array<float, FFTConstants::kNumBins> prevMags{};
    SpectrumFrame specFrame{};

    const std::size_t bassBinMin = std::max<std::size_t>(
        1u, static_cast<std::size_t>(std::floor(20.0f / binSpacingHz)));
    const std::size_t bassBinMax = std::min<std::size_t>(
        FFTConstants::kNumBins - 1u, static_cast<std::size_t>(std::ceil(250.0f / binSpacingHz)));
    const std::size_t fullBinMax = std::min<std::size_t>(
        FFTConstants::kNumBins - 1u, static_cast<std::size_t>(std::ceil(12000.0f / binSpacingHz)));

    for (std::size_t f = 0; f < numFrames; ++f) {
        const auto center = static_cast<std::ptrdiff_t>(f * kH);
        const auto winStart = center - static_cast<std::ptrdiff_t>(kHalfN);

        for (std::size_t i = 0; i < kN; ++i) {
            const auto srcIdx = winStart + static_cast<std::ptrdiff_t>(i);
            if (srcIdx >= 0 && static_cast<std::size_t>(srcIdx) < sampleCount) {
                windowBuf[i] = monoSamples[static_cast<std::size_t>(srcIdx)];
            } else {
                windowBuf[i] = 0.0f;
            }
        }

        fft.processFrameWithMagnitudes(windowBuf.data(), specFrame, currMags.data());
        frameRms[f] = specFrame.rmsEnergy;
        frameCentroid[f] = specFrame.spectralCentroidHz;

        float bFlux = 0.0f;
        float fFlux = 0.0f;
        for (std::size_t k = 1u; k <= fullBinMax; ++k) {
            const float diff = currMags[k] - prevMags[k];
            if (diff > 0.0f) {
                fFlux += diff;
                if (k >= bassBinMin && k <= bassBinMax) {
                    bFlux += diff;
                }
            }
        }
        bassFlux[f] = bFlux;
        fullFlux[f] = fFlux;
        prevMags = currMags;
    }

    // Energy curve & structural sections
    map.energyCurve = buildSmoothedEnergyCurve(
        frameRms, framePeriodSec, durationSec, map.energyCurveStepSec);
    map.sections = segmentRoadSections(map.energyCurve, map.energyCurveStepSec, durationSec);

    // Choose autocorrelation driver: bass flux for full music, full flux if track has no sub-bass
    double sumBass = 0.0;
    double sumFull = 0.0;
    for (std::size_t f = 0; f < numFrames; ++f) {
        sumBass += static_cast<double>(bassFlux[f]);
        sumFull += static_cast<double>(fullFlux[f]);
    }
    const std::vector<float>& bpmDriver =
        (sumBass > sumFull * 0.10) ? bassFlux : fullFlux;

    map.metadata.bpm = estimateBpmAutocorrelation(
        bpmDriver, framesPerSec, config.minBpm, config.maxBpm, metadata.bpm);

    // Adaptive thresholding (+/- 15 frames ~ 350 ms)
    constexpr int32_t kHalfThreshWindow = 15;
    const std::vector<float> fullThresholds =
        computeAdaptiveThresholds(fullFlux, config.sensitivityLambda, kHalfThreshWindow);
    const std::vector<float> bassThresholds =
        computeAdaptiveThresholds(bassFlux, config.sensitivityLambda, kHalfThreshWindow);

    const double beatRefractorySec =
        (mode == RaceModeId::Hardcore)
            ? (static_cast<double>(config.refractoryMsHardcore) * 0.001)
            : (static_cast<double>(config.refractoryMsStandard) * 0.001);

    const std::vector<std::size_t> beatFrames =
        pickOnsetPeaks(fullFlux, fullThresholds, framePeriodSec, beatRefractorySec);
    const std::vector<std::size_t> bassFrames =
        pickOnsetPeaks(bassFlux, bassThresholds, framePeriodSec, beatRefractorySec);

    float maxBassFlux = 1e-4f;
    for (float b : bassFlux) {
        maxBassFlux = std::max(maxBassFlux, b);
    }

    // Place BeatEvents with melodic centroid-guided runs of 3-6 orbs and <= 1-lane jump under 280 ms
    int32_t currentLane = 1;
    int32_t runRemaining = 4;
    int32_t runDirection = 1;
    double prevBeatTime = -10.0;
    double centroidEma = (numFrames > 0u) ? static_cast<double>(frameCentroid[0]) : 600.0;

    map.beats.reserve(beatFrames.size());
    for (std::size_t idx = 0; idx < beatFrames.size(); ++idx) {
        const std::size_t f = beatFrames[idx];
        const double tSec = static_cast<double>(f) * framePeriodSec;
        const float cent = frameCentroid[f];
        centroidEma = centroidEma * 0.85 + static_cast<double>(cent) * 0.15;

        if (runRemaining <= 0) {
            if (static_cast<double>(cent) > centroidEma * 1.03) {
                runDirection = +1;
            } else if (static_cast<double>(cent) < centroidEma * 0.97) {
                runDirection = -1;
            }
            runRemaining = 3 + static_cast<int32_t>(idx % 4u);  // 3..6 orbs
        }

        int32_t nextLane = currentLane;
        if (idx > 0u) {
            if (currentLane == 0 && runDirection < 0) {
                runDirection = +1;
            } else if (currentLane == 2 && runDirection > 0) {
                runDirection = -1;
            }
            nextLane = std::clamp(currentLane + runDirection, 0, 2);
            if ((tSec - prevBeatTime) < 0.280) {
                nextLane = std::clamp(nextLane, currentLane - 1, currentLane + 1);
            }
        }
        currentLane = nextLane;
        --runRemaining;
        prevBeatTime = tSec;

        const float bassLocal = std::max({
            bassFlux[f],
            (f > 0u) ? bassFlux[f - 1u] : 0.0f,
            (f + 1u < numFrames) ? bassFlux[f + 1u] : 0.0f
        });
        const float bassThresh = bassThresholds[f];
        const SectionType secType = sectionAtTime(map.sections, tSec);

        BeatStrength strength = BeatStrength::Normal;
        if (secType == SectionType::Drop && bassLocal > maxBassFlux * 0.55f) {
            strength = BeatStrength::Drop;
        } else if (bassLocal > bassThresh) {
            strength = BeatStrength::Strong;
        }

        const float energy = energyAtTime(map.energyCurve, map.energyCurveStepSec, tSec);
        map.beats.push_back(BeatEvent{tSec, currentLane, strength, energy});
    }

    // Place ObstacleEvents on heavy bass hits in non-orb lanes while enforcing Unblockable Highway
    const RaceModeConfig modeCfg = getRaceModeConfig(mode);
    if (modeCfg.obstacleDensity > 0.0f && !bassFrames.empty()) {
        const double minObstacleSpacing =
            std::max(0.24, 0.36 / static_cast<double>(modeCfg.obstacleDensity));
        double lastObstacleTime = -10.0;
        std::size_t beatCursor = 0u;
        uint32_t obstacleCounter = 0u;

        for (std::size_t f : bassFrames) {
            const double tSec = static_cast<double>(f) * framePeriodSec;
            if (tSec < 1.5 || tSec > durationSec - 1.0) {
                continue;
            }
            if ((tSec - lastObstacleTime) < minObstacleSpacing) {
                continue;
            }
            // Require meaningful bass punch (filters weak noise spikes)
            if (bassFlux[f] < bassThresholds[f] * 1.05f) {
                continue;
            }

            // Advance beatCursor to first orb within [tSec - 0.14, ...]
            while (beatCursor < map.beats.size() && map.beats[beatCursor].timeSec < tSec - 0.14) {
                ++beatCursor;
            }
            uint32_t orbMask = 0u;
            for (std::size_t b = beatCursor;
                 b < map.beats.size() && map.beats[b].timeSec <= tSec + 0.14;
                 ++b) {
                orbMask |= (1u << static_cast<uint32_t>(map.beats[b].lane));
            }

            // Collect lanes already blocked inside [tSec - safeLaneWindowSec, tSec]
            uint32_t windowBlockedMask = 0u;
            for (auto it = map.obstacles.rbegin(); it != map.obstacles.rend(); ++it) {
                if (it->timeSec < tSec - config.safeLaneWindowSec - 1e-6) {
                    break;
                }
                windowBlockedMask |= (1u << static_cast<uint32_t>(it->lane));
            }

            // Candidate lanes prioritized deterministically for varied patterns
            const int32_t startOffset = static_cast<int32_t>(obstacleCounter % 3u);
            int32_t chosenLane = -1;
            for (int32_t k = 0; k < 3; ++k) {
                const int32_t lane = (startOffset + k) % 3;
                const uint32_t laneBit = 1u << static_cast<uint32_t>(lane);
                if ((orbMask & laneBit) != 0u) {
                    continue;
                }
                if (((windowBlockedMask | laneBit) & 0x7u) == 0x7u) {
                    continue;  // Would close all 3 lanes inside safeLaneWindowSec
                }
                chosenLane = lane;
                break;
            }

            if (chosenLane >= 0) {
                map.obstacles.push_back(ObstacleEvent{tSec, chosenLane});
                lastObstacleTime = tSec;
                ++obstacleCounter;
            }
        }
    }

    return map;
}

BeatMap OfflineBeatAnalyzer::analyzeOrLoadCached(const float* monoSamples,
                                                   std::size_t sampleCount,
                                                   const TrackMetadata& metadata,
                                                   RaceModeId mode,
                                                   const std::string& cacheDir,
                                                   const AnalyzerConfig& config) {
    if (!cacheDir.empty()) {
        const std::string key = computeCacheKey(metadata.idHash, mode);
        const std::filesystem::path cachePath =
            std::filesystem::path(cacheDir) / "beatmaps" / (key + ".json");
        BeatMap cached;
        if (loadBeatMapJson(cachePath.string(), cached)) {
            return cached;
        }

        BeatMap computed = analyzeMonoPcm(monoSamples, sampleCount, metadata, mode, config);
        saveBeatMapJson(computed, cachePath.string());
        return computed;
    }

    return analyzeMonoPcm(monoSamples, sampleCount, metadata, mode, config);
}

std::string OfflineBeatAnalyzer::computeSha256Hex(const uint8_t* data, std::size_t sizeBytes) {
    Sha256 sha;
    sha.update(data, sizeBytes);
    return sha.digestHex();
}

std::string OfflineBeatAnalyzer::computeFileHash(const std::string& filePath,
                                                 const std::string& displayName) {
    Sha256 sha;
    if (!displayName.empty()) {
        sha.update(reinterpret_cast<const uint8_t*>(displayName.data()), displayName.size());
    }

    std::error_code ec;
    const uintmax_t fileSize = std::filesystem::file_size(filePath, ec);
    if (!ec) {
        uint8_t sizeBytes[8]{};
        for (int i = 0; i < 8; ++i) {
            sizeBytes[i] = static_cast<uint8_t>((fileSize >> (i * 8)) & 0xFFu);
        }
        sha.update(sizeBytes, sizeof(sizeBytes));
    }

    FILE* fp = std::fopen(filePath.c_str(), "rb");
    if (fp) {
        std::array<uint8_t, 16384> buf{};
        std::size_t totalHashed = 0u;
        constexpr std::size_t kMaxHashSampleBytes = 1024u * 1024u;
        while (totalHashed < kMaxHashSampleBytes) {
            const std::size_t n = std::fread(buf.data(), 1, buf.size(), fp);
            if (n == 0u) {
                break;
            }
            sha.update(buf.data(), n);
            totalHashed += n;
        }
        std::fclose(fp);
    }

    return sha.digestHex();
}

std::string OfflineBeatAnalyzer::computeCacheKey(const std::string& idHash, RaceModeId mode) {
    return sanitizeFilenameToken(idHash) + "_" + modeSuffix(mode);
}

bool OfflineBeatAnalyzer::saveBeatMapJson(const BeatMap& beatMap, const std::string& jsonPath) {
    if (jsonPath.empty()) {
        return false;
    }

    std::error_code ec;
    const std::filesystem::path dst(jsonPath);
    if (dst.has_parent_path()) {
        std::filesystem::create_directories(dst.parent_path(), ec);
        if (ec) {
            return false;
        }
    }

    nlohmann::json j;
    j["schemaVersion"] = 1;
    j["metadata"] = {
        {"idHash", beatMap.metadata.idHash},
        {"title", beatMap.metadata.title},
        {"artist", beatMap.metadata.artist},
        {"bpm", beatMap.metadata.bpm},
        {"durationSec", beatMap.metadata.durationSec},
        {"isBuiltIn", beatMap.metadata.isBuiltIn},
    };
    j["energyCurveStepSec"] = beatMap.energyCurveStepSec;
    j["energyCurve"] = beatMap.energyCurve;

    nlohmann::json beatsJson = nlohmann::json::array();
    for (const auto& b : beatMap.beats) {
        beatsJson.push_back({
            {"t", b.timeSec},
            {"l", b.lane},
            {"s", static_cast<int>(b.strength)},
            {"e", b.energy},
        });
    }
    j["beats"] = std::move(beatsJson);

    nlohmann::json obstaclesJson = nlohmann::json::array();
    for (const auto& o : beatMap.obstacles) {
        obstaclesJson.push_back({
            {"t", o.timeSec},
            {"l", o.lane},
        });
    }
    j["obstacles"] = std::move(obstaclesJson);

    nlohmann::json sectionsJson = nlohmann::json::array();
    for (const auto& s : beatMap.sections) {
        sectionsJson.push_back({
            {"start", s.startSec},
            {"end", s.endSec},
            {"type", static_cast<int>(s.type)},
            {"e", s.energy},
        });
    }
    j["sections"] = std::move(sectionsJson);

    const std::string payload = j.dump();
    const std::filesystem::path tmp(jsonPath + ".tmp");
    FILE* fp = std::fopen(tmp.string().c_str(), "wb");
    if (!fp) {
        return false;
    }
    const bool writeOk = std::fwrite(payload.data(), 1, payload.size(), fp) == payload.size();
    const int flushRes = std::fflush(fp);
    const int closeRes = std::fclose(fp);
    if (!writeOk || flushRes != 0 || closeRes != 0) {
        std::filesystem::remove(tmp, ec);
        return false;
    }

    std::filesystem::rename(tmp, dst, ec);
    if (ec) {
        std::filesystem::remove(dst, ec);
        ec.clear();
        std::filesystem::rename(tmp, dst, ec);
        if (ec) {
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    return true;
}

bool OfflineBeatAnalyzer::loadBeatMapJson(const std::string& jsonPath, BeatMap& outBeatMap) {
    outBeatMap = BeatMap{};
    if (jsonPath.empty()) {
        return false;
    }

    FILE* fp = std::fopen(jsonPath.c_str(), "rb");
    if (!fp) {
        return false;
    }
    std::string content;
    std::array<char, 8192> buf{};
    while (true) {
        const std::size_t n = std::fread(buf.data(), 1, buf.size(), fp);
        if (n == 0u) {
            break;
        }
        content.append(buf.data(), n);
    }
    std::fclose(fp);
    if (content.empty()) {
        return false;
    }

    const nlohmann::json j = nlohmann::json::parse(content, nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("metadata") || !j["metadata"].is_object()) {
        return false;
    }

    const auto& meta = j["metadata"];
    outBeatMap.metadata.idHash = meta.value("idHash", std::string{});
    outBeatMap.metadata.title = meta.value("title", std::string{});
    outBeatMap.metadata.artist = meta.value("artist", std::string{});
    outBeatMap.metadata.bpm = meta.value("bpm", 120.0f);
    outBeatMap.metadata.durationSec = meta.value("durationSec", 0.0);
    outBeatMap.metadata.isBuiltIn = meta.value("isBuiltIn", false);

    outBeatMap.energyCurveStepSec = j.value("energyCurveStepSec", 0.5f);
    if (j.contains("energyCurve") && j["energyCurve"].is_array()) {
        outBeatMap.energyCurve.reserve(j["energyCurve"].size());
        for (const auto& item : j["energyCurve"]) {
            if (item.is_number()) {
                outBeatMap.energyCurve.push_back(item.get<float>());
            }
        }
    }

    if (j.contains("beats") && j["beats"].is_array()) {
        outBeatMap.beats.reserve(j["beats"].size());
        for (const auto& item : j["beats"]) {
            if (!item.is_object()) continue;
            BeatEvent ev;
            ev.timeSec = item.value("t", 0.0);
            ev.lane = std::clamp(item.value("l", 1), 0, 2);
            ev.strength = static_cast<BeatStrength>(std::clamp(item.value("s", 0), 0, 2));
            ev.energy = item.value("e", 0.5f);
            outBeatMap.beats.push_back(ev);
        }
    }

    if (j.contains("obstacles") && j["obstacles"].is_array()) {
        outBeatMap.obstacles.reserve(j["obstacles"].size());
        for (const auto& item : j["obstacles"]) {
            if (!item.is_object()) continue;
            ObstacleEvent obs;
            obs.timeSec = item.value("t", 0.0);
            obs.lane = std::clamp(item.value("l", 0), 0, 2);
            outBeatMap.obstacles.push_back(obs);
        }
    }

    if (j.contains("sections") && j["sections"].is_array()) {
        outBeatMap.sections.reserve(j["sections"].size());
        for (const auto& item : j["sections"]) {
            if (!item.is_object()) continue;
            RoadSection sec;
            sec.startSec = item.value("start", 0.0);
            sec.endSec = item.value("end", 0.0);
            sec.type = static_cast<SectionType>(std::clamp(item.value("type", 0), 0, 3));
            sec.energy = item.value("e", 0.3f);
            outBeatMap.sections.push_back(sec);
        }
    }

    return outBeatMap.validateSafeLanes(0.30);
}

}  // namespace neon
