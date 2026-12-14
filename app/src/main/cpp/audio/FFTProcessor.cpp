#include "audio/FFTProcessor.hpp"

#include <kiss_fftr.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace neon {

namespace {
constexpr float kTwoPi = 6.28318530717958647692f;
}  // namespace

FFTProcessor::~FFTProcessor() {
    shutdown();
}

void FFTProcessor::init(int32_t sampleRateHz) {
    shutdown();

    sampleRateHz_ = std::max(8000, sampleRateHz);
    binSpacingHz_ = static_cast<float>(sampleRateHz_) /
                    static_cast<float>(FFTConstants::kWindowSize);

    // Periodic Hann window for STFT COLA consistency
    float hannSum = 0.0f;
    for (std::size_t n = 0; n < FFTConstants::kWindowSize; ++n) {
        const float w = 0.5f * (1.0f - std::cos(kTwoPi * static_cast<float>(n) /
                                                static_cast<float>(FFTConstants::kWindowSize)));
        hannWindow_[n] = w;
        hannSum += w;
    }
    magNormScale_ = (hannSum > 0.0f) ? (2.0f / hannSum) : (2.0f / FFTConstants::kWindowSize);

    // 32 log-spaced equalizer band edges from 20 Hz to min(16 kHz, 0.45 * sampleRate)
    const float fMin = 20.0f;
    const float fMax = std::min(16000.0f, static_cast<float>(sampleRateHz_) * 0.45f);
    const float ratio = fMax / fMin;
    for (std::size_t b = 0; b <= FFTConstants::kNumBands; ++b) {
        const float t = static_cast<float>(b) / static_cast<float>(FFTConstants::kNumBands);
        bandEdgesHz_[b] = fMin * std::pow(ratio, t);
    }

    fftCfg_ = kiss_fftr_alloc(static_cast<int>(FFTConstants::kWindowSize), 0, nullptr, nullptr);
    static_assert(sizeof(kiss_fft_cpx) == sizeof(float) * 2u,
                  "kiss_fft_cpx must match 2 floats for scratch alignment");
}

void FFTProcessor::shutdown() noexcept {
    if (fftCfg_ != nullptr) {
        kiss_fftr_free(static_cast<kiss_fftr_cfg>(fftCfg_));
        fftCfg_ = nullptr;
    }
}

void FFTProcessor::processFrame(const float* monoWindow1024, SpectrumFrame& outFrame) noexcept {
    processFrameWithMagnitudes(monoWindow1024, outFrame, nullptr);
}

void FFTProcessor::processFrameWithMagnitudes(const float* monoWindow1024,
                                              SpectrumFrame& outFrame,
                                              float* outMagnitudes513) noexcept {
    outFrame = SpectrumFrame{};
    if (!monoWindow1024) {
        if (outMagnitudes513) {
            std::memset(outMagnitudes513, 0, FFTConstants::kNumBins * sizeof(float));
        }
        return;
    }
    if (!fftCfg_) {
        init(sampleRateHz_);
        if (!fftCfg_) {
            return;
        }
    }

    // Apply Hann window and compute exact raw frame RMS energy
    double sumSq = 0.0;
    for (std::size_t n = 0; n < FFTConstants::kWindowSize; ++n) {
        const float x = monoWindow1024[n];
        sumSq += static_cast<double>(x) * static_cast<double>(x);
        windowedInput_[n] = x * hannWindow_[n];
    }
    outFrame.rmsEnergy = static_cast<float>(
        std::sqrt(sumSq / static_cast<double>(FFTConstants::kWindowSize)));

    auto* cpxOut = reinterpret_cast<kiss_fft_cpx*>(fftCpxScratch_.data());
    kiss_fftr(static_cast<kiss_fftr_cfg>(fftCfg_), windowedInput_.data(), cpxOut);

    double weightedFreqSum = 0.0;
    double magSum = 0.0;
    double subBassSq = 0.0;
    std::size_t subBassCount = 0;
    double bassSq = 0.0;
    std::size_t bassCount = 0;
    double midSq = 0.0;
    std::size_t midCount = 0;
    double highSq = 0.0;
    std::size_t highCount = 0;

    for (std::size_t k = 0; k < FFTConstants::kNumBins; ++k) {
        const float re = cpxOut[k].r;
        const float im = cpxOut[k].i;
        const float scale = (k == 0u || k == FFTConstants::kNumBins - 1u)
                                ? (0.5f * magNormScale_)
                                : magNormScale_;
        const float mag = std::sqrt(re * re + im * im) * scale;
        magnitudes_[k] = mag;
        if (outMagnitudes513) {
            outMagnitudes513[k] = mag;
        }

        if (k == 0u) {
            continue;
        }
        const float freq = static_cast<float>(k) * binSpacingHz_;
        weightedFreqSum += static_cast<double>(freq) * static_cast<double>(mag);
        magSum += static_cast<double>(mag);

        const double magSq = static_cast<double>(mag) * static_cast<double>(mag);
        if (freq >= 20.0f && freq < 90.0f) {
            subBassSq += magSq;
            ++subBassCount;
        } else if (freq >= 90.0f && freq < 250.0f) {
            bassSq += magSq;
            ++bassCount;
        } else if (freq >= 250.0f && freq < 2000.0f) {
            midSq += magSq;
            ++midCount;
        } else if (freq >= 2000.0f && freq <= 8000.0f) {
            highSq += magSq;
            ++highCount;
        }
    }

    auto sampleInterpolatedMag = [&](float freqHz) -> float {
        const float binF = std::clamp(freqHz / binSpacingHz_, 0.0f,
                                      static_cast<float>(FFTConstants::kNumBins - 1u));
        const auto k0 = static_cast<std::size_t>(binF);
        const std::size_t k1 = std::min(k0 + 1u, FFTConstants::kNumBins - 1u);
        const float frac = binF - static_cast<float>(k0);
        return magnitudes_[k0] * (1.0f - frac) + magnitudes_[k1] * frac;
    };

    auto normBandLog = [](float amp) -> float {
        const float db = 20.0f * std::log10(amp + 1e-5f);
        return std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
    };

    // Interpolate low bands if bin spacing (~43 Hz) skips narrow sub-bass bins
    const float rawSubBass = (subBassCount > 0u)
                                 ? static_cast<float>(std::sqrt(subBassSq / subBassCount))
                                 : sampleInterpolatedMag(55.0f);
    const float rawBass = (bassCount > 0u)
                              ? static_cast<float>(std::sqrt(bassSq / bassCount))
                              : sampleInterpolatedMag(160.0f);
    const float rawMid = (midCount > 0u)
                             ? static_cast<float>(std::sqrt(midSq / midCount))
                             : sampleInterpolatedMag(800.0f);
    const float rawHigh = (highCount > 0u)
                              ? static_cast<float>(std::sqrt(highSq / highCount))
                              : sampleInterpolatedMag(4000.0f);

    outFrame.subBass = std::clamp(rawSubBass * 3.2f, 0.0f, 1.0f);
    outFrame.bass = std::clamp(rawBass * 3.5f, 0.0f, 1.0f);
    outFrame.mid = std::clamp(rawMid * 4.5f, 0.0f, 1.0f);
    outFrame.high = std::clamp(rawHigh * 6.0f, 0.0f, 1.0f);
    outFrame.spectralCentroidHz =
        (magSum > 1e-9) ? static_cast<float>(weightedFreqSum / magSum) : 0.0f;

    // Populate 32-band logarithmic equalizer
    for (std::size_t b = 0; b < FFTConstants::kNumBands; ++b) {
        const float fLo = bandEdgesHz_[b];
        const float fHi = bandEdgesHz_[b + 1u];
        const auto kStart = static_cast<std::size_t>(std::ceil(fLo / binSpacingHz_));
        const auto kEnd = static_cast<std::size_t>(std::floor(fHi / binSpacingHz_));

        float bandAmp = 0.0f;
        if (kStart <= kEnd && kStart < FFTConstants::kNumBins) {
            const std::size_t clampedEnd = std::min(kEnd, FFTConstants::kNumBins - 1u);
            double sum = 0.0;
            std::size_t count = 0;
            for (std::size_t k = std::max<std::size_t>(1u, kStart); k <= clampedEnd; ++k) {
                sum += static_cast<double>(magnitudes_[k]) * static_cast<double>(magnitudes_[k]);
                ++count;
            }
            if (count > 0u) {
                bandAmp = static_cast<float>(std::sqrt(sum / static_cast<double>(count)));
            } else {
                bandAmp = sampleInterpolatedMag(std::sqrt(fLo * fHi));
            }
        } else {
            bandAmp = sampleInterpolatedMag(std::sqrt(fLo * fHi));
        }

        outFrame.bands[b] = normBandLog(bandAmp);
    }
}

}  // namespace neon
