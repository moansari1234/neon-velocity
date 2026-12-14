#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace neon {

/// Decoded audio buffer normalized to 44.1 kHz float32 PCM.
struct DecodedAudio {
    std::vector<float> stereoInterleaved;  // L, R interleaved at 44100 Hz
    std::vector<float> monoSamples;        // Downmixed mono for spectral analysis
    int32_t sampleRateHz = 44100;
    double durationSec = 0.0;
};

/// MP3 / WAV / OGG Vorbis audio decoder normalizing all tracks to 44.1 kHz float32 PCM.
class AudioDecoder {
public:
    static constexpr int32_t kTargetSampleRateHz = 44100;

    AudioDecoder() noexcept = default;
    ~AudioDecoder() = default;

    bool decodeFile(const std::string& filePath, DecodedAudio& outAudio);
    bool decodeFd(int fd, const std::string& extensionHint, DecodedAudio& outAudio);
    bool decodeMemory(const uint8_t* data,
                      std::size_t sizeBytes,
                      const std::string& extensionHint,
                      DecodedAudio& outAudio);
};

}  // namespace neon
