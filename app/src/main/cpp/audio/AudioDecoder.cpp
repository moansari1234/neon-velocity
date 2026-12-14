#include "audio/AudioDecoder.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif

#define DR_WAV_IMPLEMENTATION
#include "third_party/dr_wav.h"

#define DR_MP3_IMPLEMENTATION
#include "third_party/dr_mp3.h"

#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace neon {

namespace {

enum class AudioFormat : uint8_t {
    Unknown = 0,
    Wav,
    Mp3,
    Ogg
};

std::string toLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

AudioFormat detectFormatFromExtension(const std::string& pathOrHint) {
    const std::string lower = toLowerAscii(pathOrHint);
    auto endsWith = [&](const char* suffix) {
        const std::size_t len = std::strlen(suffix);
        return lower.size() >= len &&
               lower.compare(lower.size() - len, len, suffix) == 0;
    };
    if (endsWith(".wav") || lower == "wav" || lower == "audio/wav" || lower == "audio/x-wav") {
        return AudioFormat::Wav;
    }
    if (endsWith(".ogg") || endsWith(".oga") || lower == "ogg" || lower == "audio/ogg") {
        return AudioFormat::Ogg;
    }
    if (endsWith(".mp3") || lower == "mp3" || lower == "audio/mpeg") {
        return AudioFormat::Mp3;
    }
    return AudioFormat::Unknown;
}

AudioFormat detectFormatFromHeader(const uint8_t* bytes,
                                   std::size_t len,
                                   const std::string& hint) {
    if (bytes && len >= 12) {
        if (std::memcmp(bytes, "RIFF", 4) == 0 && std::memcmp(bytes + 8, "WAVE", 4) == 0) {
            return AudioFormat::Wav;
        }
        if (std::memcmp(bytes, "RF64", 4) == 0 && std::memcmp(bytes + 8, "WAVE", 4) == 0) {
            return AudioFormat::Wav;
        }
    }
    if (bytes && len >= 4 && std::memcmp(bytes, "OggS", 4) == 0) {
        return AudioFormat::Ogg;
    }
    if (bytes && len >= 3 && std::memcmp(bytes, "ID3", 3) == 0) {
        return AudioFormat::Mp3;
    }
    if (bytes && len >= 2 && bytes[0] == 0xFFu && (bytes[1] & 0xE0u) == 0xE0u) {
        return AudioFormat::Mp3;
    }
    return detectFormatFromExtension(hint);
}

void normalizeChannelsToStereo(const float* src,
                               std::size_t frames,
                               uint32_t srcChannels,
                               std::vector<float>& outStereo) {
    if (!src || frames == 0 || srcChannels == 0) {
        outStereo.clear();
        return;
    }

    outStereo.resize(frames * 2u);
    if (srcChannels == 1u) {
        for (std::size_t i = 0; i < frames; ++i) {
            const float s = src[i];
            outStereo[i * 2u] = s;
            outStereo[i * 2u + 1u] = s;
        }
    } else if (srcChannels == 2u) {
        std::memcpy(outStereo.data(), src, frames * 2u * sizeof(float));
    } else {
        // Multi-channel: take L/R and blend center (ch 2) if 3+ channels exist
        for (std::size_t i = 0; i < frames; ++i) {
            const std::size_t base = i * static_cast<std::size_t>(srcChannels);
            float l = src[base];
            float r = src[base + 1u];
            if (srcChannels >= 3u) {
                const float center = 0.70710678f * src[base + 2u];
                l = std::clamp(l + center, -1.0f, 1.0f);
                r = std::clamp(r + center, -1.0f, 1.0f);
            }
            outStereo[i * 2u] = l;
            outStereo[i * 2u + 1u] = r;
        }
    }
}

void finalizeDecodedAudio(const std::vector<float>& rawStereo,
                          int32_t srcSampleRate,
                          DecodedAudio& outAudio) {
    outAudio.stereoInterleaved.clear();
    outAudio.monoSamples.clear();
    outAudio.sampleRateHz = AudioDecoder::kTargetSampleRateHz;
    outAudio.durationSec = 0.0;

    if (rawStereo.empty() || srcSampleRate <= 0) {
        return;
    }

    const std::size_t srcFrames = rawStereo.size() / 2u;
    if (srcFrames == 0u) {
        return;
    }

    if (srcSampleRate == AudioDecoder::kTargetSampleRateHz) {
        outAudio.stereoInterleaved = rawStereo;
    } else {
        const double ratio =
            static_cast<double>(srcSampleRate) / static_cast<double>(AudioDecoder::kTargetSampleRateHz);
        const std::size_t dstFrames =
            std::max<std::size_t>(1u, static_cast<std::size_t>(std::llround(
                                          static_cast<double>(srcFrames) / ratio)));
        outAudio.stereoInterleaved.resize(dstFrames * 2u);

        auto sampleAt = [&](std::ptrdiff_t idx, int ch) -> float {
            const std::ptrdiff_t clamped =
                std::clamp<std::ptrdiff_t>(idx, 0, static_cast<std::ptrdiff_t>(srcFrames) - 1);
            return rawStereo[static_cast<std::size_t>(clamped) * 2u + static_cast<std::size_t>(ch)];
        };

        for (std::size_t i = 0; i < dstFrames; ++i) {
            const double pos = static_cast<double>(i) * ratio;
            const auto i1 = static_cast<std::ptrdiff_t>(std::floor(pos));
            const float t = static_cast<float>(pos - static_cast<double>(i1));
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
                outAudio.stereoInterleaved[i * 2u + static_cast<std::size_t>(ch)] =
                    std::clamp(a * t3 + b * t2 + c * t + d, -1.0f, 1.0f);
            }
        }
    }

    const std::size_t outFrames = outAudio.stereoInterleaved.size() / 2u;
    outAudio.monoSamples.resize(outFrames);
    for (std::size_t i = 0; i < outFrames; ++i) {
        outAudio.monoSamples[i] =
            0.5f * (outAudio.stereoInterleaved[i * 2u] + outAudio.stereoInterleaved[i * 2u + 1u]);
    }
    outAudio.sampleRateHz = AudioDecoder::kTargetSampleRateHz;
    outAudio.durationSec =
        static_cast<double>(outFrames) / static_cast<double>(AudioDecoder::kTargetSampleRateHz);
}

bool decodeWavFromDrWav(drwav& wav, DecodedAudio& outAudio) {
    if (wav.channels == 0 || wav.sampleRate == 0) {
        drwav_uninit(&wav);
        return false;
    }

    constexpr drwav_uint64 kChunkFrames = 4096;
    std::vector<float> interleavedRaw;
    if (wav.totalPCMFrameCount > 0 && wav.totalPCMFrameCount < 200'000'000ULL) {
        interleavedRaw.reserve(static_cast<std::size_t>(wav.totalPCMFrameCount) * wav.channels);
    }

    std::vector<float> chunk(static_cast<std::size_t>(kChunkFrames) * wav.channels);
    while (true) {
        const drwav_uint64 framesRead = drwav_read_pcm_frames_f32(&wav, kChunkFrames, chunk.data());
        if (framesRead == 0) {
            break;
        }
        interleavedRaw.insert(interleavedRaw.end(),
                              chunk.begin(),
                              chunk.begin() + static_cast<std::ptrdiff_t>(framesRead * wav.channels));
    }

    const uint32_t channels = wav.channels;
    const int32_t sampleRate = static_cast<int32_t>(wav.sampleRate);
    drwav_uninit(&wav);

    if (interleavedRaw.empty()) {
        return false;
    }

    std::vector<float> stereo;
    normalizeChannelsToStereo(interleavedRaw.data(), interleavedRaw.size() / channels, channels, stereo);
    finalizeDecodedAudio(stereo, sampleRate, outAudio);
    return !outAudio.stereoInterleaved.empty();
}

bool decodeMp3FromDrMp3(drmp3& mp3, DecodedAudio& outAudio) {
    if (mp3.channels == 0 || mp3.sampleRate == 0) {
        drmp3_uninit(&mp3);
        return false;
    }

    constexpr drmp3_uint64 kChunkFrames = 4096;
    std::vector<float> interleavedRaw;
    std::vector<float> chunk(static_cast<std::size_t>(kChunkFrames) * mp3.channels);

    while (true) {
        const drmp3_uint64 framesRead = drmp3_read_pcm_frames_f32(&mp3, kChunkFrames, chunk.data());
        if (framesRead == 0) {
            break;
        }
        interleavedRaw.insert(interleavedRaw.end(),
                              chunk.begin(),
                              chunk.begin() + static_cast<std::ptrdiff_t>(framesRead * mp3.channels));
    }

    const uint32_t channels = mp3.channels;
    const int32_t sampleRate = static_cast<int32_t>(mp3.sampleRate);
    drmp3_uninit(&mp3);

    if (interleavedRaw.empty()) {
        return false;
    }

    std::vector<float> stereo;
    normalizeChannelsToStereo(interleavedRaw.data(), interleavedRaw.size() / channels, channels, stereo);
    finalizeDecodedAudio(stereo, sampleRate, outAudio);
    return !outAudio.stereoInterleaved.empty();
}

bool decodeVorbisHandle(stb_vorbis* vorbis, DecodedAudio& outAudio) {
    if (!vorbis) {
        return false;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
    if (info.channels <= 0 || info.sample_rate <= 0) {
        stb_vorbis_close(vorbis);
        return false;
    }

    constexpr int kChunkFrames = 4096;
    const int channels = info.channels;
    std::vector<float> interleavedRaw;
    std::vector<float> chunk(static_cast<std::size_t>(kChunkFrames * channels));

    while (true) {
        const int framesRead = stb_vorbis_get_samples_float_interleaved(
            vorbis, channels, chunk.data(), static_cast<int>(chunk.size()));
        if (framesRead <= 0) {
            break;
        }
        interleavedRaw.insert(
            interleavedRaw.end(),
            chunk.begin(),
            chunk.begin() + static_cast<std::ptrdiff_t>(framesRead * channels));
    }

    stb_vorbis_close(vorbis);
    if (interleavedRaw.empty()) {
        return false;
    }

    std::vector<float> stereo;
    normalizeChannelsToStereo(interleavedRaw.data(),
                              interleavedRaw.size() / static_cast<std::size_t>(channels),
                              static_cast<uint32_t>(channels),
                              stereo);
    finalizeDecodedAudio(stereo, static_cast<int32_t>(info.sample_rate), outAudio);
    return !outAudio.stereoInterleaved.empty();
}

}  // namespace

bool AudioDecoder::decodeFile(const std::string& filePath, DecodedAudio& outAudio) {
    outAudio = DecodedAudio{};
    if (filePath.empty()) {
        return false;
    }

    FILE* fp = std::fopen(filePath.c_str(), "rb");
    if (!fp) {
        return false;
    }
    std::array<uint8_t, 16> header{};
    const std::size_t headerLen = std::fread(header.data(), 1, header.size(), fp);
    std::fclose(fp);

    const AudioFormat fmt = detectFormatFromHeader(header.data(), headerLen, filePath);

    auto tryWav = [&]() -> bool {
        drwav wav{};
        if (!drwav_init_file(&wav, filePath.c_str(), nullptr)) {
            return false;
        }
        return decodeWavFromDrWav(wav, outAudio);
    };
    auto tryOgg = [&]() -> bool {
        int err = VORBIS__no_error;
        stb_vorbis* v = stb_vorbis_open_filename(filePath.c_str(), &err, nullptr);
        if (!v) {
            return false;
        }
        return decodeVorbisHandle(v, outAudio);
    };
    auto tryMp3 = [&]() -> bool {
        drmp3 mp3{};
        if (!drmp3_init_file(&mp3, filePath.c_str(), nullptr)) {
            return false;
        }
        return decodeMp3FromDrMp3(mp3, outAudio);
    };

    switch (fmt) {
        case AudioFormat::Wav:
            return tryWav();
        case AudioFormat::Ogg:
            return tryOgg();
        case AudioFormat::Mp3:
            return tryMp3();
        case AudioFormat::Unknown:
            return tryWav() || tryOgg() || tryMp3();
    }
    return false;
}

bool AudioDecoder::decodeMemory(const uint8_t* data,
                                std::size_t sizeBytes,
                                const std::string& extensionHint,
                                DecodedAudio& outAudio) {
    outAudio = DecodedAudio{};
    if (!data || sizeBytes == 0) {
        return false;
    }

    const AudioFormat fmt = detectFormatFromHeader(data, sizeBytes, extensionHint);

    auto tryWav = [&]() -> bool {
        drwav wav{};
        if (!drwav_init_memory(&wav, data, sizeBytes, nullptr)) {
            return false;
        }
        return decodeWavFromDrWav(wav, outAudio);
    };
    auto tryOgg = [&]() -> bool {
        if (sizeBytes > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            return false;
        }
        int err = VORBIS__no_error;
        stb_vorbis* v = stb_vorbis_open_memory(data, static_cast<int>(sizeBytes), &err, nullptr);
        if (!v) {
            return false;
        }
        return decodeVorbisHandle(v, outAudio);
    };
    auto tryMp3 = [&]() -> bool {
        drmp3 mp3{};
        if (!drmp3_init_memory(&mp3, data, sizeBytes, nullptr)) {
            return false;
        }
        return decodeMp3FromDrMp3(mp3, outAudio);
    };

    switch (fmt) {
        case AudioFormat::Wav:
            return tryWav();
        case AudioFormat::Ogg:
            return tryOgg();
        case AudioFormat::Mp3:
            return tryMp3();
        case AudioFormat::Unknown:
            return tryWav() || tryOgg() || tryMp3();
    }
    return false;
}

bool AudioDecoder::decodeFd(int fd, const std::string& extensionHint, DecodedAudio& outAudio) {
    outAudio = DecodedAudio{};
    if (fd < 0) {
        return false;
    }

#ifdef _WIN32
    const int dupFd = _dup(fd);
    if (dupFd < 0) {
        return false;
    }
    _lseeki64(dupFd, 0, SEEK_SET);
#else
    const int dupFd = ::dup(fd);
    if (dupFd < 0) {
        return false;
    }
    ::lseek(dupFd, 0, SEEK_SET);
#endif

    constexpr std::size_t kMaxFileBytes = 256u * 1024u * 1024u;
    std::vector<uint8_t> bytes;
    std::array<uint8_t, 65536> buf{};

    while (bytes.size() < kMaxFileBytes) {
#ifdef _WIN32
        const int n = _read(dupFd, buf.data(), static_cast<unsigned int>(buf.size()));
#else
        const ssize_t n = ::read(dupFd, buf.data(), buf.size());
#endif
        if (n <= 0) {
            break;
        }
        bytes.insert(bytes.end(), buf.data(), buf.data() + static_cast<std::size_t>(n));
    }

#ifdef _WIN32
    _close(dupFd);
#else
    ::close(dupFd);
#endif

    if (bytes.empty()) {
        return false;
    }
    return decodeMemory(bytes.data(), bytes.size(), extensionHint, outAudio);
}

}  // namespace neon
