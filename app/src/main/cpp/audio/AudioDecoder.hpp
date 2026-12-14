#pragma once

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

/// Stub interface for Phase 2/6 MP3/WAV/OGG decoding (dr_mp3, dr_wav, stb_vorbis).
class AudioDecoder {
public:
    virtual ~AudioDecoder() = default;

    virtual bool decodeFile(const std::string& filePath, DecodedAudio& outAudio) = 0;
    virtual bool decodeFd(int fd, const std::string& extensionHint, DecodedAudio& outAudio) = 0;
};

}  // namespace neon
