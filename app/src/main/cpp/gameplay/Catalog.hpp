#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace neon {

/// Unlockable vehicle roster (Section 6.3).
enum class VehicleId : uint8_t {
    Vector84 = 0,  // Free starter
    ApexV8,        // 1,500 Credits
    PulseX,        // 3,000 Credits
    HyperionGT     // 4,800 Credits
};

/// Unlockable audio-reactive 3D environments (Section 6.1).
enum class MapId : uint8_t {
    OutrunSunset = 0,  // Free default
    CyberpunkMetropolis,
    VaporwaveOcean,
    HyperspaceTunnel,
    OrbitalSpaceRing
};

/// Unlockable synthwave color themes (Section 6.2).
enum class PaletteId : uint8_t {
    OutrunClassic = 0,
    SolarFlare,
    MatrixPulse,
    Ultraviolet,
    CrimsonOverdrive,
    PrismaticSynth
};

struct VehicleSpec {
    VehicleId id = VehicleId::Vector84;
    const char* stringId = "vector84";
    const char* displayName = "Vector-84";
    const char* description = "";
    uint32_t unlockCost = 0;
    bool isHoverbike = false;
};

struct MapSpec {
    MapId id = MapId::OutrunSunset;
    const char* stringId = "outrun_sunset";
    const char* displayName = "Outrun Sunset Highway";
    const char* description = "";
    uint32_t unlockCost = 0;
};

struct PaletteSpec {
    PaletteId id = PaletteId::OutrunClassic;
    const char* stringId = "outrun_classic";
    const char* displayName = "Outrun Classic";
    glm::vec4 primaryColor{1.0f, 0.0f, 0.498f, 1.0f};
    glm::vec4 secondaryColor{0.0f, 0.941f, 1.0f, 1.0f};
    uint32_t unlockCost = 0;
    bool isPrismatic = false;
};

/// Stub interface for Phase 4 static content catalog lookups.
class Catalog {
public:
    static constexpr std::size_t kVehicleCount = 4;
    static constexpr std::size_t kMapCount = 5;
    static constexpr std::size_t kPaletteCount = 6;

    virtual ~Catalog() = default;

    virtual VehicleSpec getVehicle(VehicleId id) const noexcept = 0;
    virtual MapSpec getMap(MapId id) const noexcept = 0;
    virtual PaletteSpec getPalette(PaletteId id) const noexcept = 0;
};

}  // namespace neon
