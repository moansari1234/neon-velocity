#pragma once

#include "render/MeshData.hpp"

#include <array>
#include <cstdint>

namespace neon {

/// Procedural Vector-84 retro supercar split into chassis and reusable wheel mesh.
struct VehicleMeshes {
    MeshData chassis;
    MeshData wheel;
    std::array<glm::vec3, 4> wheelOffsets{};
};

/// Procedural mesh generator for road ribbon, horizon sky quad, starter vehicle,
/// and (in Phases 3-4) remaining vehicles, orbs, obstacles, and 5 map environments.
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

    /// Builds the Vector-84 starter supercar (wedge silhouette, louvered rear window,
    /// full-width taillight bar, headlight slits, side neon trim, and 4 wheel offsets).
    static VehicleMeshes buildVector84();

    /// Builds a full-screen NDC quad for procedural synthwave sky + segmented sun rendering.
    static MeshData buildFullscreenQuad();

    // Phase 3 & 4 procedural builders (stubs declared for upcoming phases)
    static MeshData buildBeatOrb();
    static MeshData buildObstacleBarrier();
    static VehicleMeshes buildApexV8();
    static VehicleMeshes buildPulseX();
    static VehicleMeshes buildHyperionGT();
};

}  // namespace neon
