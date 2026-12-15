#pragma once

#include "gameplay/Catalog.hpp"
#include "render/MeshData.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace neon {

/// Procedural vehicle split into chassis, wheel/plasma sub-mesh, and optional active wing.
struct VehicleMeshes {
    MeshData chassis;
    MeshData wheel;               // Wheel mesh (4x cars) or hovering plasma glow ring (2x Pulse-X)
    MeshData activeWing;          // Optional elevating split rear wing sub-mesh (Hyperion GT)
    std::array<glm::vec3, 4> wheelOffsets{};
    uint32_t wheelCount = 4;      // 4 wheels for cars, 2 plasma rings for Pulse-X
    bool isHoverbike = false;     // True for Pulse-X (steep ±28 deg banking, hover ring glow)
    glm::vec3 activeWingRestOffset{0.0f};
    glm::vec3 activeWingOverdriveOffset{0.0f, 0.28f, 0.06f};
    float activeWingOverdrivePitchDeg = -14.0f;
};

/// Static GPU-ready placement for an instanced repeating map corridor prop.
/// Memory layout matches EntityInstanceData (48 bytes = 3 x vec4) for direct VBO upload.
struct alignas(16) MapPropPlacement {
    glm::vec4 posScale{0.0f};  // xyz: base anchor (x, y, phaseZ in [0, corridorSpanZ)), w: scale
    glm::vec4 color{1.0f};     // rgb: optional tint override, a: emissive scale
    glm::vec4 extra{0.0f};     // x: yawRad, y: fftBandIndex [0..31], z: propRole/phase, w: flags
};

/// Procedural audio-reactive 3D environment meshes and prop placements for a Map.
struct MapMeshes {
    MapId mapId = MapId::OutrunSunset;
    MeshData backdropMesh;        // World backdrop (mountains / cyber skyline / ocean / tunnel shell / planet+stars)
    MeshData secondaryMesh;       // Secondary hero geometry (32-band EQ / orbiting monoliths / conduits / outer rings)
    MeshData corridorPropMesh;    // Instanced repeating prop (palms / skyscrapers / monoliths / tunnel ribs / orbital rings)
    MeshData corridorAuxPropMesh; // Optional second instanced prop (mountain chunks / overhead arches / inner gyro rings)
    std::vector<MapPropPlacement> corridorPlacements;
    std::vector<MapPropPlacement> corridorAuxPlacements;
    float corridorSpanZ = 232.0f;
    bool roadTransparent = false; // True for Orbital Space Ring elevated glass/neon road
    bool hasSkySun = true;        // Controls Outrun segmented sun rendering in sky pass
};

/// Procedural mesh generator for road ribbon, horizon sky quad, beat entities,
/// all 4 vehicles, and all 5 audio-reactive map environments.
class ProceduralMeshBuilder {
public:
    static constexpr float kLaneWidth = 3.2f;
    static constexpr float kRoadSurfaceHalfWidth = 4.8f;  // 3 * 3.2 / 2
    static constexpr float kRailWidth = 0.6f;
    static constexpr float kRoadZStart = 12.0f;
    static constexpr float kRoadZEnd = -220.0f;
    static constexpr uint32_t kRoadSegments = 120;

    /// Builds the 3-lane curved-capable highway ribbon with raised glowing side rails.
    static MeshData buildRoadRibbon();

    /// Builds a full-screen NDC quad for procedural synthwave sky rendering.
    static MeshData buildFullscreenQuad();

    /// Builds collectible Beat Orb diamond (20-40 tris) and Hazard Obstacle Barrier.
    static MeshData buildBeatOrb();
    static MeshData buildObstacleBarrier();

    /// Builds all 4 procedural vehicles (implemented in render/meshes/VehicleMeshes.cpp).
    static VehicleMeshes buildVector84();
    static VehicleMeshes buildApexV8();
    static VehicleMeshes buildPulseX();
    static VehicleMeshes buildHyperionGT();
    static VehicleMeshes buildVehicle(VehicleId id);

    /// Builds all 5 audio-reactive map environments (MapMeshesA.cpp & MapMeshesB.cpp).
    static MapMeshes buildOutrunSunsetMap();
    static MapMeshes buildCyberpunkMetropolisMap();
    static MapMeshes buildVaporwaveOceanMap();
    static MapMeshes buildHyperspaceTunnelMap();
    static MapMeshes buildOrbitalSpaceRingMap();
    static MapMeshes buildMapEnvironment(MapId id);
};

}  // namespace neon
