#include "render/ProceduralMeshBuilder.hpp"
#include "render/meshes/MeshPrimitives.hpp"

#include <array>
#include <cmath>

namespace neon {

MeshData ProceduralMeshBuilder::buildRoadRibbon() {
    MeshData road;
    const uint32_t rings = kRoadSegments + 1;
    // Cross-section points per longitudinal ring:
    // 0: left rail outer bottom  (-5.4, 0.0)
    // 1: left rail outer top     (-5.4, 0.24)
    // 2: left rail inner top     (-4.8, 0.24)
    // 3: road left edge          (-4.8, 0.0)
    // 4: road center             ( 0.0, 0.0)
    // 5: road right edge         (+4.8, 0.0)
    // 6: right rail inner top    (+4.8, 0.24)
    // 7: right rail outer top    (+5.4, 0.24)
    // 8: right rail outer bottom (+5.4, 0.0)
    struct ProfileSample {
        float x;
        float y;
        glm::vec3 normal;
        float u;
        float emissive;
    };

    const float outerX = kRoadSurfaceHalfWidth + kRailWidth;  // 5.4
    const float edgeX = kRoadSurfaceHalfWidth;                // 4.8
    constexpr float kRailHeight = 0.24f;

    const std::array<ProfileSample, 9> profile = {{
        {-outerX, 0.0f, {-1.0f, 0.2f, 0.0f}, 0.00f, 0.95f},
        {-outerX, kRailHeight, {-0.5f, 0.85f, 0.0f}, 0.03f, 1.15f},
        {-edgeX, kRailHeight, {0.5f, 0.85f, 0.0f}, 0.06f, 1.15f},
        {-edgeX, 0.0f, {0.0f, 1.0f, 0.0f}, 0.10f, 0.00f},
        {0.0f, 0.0f, {0.0f, 1.0f, 0.0f}, 0.50f, 0.00f},
        {edgeX, 0.0f, {0.0f, 1.0f, 0.0f}, 0.90f, 0.00f},
        {edgeX, kRailHeight, {-0.5f, 0.85f, 0.0f}, 0.94f, 1.15f},
        {outerX, kRailHeight, {0.5f, 0.85f, 0.0f}, 0.97f, 1.15f},
        {outerX, 0.0f, {1.0f, 0.2f, 0.0f}, 1.00f, 0.95f},
    }};

    constexpr uint32_t kCols = static_cast<uint32_t>(profile.size());
    road.vertices.reserve(rings * kCols);
    road.indices.reserve(kRoadSegments * (kCols - 1) * 6);

    for (uint32_t r = 0; r < rings; ++r) {
        const float t = static_cast<float>(r) / static_cast<float>(kRoadSegments);
        const float z = kRoadZStart + (kRoadZEnd - kRoadZStart) * t;
        for (uint32_t c = 0; c < kCols; ++c) {
            road.vertices.push_back(Vertex{
                glm::vec3(profile[c].x, profile[c].y, z),
                mesh_prim::safeNormalize(profile[c].normal),
                glm::vec2(profile[c].u, t * 40.0f),
                profile[c].emissive,
            });
        }
    }

    for (uint32_t r = 0; r < kRoadSegments; ++r) {
        for (uint32_t c = 0; c < kCols - 1; ++c) {
            const uint32_t i0 = r * kCols + c;
            const uint32_t i1 = i0 + 1;
            const uint32_t i2 = (r + 1) * kCols + c;
            const uint32_t i3 = i2 + 1;

            road.indices.push_back(i0);
            road.indices.push_back(i1);
            road.indices.push_back(i3);

            road.indices.push_back(i0);
            road.indices.push_back(i3);
            road.indices.push_back(i2);
        }
    }

    return road;
}

MeshData ProceduralMeshBuilder::buildFullscreenQuad() {
    MeshData quad;
    quad.vertices = {
        Vertex{{-1.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, 0.0f},
        Vertex{{1.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}, 0.0f},
        Vertex{{1.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}, 0.0f},
        Vertex{{-1.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, 0.0f},
    };
    quad.indices = {0, 1, 2, 0, 2, 3};
    return quad;
}

MeshData ProceduralMeshBuilder::buildBeatOrb() {
    MeshData orb;
    // 24-triangle diamond orb (20..40 tri budget):
    // 8-triangle inner octahedral crystal core (emissiveMask = 2.0f -> bright white core)
    // + 16-triangle faceted equatorial neon energy ring (emissiveMask = 1.35f -> outer neon aura)
    const glm::vec3 top(0.0f, 0.72f, 0.0f);
    const glm::vec3 bot(0.0f, -0.72f, 0.0f);
    const std::array<glm::vec3, 4> coreRing = {{
        {0.0f, 0.0f, 0.44f},
        {0.44f, 0.0f, 0.0f},
        {0.0f, 0.0f, -0.44f},
        {-0.44f, 0.0f, 0.0f},
    }};
    for (std::size_t i = 0; i < 4; ++i) {
        const glm::vec3& a = coreRing[i];
        const glm::vec3& b = coreRing[(i + 1u) % 4u];
        mesh_prim::appendTriAuto(orb, a, b, top, 2.0f);
        mesh_prim::appendTriAuto(orb, b, a, bot, 2.0f);
    }

    constexpr int32_t kSegs = 8;
    constexpr float kOuterR = 0.66f;
    constexpr float kHalfH = 0.14f;
    for (int32_t i = 0; i < kSegs; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(kSegs)) * mesh_prim::kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(kSegs)) * mesh_prim::kTwoPi;
        const glm::vec3 p0b(kOuterR * std::cos(a0), -kHalfH, kOuterR * std::sin(a0));
        const glm::vec3 p1b(kOuterR * std::cos(a1), -kHalfH, kOuterR * std::sin(a1));
        const glm::vec3 p1t(kOuterR * 0.92f * std::cos(a1), kHalfH, kOuterR * 0.92f * std::sin(a1));
        const glm::vec3 p0t(kOuterR * 0.92f * std::cos(a0), kHalfH, kOuterR * 0.92f * std::sin(a0));
        const glm::vec3 n = mesh_prim::safeNormalize(
            glm::vec3(std::cos(0.5f * (a0 + a1)), 0.15f, std::sin(0.5f * (a0 + a1))));
        mesh_prim::appendQuad(orb, p0b, p1b, p1t, p0t, n, 1.35f);
    }
    return orb;
}

MeshData ProceduralMeshBuilder::buildObstacleBarrier() {
    MeshData obs;
    // Distinct red/amber chevron hazard barrier spanning 1 lane: width = 2.6f, height = 1.6f
    mesh_prim::appendBox(obs, {-1.30f, 0.00f, -0.34f}, {1.30f, 0.18f, 0.34f}, 0.0f);
    mesh_prim::appendBox(obs, {-1.30f, 0.18f, -0.28f}, {-0.96f, 1.60f, 0.28f}, 0.0f);
    mesh_prim::appendBox(obs, {0.96f, 0.18f, -0.28f}, {1.30f, 1.60f, 0.28f}, 0.0f);
    mesh_prim::appendBox(obs, {-1.26f, 1.42f, -0.22f}, {1.26f, 1.60f, 0.22f}, 0.0f);

    // Emissive warning side trim strips & twin horizontal hazard beams
    mesh_prim::appendBox(obs, {-1.32f, 0.22f, -0.30f}, {-1.24f, 1.56f, 0.30f}, 1.55f);
    mesh_prim::appendBox(obs, {1.24f, 0.22f, -0.30f}, {1.32f, 1.56f, 0.30f}, 1.55f);
    mesh_prim::appendBox(obs, {-0.98f, 0.44f, -0.14f}, {0.98f, 0.62f, 0.14f}, 1.80f);
    mesh_prim::appendBox(obs, {-0.98f, 1.02f, -0.14f}, {0.98f, 1.20f, 0.14f}, 1.80f);

    // Center warning diamond emblem bridging the two beams
    const glm::vec3 dTop(0.0f, 1.32f, 0.0f);
    const glm::vec3 dBot(0.0f, 0.32f, 0.0f);
    const glm::vec3 dL(-0.34f, 0.82f, 0.0f);
    const glm::vec3 dR(0.34f, 0.82f, 0.0f);
    const glm::vec3 dF(0.0f, 0.82f, 0.24f);
    const glm::vec3 dB(0.0f, 0.82f, -0.24f);
    mesh_prim::appendTriAuto(obs, dL, dF, dTop, 1.95f);
    mesh_prim::appendTriAuto(obs, dF, dR, dTop, 1.95f);
    mesh_prim::appendTriAuto(obs, dR, dF, dBot, 1.95f);
    mesh_prim::appendTriAuto(obs, dF, dL, dBot, 1.95f);
    mesh_prim::appendTriAuto(obs, dR, dB, dTop, 1.95f);
    mesh_prim::appendTriAuto(obs, dB, dL, dTop, 1.95f);
    mesh_prim::appendTriAuto(obs, dL, dB, dBot, 1.95f);
    mesh_prim::appendTriAuto(obs, dB, dR, dBot, 1.95f);

    return obs;
}

MapMeshes ProceduralMeshBuilder::buildMapEnvironment(MapId id) {
    switch (id) {
        case MapId::OutrunSunset:
            return buildOutrunSunsetMap();
        case MapId::CyberpunkMetropolis:
            return buildCyberpunkMetropolisMap();
        case MapId::VaporwaveOcean:
            return buildVaporwaveOceanMap();
        case MapId::HyperspaceTunnel:
            return buildHyperspaceTunnelMap();
        case MapId::OrbitalSpaceRing:
            return buildOrbitalSpaceRingMap();
    }
    return buildOutrunSunsetMap();
}

}  // namespace neon
