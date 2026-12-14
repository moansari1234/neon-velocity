#include "audio/SynthTrackGenerator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace neon {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

constexpr std::array<SynthTrackDescriptor, SynthTrackGenerator::kTrackCount> kDescriptors = {{
    {SynthTrackId::NeonHorizon, "builtin_neon_horizon", "Neon Horizon", "A Minor", 108.0f, 135.0f},
    {SynthTrackId::CyberDrift,  "builtin_cyber_drift",  "Cyber Drift",  "D Minor", 122.0f, 150.0f},
    {SynthTrackId::ChromePulse, "builtin_chrome_pulse", "Chrome Pulse", "F Minor", 128.0f, 160.0f},
    {SynthTrackId::VaporGrid,   "builtin_vapor_grid",   "Vapor Grid",   "C Minor", 114.0f, 145.0f},
    {SynthTrackId::Overclocked, "builtin_overclocked",  "Overclocked",  "E Minor", 138.0f, 170.0f},
}};

inline float midiToHz(int midiNote) noexcept {
    return 440.0f * std::pow(2.0f, static_cast<float>(midiNote - 69) / 12.0f);
}

inline uint32_t xorshift32(uint32_t& state) noexcept {
    uint32_t x = state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = (x != 0u) ? x : 0x6D2B79F5u;
    return state;
}

inline float nextNoise(uint32_t& state) noexcept {
    return (static_cast<float>(xorshift32(state) & 0xFFFFu) / 32767.5f) - 1.0f;
}

inline float polyBlep(float t, float dt) noexcept {
    if (dt <= 0.0f) {
        return 0.0f;
    }
    if (t < dt) {
        const float u = t / dt;
        return u + u - u * u - 1.0f;
    }
    if (t > 1.0f - dt) {
        const float u = (t - 1.0f) / dt;
        return u * u + u + u + 1.0f;
    }
    return 0.0f;
}

inline float sawBlep(float& phase, float freqHz, float invSr) noexcept {
    const float dt = std::clamp(freqHz * invSr, 0.0f, 0.45f);
    phase += dt;
    if (phase >= 1.0f) {
        phase -= 1.0f;
    }
    float y = 2.0f * phase - 1.0f;
    y -= polyBlep(phase, dt);
    return y;
}

inline float squareBlep(float& phase, float freqHz, float invSr) noexcept {
    const float dt = std::clamp(freqHz * invSr, 0.0f, 0.45f);
    phase += dt;
    if (phase >= 1.0f) {
        phase -= 1.0f;
    }
    float y = (phase < 0.5f) ? 1.0f : -1.0f;
    y += polyBlep(phase, dt);
    float shifted = phase + 0.5f;
    if (shifted >= 1.0f) {
        shifted -= 1.0f;
    }
    y -= polyBlep(shifted, dt);
    return y;
}

struct SvFilter {
    float low = 0.0f;
    float band = 0.0f;

    float processLowpass(float in, float cutoffHz, float q, float sr) noexcept {
        const float clampedHz = std::clamp(cutoffHz, 25.0f, sr * 0.40f);
        const float f = std::min(0.85f, 2.0f * std::sin(kPi * clampedHz / sr));
        const float damp = std::clamp(1.0f / std::max(0.5f, q), 0.15f, 1.8f);
        const float high = in - low - damp * band;
        band += f * high;
        low += f * band;
        return low;
    }

    float processHighpass(float in, float cutoffHz, float q, float sr) noexcept {
        const float clampedHz = std::clamp(cutoffHz, 25.0f, sr * 0.40f);
        const float f = std::min(0.85f, 2.0f * std::sin(kPi * clampedHz / sr));
        const float damp = std::clamp(1.0f / std::max(0.5f, q), 0.15f, 1.8f);
        const float high = in - low - damp * band;
        band += f * high;
        low += f * band;
        return high;
    }
};

struct AdsrEnv {
    enum class Stage : uint8_t { Idle = 0, Attack, Decay, Sustain, Release };

    Stage stage = Stage::Idle;
    float level = 0.0f;
    float attackRate = 0.005f;
    float decayRate = 0.001f;
    float sustainLevel = 0.5f;
    float releaseRate = 0.001f;

    void configure(float attackSec, float decaySec, float sustain, float releaseSec, float sr) noexcept {
        attackRate = 1.0f / std::max(1.0f, attackSec * sr);
        decayRate = 1.0f / std::max(1.0f, decaySec * sr);
        sustainLevel = std::clamp(sustain, 0.0f, 1.0f);
        releaseRate = 1.0f / std::max(1.0f, releaseSec * sr);
    }

    void trigger() noexcept {
        stage = Stage::Attack;
    }

    void release() noexcept {
        if (stage != Stage::Idle) {
            stage = Stage::Release;
        }
    }

    float next() noexcept {
        switch (stage) {
            case Stage::Idle:
                return 0.0f;
            case Stage::Attack:
                level += attackRate;
                if (level >= 1.0f) {
                    level = 1.0f;
                    stage = Stage::Decay;
                }
                return level;
            case Stage::Decay:
                level -= (1.0f - sustainLevel) * decayRate;
                if (level <= sustainLevel) {
                    level = sustainLevel;
                    stage = Stage::Sustain;
                }
                return level;
            case Stage::Sustain:
                return level;
            case Stage::Release:
                level -= releaseRate;
                if (level <= 0.0f) {
                    level = 0.0f;
                    stage = Stage::Idle;
                }
                return level;
        }
        return 0.0f;
    }
};

enum class TrackPhase : uint8_t {
    Intro = 0,
    Build,
    Drop1,
    Breakdown,
    Build2,
    Drop2,
    Outro
};

struct TrackRecipe {
    std::array<int, 4> bassRootsMidi{};
    std::array<int, 7> scaleOffsets{};
    std::array<int, 8> arpPattern{};
    std::array<int, 16> leadDegrees{};
    bool syncopatedSnare = false;
    bool darkBass16ths = false;
    bool electroBreak = false;
    float baseCutoffHz = 950.0f;
    float arpBrightness = 1.0f;
    float kickPunch = 1.0f;
    float snareSnap = 1.0f;
};

TrackRecipe buildRecipe(SynthTrackId id) noexcept {
    switch (id) {
        case SynthTrackId::NeonHorizon:
            return TrackRecipe{
                .bassRootsMidi = {45, 41, 48, 43},  // A2, F2, C3, G2
                .scaleOffsets = {0, 2, 3, 5, 7, 8, 10},
                .arpPattern = {0, 2, 4, 7, 4, 2, 0, 4},
                .leadDegrees = {4, -1, 5, -1, 4, 2, 0, -1, 2, -1, 3, -1, 4, 2, 1, -1},
                .syncopatedSnare = false,
                .darkBass16ths = false,
                .electroBreak = false,
                .baseCutoffHz = 900.0f,
                .arpBrightness = 0.90f,
                .kickPunch = 0.95f,
                .snareSnap = 0.90f,
            };
        case SynthTrackId::CyberDrift:
            return TrackRecipe{
                .bassRootsMidi = {38, 34, 36, 33},  // D2, Bb1, C2, A1
                .scaleOffsets = {0, 2, 3, 5, 7, 8, 10},
                .arpPattern = {0, 4, 7, 12, 7, 4, 2, 7},
                .leadDegrees = {0, 2, 4, -1, 5, 4, 2, -1, 4, 5, 7, -1, 6, 4, 2, -1},
                .syncopatedSnare = false,
                .darkBass16ths = true,
                .electroBreak = false,
                .baseCutoffHz = 1150.0f,
                .arpBrightness = 1.25f,
                .kickPunch = 1.05f,
                .snareSnap = 1.00f,
            };
        case SynthTrackId::ChromePulse:
            return TrackRecipe{
                .bassRootsMidi = {41, 37, 44, 39},  // F2, Db2, Ab2, Eb2
                .scaleOffsets = {0, 2, 3, 5, 7, 8, 10},
                .arpPattern = {0, 7, 3, 7, 12, 7, 3, 10},
                .leadDegrees = {7, -1, 4, -1, 5, 4, 3, -1, 2, -1, 4, -1, 3, 2, 0, -1},
                .syncopatedSnare = false,
                .darkBass16ths = true,
                .electroBreak = true,
                .baseCutoffHz = 1050.0f,
                .arpBrightness = 1.15f,
                .kickPunch = 1.15f,
                .snareSnap = 1.10f,
            };
        case SynthTrackId::VaporGrid:
            return TrackRecipe{
                .bassRootsMidi = {36, 32, 39, 31},  // C2, Ab1, Eb2, G1
                .scaleOffsets = {0, 2, 3, 5, 7, 8, 10},
                .arpPattern = {0, 2, 4, 6, 7, 6, 4, 2},  // 7th chord shimmer
                .leadDegrees = {2, -1, 4, 6, -1, 4, 2, -1, 0, -1, 2, 4, -1, 3, 1, -1},
                .syncopatedSnare = true,
                .darkBass16ths = false,
                .electroBreak = false,
                .baseCutoffHz = 820.0f,
                .arpBrightness = 0.85f,
                .kickPunch = 0.90f,
                .snareSnap = 1.05f,
            };
        case SynthTrackId::Overclocked:
            return TrackRecipe{
                .bassRootsMidi = {40, 36, 38, 35},  // E2, C2, D2, B1
                .scaleOffsets = {0, 1, 3, 5, 7, 8, 10},  // Phrygian darksynth tension
                .arpPattern = {0, 1, 4, 7, 12, 7, 4, 1},
                .leadDegrees = {0, 1, 4, 0, 5, 4, 1, -1, 7, 5, 4, 1, 3, 1, 0, -1},
                .syncopatedSnare = true,
                .darkBass16ths = true,
                .electroBreak = true,
                .baseCutoffHz = 1350.0f,
                .arpBrightness = 1.35f,
                .kickPunch = 1.25f,
                .snareSnap = 1.20f,
            };
    }
    return buildRecipe(SynthTrackId::NeonHorizon);
}

TrackPhase resolvePhase(double normProgress) noexcept {
    if (normProgress < 0.12) return TrackPhase::Intro;
    if (normProgress < 0.28) return TrackPhase::Build;
    if (normProgress < 0.52) return TrackPhase::Drop1;
    if (normProgress < 0.68) return TrackPhase::Breakdown;
    if (normProgress < 0.78) return TrackPhase::Build2;
    if (normProgress < 0.94) return TrackPhase::Drop2;
    return TrackPhase::Outro;
}

void writeLeUint16(uint8_t* dst, uint16_t v) noexcept {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void writeLeUint32(uint8_t* dst, uint32_t v) noexcept {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

bool isValidCachedFloatWav(const std::string& path,
                           std::size_t expectedFrames,
                           int32_t expectedSampleRate) noexcept {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        return false;
    }
    const uintmax_t expectedBytes = 44ULL + static_cast<uintmax_t>(expectedFrames) * 2ULL * sizeof(float);
    const uintmax_t actualBytes = std::filesystem::file_size(path, ec);
    if (ec || actualBytes != expectedBytes) {
        return false;
    }
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) {
        return false;
    }
    std::array<uint8_t, 44> hdr{};
    const std::size_t readCount = std::fread(hdr.data(), 1, hdr.size(), fp);
    std::fclose(fp);
    if (readCount != 44) {
        return false;
    }
    const uint16_t audioFmt = static_cast<uint16_t>(hdr[20]) |
                              (static_cast<uint16_t>(hdr[21]) << 8);
    const uint16_t channels = static_cast<uint16_t>(hdr[22]) |
                              (static_cast<uint16_t>(hdr[23]) << 8);
    const uint32_t sr = static_cast<uint32_t>(hdr[24]) |
                        (static_cast<uint32_t>(hdr[25]) << 8) |
                        (static_cast<uint32_t>(hdr[26]) << 16) |
                        (static_cast<uint32_t>(hdr[27]) << 24);
    return std::memcmp(hdr.data(), "RIFF", 4) == 0 &&
           std::memcmp(hdr.data() + 8, "WAVE", 4) == 0 &&
           audioFmt == 3u &&
           channels == 2u &&
           static_cast<int32_t>(sr) == expectedSampleRate;
}

}  // namespace

SynthTrackId SynthTrackGenerator::trackIdFromIndex(std::size_t index) noexcept {
    if (index >= kTrackCount) {
        return SynthTrackId::NeonHorizon;
    }
    return kDescriptors[index].id;
}

SynthTrackDescriptor SynthTrackGenerator::getDescriptor(SynthTrackId id) const noexcept {
    const auto idx = static_cast<std::size_t>(id);
    if (idx < kTrackCount) {
        return kDescriptors[idx];
    }
    return kDescriptors[0];
}

bool SynthTrackGenerator::synthesizeTrackToPcm(SynthTrackId id,
                                               std::vector<float>& outStereoInterleaved,
                                               int32_t sampleRateHz) {
    if (sampleRateHz <= 0) {
        outStereoInterleaved.clear();
        return false;
    }

    const SynthTrackDescriptor desc = getDescriptor(id);
    const TrackRecipe recipe = buildRecipe(id);
    const float sr = static_cast<float>(sampleRateHz);
    const float invSr = 1.0f / sr;

    const std::size_t totalFrames =
        static_cast<std::size_t>(std::llround(static_cast<double>(desc.durationSec) * sampleRateHz));
    if (totalFrames == 0u) {
        outStereoInterleaved.clear();
        return false;
    }

    outStereoInterleaved.assign(totalFrames * 2u, 0.0f);

    const double stepSec = 60.0 / (static_cast<double>(desc.bpm) * 4.0);  // 16th note
    const std::size_t delayLen = static_cast<std::size_t>(std::max<double>(1.0, stepSec * 3.0 * sr));
    std::vector<float> delayL(delayLen, 0.0f);
    std::vector<float> delayR(delayLen, 0.0f);
    std::size_t delayWriteIdx = 0u;

    // Drum synthesis state
    bool kickActive = false;
    float kickTime = 0.0f;
    float kickPhase = 0.0f;

    bool snareActive = false;
    float snareTime = 0.0f;
    float snareBodyPhase = 0.0f;
    SvFilter snareNoiseFilter;

    bool hatActive = false;
    float hatTime = 0.0f;
    float hatDecaySec = 0.045f;
    SvFilter hatFilter;

    // Bass, Arp, Lead, Pad oscillators & envelopes
    float bassPhaseA = 0.0f;
    float bassPhaseB = 0.0f;
    float bassSubPhase = 0.0f;
    float bassFreq = midiToHz(recipe.bassRootsMidi[0]);
    AdsrEnv bassEnv;
    bassEnv.configure(0.004f, 0.14f, 0.35f, 0.06f, sr);
    SvFilter bassFilter;

    float arpPhase = 0.0f;
    float arpFreq = midiToHz(recipe.bassRootsMidi[0] + 24);
    AdsrEnv arpEnv;
    arpEnv.configure(0.003f, 0.09f, 0.20f, 0.05f, sr);
    SvFilter arpFilter;

    float leadPhaseA = 0.0f;
    float leadPhaseB = 0.0f;
    float leadFreq = midiToHz(recipe.bassRootsMidi[0] + 24);
    AdsrEnv leadEnv;
    leadEnv.configure(0.015f, 0.18f, 0.55f, 0.16f, sr);
    SvFilter leadFilter;

    std::array<float, 3> padPhasesL{};
    std::array<float, 3> padPhasesR{};
    SvFilter padFilterL;
    SvFilter padFilterR;
    SvFilter riserFilter;

    uint32_t rng = 0x51A70001u + static_cast<uint32_t>(id) * 0x9E3779B9u;
    int64_t currentStepIndex = -1;
    float sidechainGain = 1.0f;

    for (std::size_t frame = 0; frame < totalFrames; ++frame) {
        const double tSec = static_cast<double>(frame) * static_cast<double>(invSr);
        const double normProgress = tSec / static_cast<double>(desc.durationSec);
        const TrackPhase phase = resolvePhase(normProgress);

        const auto stepIndex = static_cast<int64_t>(std::floor(tSec / stepSec));
        if (stepIndex != currentStepIndex) {
            currentStepIndex = stepIndex;
            const int stepInBar = static_cast<int>(stepIndex % 16);
            const int barIndex = static_cast<int>(stepIndex / 16);
            const int chordIdx = (barIndex / 2) % 4;
            const int rootMidi = recipe.bassRootsMidi[chordIdx];

            // Section flags
            const bool isDrop = (phase == TrackPhase::Drop1 || phase == TrackPhase::Drop2);
            const bool isBuild = (phase == TrackPhase::Build || phase == TrackPhase::Build2);
            const bool isBreakdown = (phase == TrackPhase::Breakdown);
            const bool isIntro = (phase == TrackPhase::Intro);
            const bool isOutro = (phase == TrackPhase::Outro);

            // 1. Kick trigger
            bool triggerKick = false;
            if (isDrop || isBuild) {
                triggerKick = (stepInBar % 4 == 0);
            } else if (isIntro && normProgress > 0.04) {
                triggerKick = (stepInBar % 4 == 0);
            } else if (isBreakdown && !recipe.electroBreak) {
                triggerKick = (stepInBar == 0 || stepInBar == 10);
            } else if (isOutro && normProgress < 0.97) {
                triggerKick = (stepInBar % 4 == 0);
            }
            if (triggerKick) {
                kickActive = true;
                kickTime = 0.0f;
                kickPhase = 0.0f;
                sidechainGain = 0.22f;
            }

            // 2. Snare / Clap trigger
            bool triggerSnare = false;
            if (isDrop || isBuild) {
                if (recipe.syncopatedSnare) {
                    triggerSnare = (stepInBar == 4 || stepInBar == 12 ||
                                    (barIndex % 2 == 1 && stepInBar == 14));
                } else {
                    triggerSnare = (stepInBar == 4 || stepInBar == 12);
                }
                if (phase == TrackPhase::Build2 && stepInBar % 2 == 0) {
                    triggerSnare = true;
                }
            } else if (isBreakdown && stepInBar == 8) {
                triggerSnare = true;
            }
            if (triggerSnare) {
                snareActive = true;
                snareTime = 0.0f;
                snareBodyPhase = 0.0f;
            }

            // 3. Hi-hat trigger
            bool triggerHat = false;
            if (!isOutro) {
                if (isDrop) {
                    triggerHat = (stepInBar % 2 == 1) || (recipe.darkBass16ths && (stepInBar % 2 == 0));
                    hatDecaySec = (stepInBar % 4 == 2) ? 0.075f : 0.038f;
                } else if (isBuild || isIntro) {
                    triggerHat = (stepInBar % 4 == 2);
                    hatDecaySec = 0.040f;
                }
            }
            if (triggerHat) {
                hatActive = true;
                hatTime = 0.0f;
            }

            // 4. Driving synthwave bassline
            const bool playBassStep =
                recipe.darkBass16ths
                    ? (!isBreakdown || (stepInBar % 4 == 0))
                    : ((stepInBar % 2 == 0) && (!isIntro || stepInBar % 4 == 0));
            if (playBassStep && !isOutro) {
                const bool octaveJump = (stepInBar % 4 == 2) || (recipe.darkBass16ths && (stepInBar % 4 == 3));
                bassFreq = midiToHz(rootMidi + (octaveJump ? 12 : 0));
                bassEnv.trigger();
            } else if (stepInBar % 2 == 1) {
                bassEnv.release();
            }

            // 5. Arpeggio pattern
            if (!isIntro && !isOutro) {
                const int arpSemis = recipe.arpPattern[static_cast<std::size_t>(stepInBar) % 8u];
                arpFreq = midiToHz(rootMidi + 24 + arpSemis);
                arpEnv.trigger();
            } else {
                arpEnv.release();
            }

            // 6. Lead melody on drops & climax breakdown
            if (isDrop || phase == TrackPhase::Breakdown) {
                const int deg = recipe.leadDegrees[static_cast<std::size_t>(stepInBar)];
                if (deg >= 0) {
                    const int oct = deg / 7;
                    const int scIdx = deg % 7;
                    const int noteMidi = rootMidi + 24 + oct * 12 + recipe.scaleOffsets[scIdx];
                    leadFreq = midiToHz(noteMidi);
                    leadEnv.trigger();
                } else if (stepInBar % 2 == 1) {
                    leadEnv.release();
                }
            } else {
                leadEnv.release();
            }
        }

        // Recover sidechain pump smoothly
        sidechainGain += (1.0f - sidechainGain) * (12.0f * invSr);

        // Section energy & filter brightness envelope
        float sectionEnergy = 0.55f;
        float filterSweeper = 1.0f;
        switch (phase) {
            case TrackPhase::Intro:
                sectionEnergy = 0.40f + 0.25f * static_cast<float>(normProgress / 0.12);
                filterSweeper = 0.55f + 0.35f * static_cast<float>(normProgress / 0.12);
                break;
            case TrackPhase::Build:
                sectionEnergy = 0.65f + 0.25f * static_cast<float>((normProgress - 0.12) / 0.16);
                filterSweeper = 0.90f + 0.65f * static_cast<float>((normProgress - 0.12) / 0.16);
                break;
            case TrackPhase::Drop1:
                sectionEnergy = 0.98f;
                filterSweeper = 1.45f;
                break;
            case TrackPhase::Breakdown:
                sectionEnergy = 0.45f;
                filterSweeper = 0.65f + 0.45f * static_cast<float>((normProgress - 0.52) / 0.16);
                break;
            case TrackPhase::Build2:
                sectionEnergy = 0.72f + 0.28f * static_cast<float>((normProgress - 0.68) / 0.10);
                filterSweeper = 1.00f + 0.85f * static_cast<float>((normProgress - 0.68) / 0.10);
                break;
            case TrackPhase::Drop2:
                sectionEnergy = 1.05f;
                filterSweeper = 1.60f;
                break;
            case TrackPhase::Outro:
                sectionEnergy = 0.45f * static_cast<float>((1.0 - normProgress) / 0.06);
                filterSweeper = 0.45f;
                break;
        }

        // --- Drums ---
        float drumL = 0.0f;
        float drumR = 0.0f;
        if (kickActive) {
            kickTime += invSr;
            if (kickTime >= 0.22f) {
                kickActive = false;
            } else {
                const float pitchHz = 46.0f + 120.0f * std::exp(-kickTime * 42.0f);
                kickPhase += kTwoPi * pitchHz * invSr;
                if (kickPhase >= kTwoPi) {
                    kickPhase -= kTwoPi;
                }
                const float bodyEnv = std::exp(-kickTime * 13.0f);
                const float click = std::exp(-kickTime * 350.0f) * 0.35f;
                const float kickSample =
                    std::tanh((std::sin(kickPhase) * bodyEnv + click) * 1.45f * recipe.kickPunch) * 0.62f;
                drumL += kickSample;
                drumR += kickSample;
            }
        }

        if (snareActive) {
            snareTime += invSr;
            if (snareTime >= 0.18f) {
                snareActive = false;
            } else {
                const float bodyHz = 138.0f + 95.0f * std::exp(-snareTime * 36.0f);
                snareBodyPhase += kTwoPi * bodyHz * invSr;
                if (snareBodyPhase >= kTwoPi) {
                    snareBodyPhase -= kTwoPi;
                }
                const float body = std::sin(snareBodyPhase) * std::exp(-snareTime * 22.0f) * 0.34f;
                const float rawNoise = nextNoise(rng);
                const float crisp = snareNoiseFilter.processHighpass(rawNoise, 1100.0f, 1.1f, sr);
                const float gatedNoise = crisp * std::exp(-snareTime * 15.5f) * 0.45f * recipe.snareSnap;
                drumL += body + gatedNoise * 0.96f;
                drumR += body + gatedNoise * 1.04f;
            }
        }

        if (hatActive) {
            hatTime += invSr;
            if (hatTime >= hatDecaySec * 2.2f) {
                hatActive = false;
            } else {
                const float hp = hatFilter.processHighpass(nextNoise(rng), 6200.0f, 1.2f, sr);
                const float hatSig = hp * std::exp(-hatTime / hatDecaySec) * 0.16f;
                drumL += hatSig * 0.85f;
                drumR += hatSig * 1.15f;
            }
        }

        // --- Bass ---
        const float bEnv = bassEnv.next();
        float bassMix = 0.0f;
        if (bEnv > 0.0001f) {
            bassSubPhase += kTwoPi * (bassFreq * 0.5f) * invSr;
            if (bassSubPhase >= kTwoPi) {
                bassSubPhase -= kTwoPi;
            }
            const float sawA = sawBlep(bassPhaseA, bassFreq, invSr);
            const float sawB = sawBlep(bassPhaseB, bassFreq * 1.004f, invSr);
            const float rawBass = 0.42f * sawA + 0.42f * sawB + 0.38f * std::sin(bassSubPhase);
            const float bassCut = recipe.baseCutoffHz * (0.45f + 1.45f * bEnv) * filterSweeper;
            bassMix = bassFilter.processLowpass(rawBass, bassCut, 1.55f, sr) * bEnv * 0.38f * sidechainGain;
        }

        // --- Lush Stereo Pad ---
        const int chordIdx = (static_cast<int>(currentStepIndex / 16) / 2) % 4;
        const int padRoot = recipe.bassRootsMidi[chordIdx] + 12;
        const std::array<int, 3> padNotes = {
            padRoot,
            padRoot + recipe.scaleOffsets[2],
            padRoot + recipe.scaleOffsets[4]
        };
        float padRawL = 0.0f;
        float padRawR = 0.0f;
        for (std::size_t v = 0; v < 3; ++v) {
            const float f = midiToHz(padNotes[v]);
            padRawL += sawBlep(padPhasesL[v], f * 0.996f, invSr);
            padRawR += sawBlep(padPhasesR[v], f * 1.004f, invSr);
        }
        const float padCut = (phase == TrackPhase::Breakdown) ? 1400.0f : (720.0f * filterSweeper);
        const float padAmp = (phase == TrackPhase::Breakdown ? 0.16f : 0.10f) * sidechainGain;
        const float padL = padFilterL.processLowpass(padRawL * 0.33f, padCut, 0.9f, sr) * padAmp;
        const float padR = padFilterR.processLowpass(padRawR * 0.33f, padCut, 0.9f, sr) * padAmp;

        // --- Bright Arpeggio + Stereo Ping-Pong Delay ---
        const float aEnv = arpEnv.next();
        float arpDry = 0.0f;
        if (aEnv > 0.0001f) {
            const float sq = squareBlep(arpPhase, arpFreq, invSr);
            const float arpCut = (1200.0f + 2600.0f * aEnv) * recipe.arpBrightness * filterSweeper;
            arpDry = arpFilter.processLowpass(sq, arpCut, 1.3f, sr) * aEnv * 0.18f * sidechainGain;
        }

        // --- Lead Synth ---
        const float lEnv = leadEnv.next();
        float leadDry = 0.0f;
        if (lEnv > 0.0001f) {
            const float saw1 = sawBlep(leadPhaseA, leadFreq * 0.997f, invSr);
            const float saw2 = sawBlep(leadPhaseB, leadFreq * 1.003f, invSr);
            const float lCut = (1600.0f + 2800.0f * lEnv) * filterSweeper;
            leadDry = leadFilter.processLowpass(0.5f * (saw1 + saw2), lCut, 1.2f, sr) *
                      lEnv * 0.22f * sidechainGain;
        }

        // Ping-pong delay send for arp + lead
        const float wetL = delayL[delayWriteIdx];
        const float wetR = delayR[delayWriteIdx];
        const float send = arpDry * 0.70f + leadDry * 0.55f;
        delayL[delayWriteIdx] = send * 0.55f + wetR * 0.42f;
        delayR[delayWriteIdx] = wetL * 0.42f;
        delayWriteIdx = (delayWriteIdx + 1u) % delayLen;

        // Build riser sweep right before drops
        float riser = 0.0f;
        if (phase == TrackPhase::Build && normProgress > 0.24) {
            const float u = static_cast<float>((normProgress - 0.24) / 0.04);
            riser = riserFilter.processHighpass(nextNoise(rng), 400.0f + 3500.0f * u, 2.2f, sr) * u * 0.14f;
        } else if (phase == TrackPhase::Build2 && normProgress > 0.74) {
            const float u = static_cast<float>((normProgress - 0.74) / 0.04);
            riser = riserFilter.processHighpass(nextNoise(rng), 500.0f + 4200.0f * u, 2.4f, sr) * u * 0.16f;
        }

        // Fade-in (50ms) and fade-out (2.5s) envelope
        float masterEnv = 1.0f;
        if (tSec < 0.05) {
            masterEnv = static_cast<float>(tSec / 0.05);
        } else if (tSec > static_cast<double>(desc.durationSec) - 2.5) {
            const double rem = static_cast<double>(desc.durationSec) - tSec;
            masterEnv = std::clamp(static_cast<float>(rem / 2.5), 0.0f, 1.0f);
        }

        const float energyScale = 0.75f + 0.25f * std::clamp(sectionEnergy, 0.2f, 1.1f);
        const float mixL = (drumL + bassMix + padL + arpDry * 0.85f + leadDry * 1.05f + wetL * 0.55f + riser) *
                           energyScale * masterEnv;
        const float mixR = (drumR + bassMix + padR + arpDry * 1.15f + leadDry * 0.95f + wetR * 0.55f + riser) *
                           energyScale * masterEnv;

        outStereoInterleaved[frame * 2u] = std::tanh(mixL);
        outStereoInterleaved[frame * 2u + 1u] = std::tanh(mixR);
    }

    return true;
}

bool SynthTrackGenerator::ensureCachedWav(SynthTrackId id,
                                          const std::string& cacheDir,
                                          std::string& outWavPath) {
    outWavPath.clear();
    if (cacheDir.empty()) {
        return false;
    }

    const SynthTrackDescriptor desc = getDescriptor(id);
    const std::size_t expectedFrames = static_cast<std::size_t>(
        std::llround(static_cast<double>(desc.durationSec) * kDefaultSampleRateHz));

    std::error_code ec;
    const std::filesystem::path tracksDir = std::filesystem::path(cacheDir) / "tracks";
    std::filesystem::create_directories(tracksDir, ec);
    if (ec) {
        return false;
    }

    const std::filesystem::path finalPath = tracksDir / (std::string(desc.idHash) + ".wav");
    if (isValidCachedFloatWav(finalPath.string(), expectedFrames, kDefaultSampleRateHz)) {
        outWavPath = finalPath.string();
        return true;
    }

    std::vector<float> stereoPcm;
    if (!synthesizeTrackToPcm(id, stereoPcm, kDefaultSampleRateHz) || stereoPcm.empty()) {
        return false;
    }

    const uint32_t dataBytes = static_cast<uint32_t>(stereoPcm.size() * sizeof(float));
    std::array<uint8_t, 44> header{};
    std::memcpy(header.data(), "RIFF", 4);
    writeLeUint32(header.data() + 4, 36u + dataBytes);
    std::memcpy(header.data() + 8, "WAVE", 4);
    std::memcpy(header.data() + 12, "fmt ", 4);
    writeLeUint32(header.data() + 16, 16u);  // PCM/IEEE fmt chunk size
    writeLeUint16(header.data() + 20, 3u);   // IEEE_FLOAT
    writeLeUint16(header.data() + 22, 2u);   // Stereo
    writeLeUint32(header.data() + 24, static_cast<uint32_t>(kDefaultSampleRateHz));
    writeLeUint32(header.data() + 28, static_cast<uint32_t>(kDefaultSampleRateHz) * 8u);
    writeLeUint16(header.data() + 32, 8u);   // Block align (2 * 4 bytes)
    writeLeUint16(header.data() + 34, 32u);  // Bits per sample
    std::memcpy(header.data() + 36, "data", 4);
    writeLeUint32(header.data() + 40, dataBytes);

    const std::filesystem::path tmpPath = tracksDir / (std::string(desc.idHash) + ".wav.tmp");
    FILE* fp = std::fopen(tmpPath.string().c_str(), "wb");
    if (!fp) {
        return false;
    }
    const bool hdrOk = std::fwrite(header.data(), 1, header.size(), fp) == header.size();
    const bool dataOk = std::fwrite(stereoPcm.data(), sizeof(float), stereoPcm.size(), fp) == stereoPcm.size();
    const int flushRes = std::fflush(fp);
    const int closeRes = std::fclose(fp);
    if (!hdrOk || !dataOk || flushRes != 0 || closeRes != 0) {
        std::filesystem::remove(tmpPath, ec);
        return false;
    }

    std::filesystem::rename(tmpPath, finalPath, ec);
    if (ec) {
        std::filesystem::remove(finalPath, ec);
        ec.clear();
        std::filesystem::rename(tmpPath, finalPath, ec);
        if (ec) {
            std::filesystem::remove(tmpPath, ec);
            return false;
        }
    }

    outWavPath = finalPath.string();
    return true;
}

}  // namespace neon
