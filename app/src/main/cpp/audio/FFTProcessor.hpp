#pragma once

#include <array>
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

/// Stub interface for Phase 2 KissFFT processor + 32-band logarithmic equalizer.
class FFTProcessor {
public:
    virtual ~FFTProcessor() = default;

    virtual void init(int32_t sampleRateHz = 44100) = 0;
    virtual void processFrame(const float* monoWindow1024, SpectrumFrame& outFrame) noexcept = 0;
};

}  // namespace neon
