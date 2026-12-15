#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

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
    glm::vec4 primaryColor{1.0f, 0.0f, 127.0f / 255.0f, 1.0f};
    glm::vec4 secondaryColor{0.0f, 240.0f / 255.0f, 1.0f, 1.0f};
    uint32_t unlockCost = 0;
    bool isPrismatic = false;
};

/// Resolved per-frame primary and secondary neon palette colors.
struct PaletteColors {
    glm::vec4 primary{1.0f, 0.0f, 127.0f / 255.0f, 1.0f};
    glm::vec4 secondary{0.0f, 240.0f / 255.0f, 1.0f, 1.0f};
};

/// Default per-vehicle visual color slots matching HANDOFF.md Section 6.3.
struct VehicleVisualColors {
    glm::vec4 body{0.086f, 0.098f, 0.188f, 1.0f};
    glm::vec4 trim{1.0f, 0.0f, 127.0f / 255.0f, 1.0f};
    glm::vec4 rim{0.0f, 240.0f / 255.0f, 1.0f, 1.0f};
    glm::vec4 trail{0.0f, 240.0f / 255.0f, 1.0f, 1.0f};
};

/// Static content catalog for all 4 vehicles, 5 maps, and 6 neon color palettes.
class Catalog {
public:
    static constexpr std::size_t kVehicleCount = 4;
    static constexpr std::size_t kMapCount = 5;
    static constexpr std::size_t kPaletteCount = 6;

    virtual ~Catalog() = default;

    virtual VehicleSpec getVehicle(VehicleId id) const noexcept;
    virtual MapSpec getMap(MapId id) const noexcept;
    virtual PaletteSpec getPalette(PaletteId id) const noexcept;

    static const VehicleSpec& vehicle(VehicleId id) noexcept;
    static const MapSpec& map(MapId id) noexcept;
    static const PaletteSpec& palette(PaletteId id) noexcept;

    static const std::array<VehicleSpec, kVehicleCount>& vehicles() noexcept;
    static const std::array<MapSpec, kMapCount>& maps() noexcept;
    static const std::array<PaletteSpec, kPaletteCount>& palettes() noexcept;

    static std::optional<VehicleId> findVehicleByStringId(std::string_view stringId) noexcept;
    static std::optional<MapId> findMapByStringId(std::string_view stringId) noexcept;
    static std::optional<PaletteId> findPaletteByStringId(std::string_view stringId) noexcept;

    /// Resolves primary/secondary neon colors without heap allocations.
    /// For PrismaticSynth, performs smooth HSV-to-RGB rainbow cycling synced to BPM.
    static PaletteColors resolvePaletteColors(PaletteId id,
                                              float elapsedTimeSec,
                                              float bpm) noexcept;

    static VehicleVisualColors defaultVehicleColors(VehicleId id) noexcept;
};

}  // namespace neon
