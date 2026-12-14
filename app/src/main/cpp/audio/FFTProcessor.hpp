#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace neon {

/// Shared DSP constants for 1024-pt Hann-windowed KissFFT analysis.
struct FFTConstants {
    static constexpr std::size_t kWindowSize = 1024;
    static constexpr std::size_t kHopSize = 512;
    static constexpr std::size_t kNumBins = (kWindowSize / 2) + 1;  // 513
    static constexpr std::size_t kNumBands = 32;
};

/// Single-frame spectral decomposition output (zero heap allocations).
struct SpectrumFrame {
    std::array<float, FFTConstants::kNumBands> bands{};
    float subBass = 0.0f;  // 20-90 Hz
    float bass = 0.0f;     // 90-250 Hz
    float mid = 0.0f;      // 250-2000 Hz
    float high = 0.0f;     // 2000-8000 Hz
    float spectralCentroidHz = 0.0f;
    float rmsEnergy = 0.0f;
};

/// 1024-pt Hann-windowed KissFFT real-FFT processor + 32-band logarithmic equalizer.
class FFTProcessor {
public:
    FFTProcessor() noexcept = default;
    ~FFTProcessor();

    FFTProcessor(const FFTProcessor&) = delete;
    FFTProcessor& operator=(const FFTProcessor&) = delete;

    void init(int32_t sampleRateHz = 44100);
    void shutdown() noexcept;

    void processFrame(const float* monoWindow1024, SpectrumFrame& outFrame) noexcept;
    void processFrameWithMagnitudes(const float* monoWindow1024,
                                    SpectrumFrame& outFrame,
                                    float* outMagnitudes513) noexcept;

    const std::array<float, FFTConstants::kNumBins>& magnitudes() const noexcept {
        return magnitudes_;
    }

    int32_t sampleRateHz() const noexcept { return sampleRateHz_; }
    bool isInitialized() const noexcept { return fftCfg_ != nullptr; }

private:
    void* fftCfg_ = nullptr;  // kiss_fftr_cfg opaque handle
    int32_t sampleRateHz_ = 44100;
    float binSpacingHz_ = 44100.0f / static_cast<float>(FFTConstants::kWindowSize);
    float magNormScale_ = 1.0f;

    std::array<float, FFTConstants::kWindowSize> hannWindow_{};
    std::array<float, FFTConstants::kWindowSize> windowedInput_{};
    std::array<float, FFTConstants::kNumBins * 2u> fftCpxScratch_{};  // real/imag pairs
    std::array<float, FFTConstants::kNumBins> magnitudes_{};
    std::array<float, FFTConstants::kNumBands + 1u> bandEdgesHz_{};
};

}  // namespace neon
