#include "gameplay/Catalog.hpp"

#include <algorithm>
#include <cmath>

namespace neon {

namespace {

constexpr glm::vec4 rgbaFromHex(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) noexcept {
    return glm::vec4(static_cast<float>(r) / 255.0f,
                     static_cast<float>(g) / 255.0f,
                     static_cast<float>(b) / 255.0f,
                     static_cast<float>(a) / 255.0f);
}

glm::vec4 hsvToRgba(float h, float s, float v) noexcept {
    const float hue = h - std::floor(h);
    const float sat = std::clamp(s, 0.0f, 1.0f);
    const float val = std::clamp(v, 0.0f, 1.0f);
    const float h6 = hue * 6.0f;
    const float sector = std::floor(h6);
    const float frac = h6 - sector;
    const float p = val * (1.0f - sat);
    const float q = val * (1.0f - sat * frac);
    const float t = val * (1.0f - sat * (1.0f - frac));

    switch (static_cast<int>(sector) % 6) {
        case 0: return glm::vec4(val, t, p, 1.0f);
        case 1: return glm::vec4(q, val, p, 1.0f);
        case 2: return glm::vec4(p, val, t, 1.0f);
        case 3: return glm::vec4(p, q, val, 1.0f);
        case 4: return glm::vec4(t, p, val, 1.0f);
        default: return glm::vec4(val, p, q, 1.0f);
    }
}

const std::array<VehicleSpec, Catalog::kVehicleCount> kVehicles = {{
    VehicleSpec{
        .id = VehicleId::Vector84,
        .stringId = "vector84",
        .displayName = "Vector-84",
        .description =
            "Classic 80s wedge supercar with louvered rear deck, pop-up slits, and full-width tail bar.",
        .unlockCost = 0,
        .isHoverbike = false,
    },
    VehicleSpec{
        .id = VehicleId::ApexV8,
        .stringId = "apex_v8",
        .displayName = "Apex V8",
        .description =
            "Cyber muscle car armed with wide flared fenders, glowing intake blower, and twin thrusters.",
        .unlockCost = 1500,
        .isHoverbike = false,
    },
    VehicleSpec{
        .id = VehicleId::PulseX,
        .stringId = "pulse_x",
        .displayName = "Pulse-X",
        .description =
            "Futuristic leaning hoverbike riding twin plasma glow rings with razor canopy and +/-28 deg banking.",
        .unlockCost = 3000,
        .isHoverbike = true,
    },
    VehicleSpec{
        .id = VehicleId::HyperionGT,
        .stringId = "hyperion_gt",
        .displayName = "Hyperion GT",
        .description =
            "Endgame neon hypercar featuring an active Overdrive split wing, hex wheel rims, and triple light blades.",
        .unlockCost = 4800,
        .isHoverbike = false,
    },
}};

const std::array<MapSpec, Catalog::kMapCount> kMaps = {{
    MapSpec{
        .id = MapId::OutrunSunset,
        .stringId = "outrun_sunset",
        .displayName = "Outrun Sunset Highway",
        .description =
            "Segmented retro horizon sun, 32-band equalizer skyline, wireframe ridges, and neon palms.",
        .unlockCost = 0,
    },
    MapSpec{
        .id = MapId::CyberpunkMetropolis,
        .stringId = "cyberpunk_metropolis",
        .displayName = "Cyberpunk Metropolis",
        .description =
            "Towering dark skyscrapers acting as 32-band FFT spectrum analyzers beneath glowing highway arches.",
        .unlockCost = 1200,
    },
    MapSpec{
        .id = MapId::VaporwaveOcean,
        .stringId = "vaporwave_ocean",
        .displayName = "Vaporwave Ocean Grid",
        .description =
            "Reflective audio-rippled grid ocean surrounded by orbiting wireframe geometric monoliths.",
        .unlockCost = 2200,
    },
    MapSpec{
        .id = MapId::HyperspaceTunnel,
        .stringId = "hyperspace_tunnel",
        .displayName = "Neon Hyperspace Tunnel",
        .description =
            "Enclosed octagonal laser rib-tunnel pulsing in sequential beat-drop warp waves.",
        .unlockCost = 3500,
    },
    MapSpec{
        .id = MapId::OrbitalSpaceRing,
        .stringId = "orbital_space_ring",
        .displayName = "Orbital Space Ring",
        .description =
            "Elevated transparent glass highway suspended in deep starfield space inside rotating orbital rings.",
        .unlockCost = 5000,
    },
}};

const std::array<PaletteSpec, Catalog::kPaletteCount> kPalettes = {{
    PaletteSpec{
        .id = PaletteId::OutrunClassic,
        .stringId = "outrun_classic",
        .displayName = "Outrun Classic",
        .primaryColor = rgbaFromHex(0xFF, 0x00, 0x7F),
        .secondaryColor = rgbaFromHex(0x00, 0xF0, 0xFF),
        .unlockCost = 0,
        .isPrismatic = false,
    },
    PaletteSpec{
        .id = PaletteId::SolarFlare,
        .stringId = "solar_flare",
        .displayName = "Solar Flare",
        .primaryColor = rgbaFromHex(0xFF, 0x5E, 0x00),
        .secondaryColor = rgbaFromHex(0xFF, 0xD5, 0x00),
        .unlockCost = 400,
        .isPrismatic = false,
    },
    PaletteSpec{
        .id = PaletteId::MatrixPulse,
        .stringId = "matrix_pulse",
        .displayName = "Matrix Pulse",
        .primaryColor = rgbaFromHex(0x00, 0xFF, 0x66),
        .secondaryColor = rgbaFromHex(0x00, 0x55, 0x22),
        .unlockCost = 600,
        .isPrismatic = false,
    },
    PaletteSpec{
        .id = PaletteId::Ultraviolet,
        .stringId = "ultraviolet",
        .displayName = "Ultraviolet",
        .primaryColor = rgbaFromHex(0x9D, 0x00, 0xFF),
        .secondaryColor = rgbaFromHex(0x38, 0xB6, 0xFF),
        .unlockCost = 800,
        .isPrismatic = false,
    },
    PaletteSpec{
        .id = PaletteId::CrimsonOverdrive,
        .stringId = "crimson_overdrive",
        .displayName = "Crimson Overdrive",
        .primaryColor = rgbaFromHex(0xFF, 0x00, 0x33),
        .secondaryColor = rgbaFromHex(0xF0, 0xF8, 0xFF),
        .unlockCost = 1000,
        .isPrismatic = false,
    },
    PaletteSpec{
        .id = PaletteId::PrismaticSynth,
        .stringId = "prismatic_synth",
        .displayName = "Prismatic Synth",
        .primaryColor = glm::vec4(1.0f, 0.06f, 0.06f, 1.0f),
        .secondaryColor = glm::vec4(0.10f, 1.0f, 0.568f, 1.0f),
        .unlockCost = 2000,
        .isPrismatic = true,
    },
}};

const std::array<VehicleVisualColors, Catalog::kVehicleCount> kDefaultVehicleColors = {{
    // Vector-84: Midnight navy body + Hot Magenta trim + Electric Cyan rims & trail
    VehicleVisualColors{
        .body = rgbaFromHex(0x16, 0x19, 0x30),
        .trim = rgbaFromHex(0xFF, 0x00, 0x7F),
        .rim = rgbaFromHex(0x00, 0xF0, 0xFF),
        .trail = rgbaFromHex(0x00, 0xF0, 0xFF),
    },
    // Apex V8: Dark gunmetal body + Sunset Orange trim + Laser Gold blower/rims & trail
    VehicleVisualColors{
        .body = rgbaFromHex(0x18, 0x15, 0x22),
        .trim = rgbaFromHex(0xFF, 0x5E, 0x00),
        .rim = rgbaFromHex(0xFF, 0xD5, 0x00),
        .trail = rgbaFromHex(0xFF, 0x8C, 0x1A),
    },
    // Pulse-X: Deep aerospace obsidian + Electric Cyan trim + Ultraviolet plasma ring + cyan ribbon
    VehicleVisualColors{
        .body = rgbaFromHex(0x0D, 0x18, 0x29),
        .trim = rgbaFromHex(0x00, 0xF0, 0xFF),
        .rim = rgbaFromHex(0x9D, 0x00, 0xFF),
        .trail = rgbaFromHex(0x38, 0xF5, 0xFF),
    },
    // Hyperion GT: Carbon stealth + Electric Violet wing accent + Ice Blue hex rims + Stark White dual trail
    VehicleVisualColors{
        .body = rgbaFromHex(0x0E, 0x0E, 0x18),
        .trim = rgbaFromHex(0xC2, 0x1A, 0xFF),
        .rim = rgbaFromHex(0x38, 0xB6, 0xFF),
        .trail = rgbaFromHex(0xF0, 0xF8, 0xFF),
    },
}};

std::size_t safeIndex(uint8_t raw, std::size_t count) noexcept {
    const std::size_t idx = static_cast<std::size_t>(raw);
    return (idx < count) ? idx : 0u;
}

}  // namespace

VehicleSpec Catalog::getVehicle(VehicleId id) const noexcept {
    return vehicle(id);
}

MapSpec Catalog::getMap(MapId id) const noexcept {
    return map(id);
}

PaletteSpec Catalog::getPalette(PaletteId id) const noexcept {
    return palette(id);
}

const VehicleSpec& Catalog::vehicle(VehicleId id) noexcept {
    return kVehicles[safeIndex(static_cast<uint8_t>(id), kVehicleCount)];
}

const MapSpec& Catalog::map(MapId id) noexcept {
    return kMaps[safeIndex(static_cast<uint8_t>(id), kMapCount)];
}

const PaletteSpec& Catalog::palette(PaletteId id) noexcept {
    return kPalettes[safeIndex(static_cast<uint8_t>(id), kPaletteCount)];
}

const std::array<VehicleSpec, Catalog::kVehicleCount>& Catalog::vehicles() noexcept {
    return kVehicles;
}

const std::array<MapSpec, Catalog::kMapCount>& Catalog::maps() noexcept {
    return kMaps;
}

const std::array<PaletteSpec, Catalog::kPaletteCount>& Catalog::palettes() noexcept {
    return kPalettes;
}

std::optional<VehicleId> Catalog::findVehicleByStringId(std::string_view stringId) noexcept {
    for (const auto& spec : kVehicles) {
        if (stringId == spec.stringId) {
            return spec.id;
        }
    }
    return std::nullopt;
}

std::optional<MapId> Catalog::findMapByStringId(std::string_view stringId) noexcept {
    for (const auto& spec : kMaps) {
        if (stringId == spec.stringId) {
            return spec.id;
        }
    }
    return std::nullopt;
}

std::optional<PaletteId> Catalog::findPaletteByStringId(std::string_view stringId) noexcept {
    for (const auto& spec : kPalettes) {
        if (stringId == spec.stringId) {
            return spec.id;
        }
    }
    return std::nullopt;
}

PaletteColors Catalog::resolvePaletteColors(PaletteId id,
                                            float elapsedTimeSec,
                                            float bpm) noexcept {
    const PaletteSpec& spec = palette(id);
    if (!spec.isPrismatic) {
        return PaletteColors{spec.primaryColor, spec.secondaryColor};
    }

    const float safeTime = std::isfinite(elapsedTimeSec) ? std::max(0.0f, elapsedTimeSec) : 0.0f;
    const float safeBpm =
        (std::isfinite(bpm) && bpm > 0.0f) ? std::clamp(bpm, 40.0f, 240.0f) : 120.0f;
    const float beats = safeTime * (safeBpm / 60.0f);

    // One full rainbow rotation every 8 beats (2 bars of 4/4), keeping vibrant neon contrast.
    const float primaryHue = std::fmod(beats * 0.125f, 1.0f);
    const float secondaryHue = std::fmod(primaryHue + 0.42f, 1.0f);

    return PaletteColors{
        .primary = hsvToRgba(primaryHue, 0.94f, 1.0f),
        .secondary = hsvToRgba(secondaryHue, 0.90f, 1.0f),
    };
}

VehicleVisualColors Catalog::defaultVehicleColors(VehicleId id) noexcept {
    return kDefaultVehicleColors[safeIndex(static_cast<uint8_t>(id), kVehicleCount)];
}

}  // namespace neon
