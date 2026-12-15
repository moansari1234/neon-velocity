#include "render/ProceduralMeshBuilder.hpp"

#include <cmath>

namespace neon {

namespace {

constexpr float kPi = 3.14159265359f;

void appendQuad(MeshData& mesh,
                const glm::vec3& p0,
                const glm::vec3& p1,
                const glm::vec3& p2,
                const glm::vec3& p3,
                const glm::vec3& normal,
                float emissiveMask = 0.0f) {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 n = glm::normalize(normal);
    mesh.vertices.push_back(Vertex{p0, n, glm::vec2(0.0f, 0.0f), emissiveMask});
    mesh.vertices.push_back(Vertex{p1, n, glm::vec2(1.0f, 0.0f), emissiveMask});
    mesh.vertices.push_back(Vertex{p2, n, glm::vec2(1.0f, 1.0f), emissiveMask});
    mesh.vertices.push_back(Vertex{p3, n, glm::vec2(0.0f, 1.0f), emissiveMask});

    mesh.indices.push_back(base + 0);
    mesh.indices.push_back(base + 1);
    mesh.indices.push_back(base + 2);
    mesh.indices.push_back(base + 0);
    mesh.indices.push_back(base + 2);
    mesh.indices.push_back(base + 3);
}

void appendTri(MeshData& mesh,
               const glm::vec3& p0,
               const glm::vec3& p1,
               const glm::vec3& p2,
               const glm::vec3& normal,
               float emissiveMask = 0.0f) {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 n = glm::normalize(normal);
    mesh.vertices.push_back(Vertex{p0, n, glm::vec2(0.0f, 0.0f), emissiveMask});
    mesh.vertices.push_back(Vertex{p1, n, glm::vec2(1.0f, 0.0f), emissiveMask});
    mesh.vertices.push_back(Vertex{p2, n, glm::vec2(0.5f, 1.0f), emissiveMask});
    mesh.indices.push_back(base + 0);
    mesh.indices.push_back(base + 1);
    mesh.indices.push_back(base + 2);
}

void appendBox(MeshData& mesh,
               const glm::vec3& minP,
               const glm::vec3& maxP,
               float emissiveMask = 0.0f) {
    // Top (+Y)
    appendQuad(mesh,
               {minP.x, maxP.y, maxP.z},
               {maxP.x, maxP.y, maxP.z},
               {maxP.x, maxP.y, minP.z},
               {minP.x, maxP.y, minP.z},
               {0.0f, 1.0f, 0.0f},
               emissiveMask);
    // Bottom (-Y)
    appendQuad(mesh,
               {minP.x, minP.y, minP.z},
               {maxP.x, minP.y, minP.z},
               {maxP.x, minP.y, maxP.z},
               {minP.x, minP.y, maxP.z},
               {0.0f, -1.0f, 0.0f},
               emissiveMask);
    // Front (-Z)
    appendQuad(mesh,
               {maxP.x, minP.y, minP.z},
               {minP.x, minP.y, minP.z},
               {minP.x, maxP.y, minP.z},
               {maxP.x, maxP.y, minP.z},
               {0.0f, 0.0f, -1.0f},
               emissiveMask);
    // Rear (+Z)
    appendQuad(mesh,
               {minP.x, minP.y, maxP.z},
               {maxP.x, minP.y, maxP.z},
               {maxP.x, maxP.y, maxP.z},
               {minP.x, maxP.y, maxP.z},
               {0.0f, 0.0f, 1.0f},
               emissiveMask);
    // Left (-X)
    appendQuad(mesh,
               {minP.x, minP.y, minP.z},
               {minP.x, minP.y, maxP.z},
               {minP.x, maxP.y, maxP.z},
               {minP.x, maxP.y, minP.z},
               {-1.0f, 0.0f, 0.0f},
               emissiveMask);
    // Right (+X)
    appendQuad(mesh,
               {maxP.x, minP.y, maxP.z},
               {maxP.x, minP.y, minP.z},
               {maxP.x, maxP.y, minP.z},
               {maxP.x, maxP.y, maxP.z},
               {1.0f, 0.0f, 0.0f},
               emissiveMask);
}

glm::vec3 computeFaceNormal(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
    return glm::normalize(glm::cross(b - a, c - a));
}

MeshData buildWheelMesh(float radius, float width, int32_t segments) {
    MeshData wheel;
    const float halfW = width * 0.5f;
    const float rimRadius = radius * 0.62f;

    for (int32_t i = 0; i < segments; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segments)) * 2.0f * kPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * 2.0f * kPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        const glm::vec3 nOuter(0.0f, std::sin((a0 + a1) * 0.5f), std::cos((a0 + a1) * 0.5f));

        // Tire tread outer band
        appendQuad(wheel,
                   {-halfW, radius * s0, radius * c0},
                   {halfW, radius * s0, radius * c0},
                   {halfW, radius * s1, radius * c1},
                   {-halfW, radius * s1, radius * c1},
                   nOuter,
                   0.0f);

        // Outer neon rim ring on +X and -X wheel faces
        const float emissive = (i % 2 == 0) ? 1.0f : 0.72f;
        appendTri(wheel,
                  {halfW + 0.005f, 0.0f, 0.0f},
                  {halfW + 0.005f, rimRadius * s1, rimRadius * c1},
                  {halfW + 0.005f, rimRadius * s0, rimRadius * c0},
                  {1.0f, 0.0f, 0.0f},
                  emissive);
        appendTri(wheel,
                  {-halfW - 0.005f, 0.0f, 0.0f},
                  {-halfW - 0.005f, rimRadius * s0, rimRadius * c0},
                  {-halfW - 0.005f, rimRadius * s1, rimRadius * c1},
                  {-1.0f, 0.0f, 0.0f},
                  emissive);
    }
    return wheel;
}

}  // namespace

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
                glm::normalize(profile[c].normal),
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

VehicleMeshes ProceduralMeshBuilder::buildVector84() {
    VehicleMeshes result;
    MeshData& body = result.chassis;

    // 1. Lower sculpted chassis core (clears wheel height y >= 0.22)
    appendBox(body, {-0.96f, 0.22f, -2.05f}, {0.96f, 0.50f, 2.08f}, 0.0f);

    // 2. Wedge front hood sloping down from cabin cowl (z=-0.55, y=0.66) to nose (z=-2.24, y=0.34)
    const glm::vec3 hoodLF(-0.88f, 0.34f, -2.24f);
    const glm::vec3 hoodRF(0.88f, 0.34f, -2.24f);
    const glm::vec3 hoodLR(-0.92f, 0.66f, -0.55f);
    const glm::vec3 hoodRR(0.92f, 0.66f, -0.55f);
    const glm::vec3 hoodBotLF(-0.88f, 0.22f, -2.24f);
    const glm::vec3 hoodBotRF(0.88f, 0.22f, -2.24f);
    const glm::vec3 hoodBotLR(-0.94f, 0.22f, -0.55f);
    const glm::vec3 hoodBotRR(0.94f, 0.22f, -0.55f);

    appendQuad(body, hoodLF, hoodRF, hoodRR, hoodLR,
               computeFaceNormal(hoodLF, hoodRF, hoodRR), 0.0f);
    appendQuad(body, hoodBotRF, hoodBotLF, hoodLF, hoodRF, {0.0f, 0.0f, -1.0f}, 0.0f);
    appendQuad(body, hoodBotLF, hoodBotLR, hoodLR, hoodLF, {-1.0f, 0.0f, 0.0f}, 0.0f);
    appendQuad(body, hoodBotRR, hoodBotRF, hoodRF, hoodRR, {1.0f, 0.0f, 0.0f}, 0.0f);

    // 3. Raked cabin roof + windshield + side windows
    const glm::vec3 roofLF(-0.70f, 1.05f, 0.02f);
    const glm::vec3 roofRF(0.70f, 1.05f, 0.02f);
    const glm::vec3 roofLR(-0.72f, 1.05f, 0.64f);
    const glm::vec3 roofRR(0.72f, 1.05f, 0.64f);

    const glm::vec3 baseLF(-0.90f, 0.66f, -0.55f);
    const glm::vec3 baseRF(0.90f, 0.66f, -0.55f);
    const glm::vec3 baseLR(-0.94f, 0.66f, 0.72f);
    const glm::vec3 baseRR(0.94f, 0.66f, 0.72f);

    // Roof top
    appendQuad(body, roofLF, roofRF, roofRR, roofLR, {0.0f, 1.0f, 0.0f}, 0.0f);
    // Windshield
    appendQuad(body, baseLF, baseRF, roofRF, roofLF,
               computeFaceNormal(baseLF, baseRF, roofRF), 0.0f);
    // Side cabin windows
    appendQuad(body, baseLF, roofLF, roofLR, baseLR,
               computeFaceNormal(baseLF, roofLF, roofLR), 0.0f);
    appendQuad(body, baseRR, roofRR, roofRF, baseRF,
               computeFaceNormal(baseRR, roofRR, roofRF), 0.0f);

    // 4. Rear haunches + louvered rear deck sloping from roof rear (z=0.64, y=1.05) to tail (z=2.12, y=0.68)
    const glm::vec3 tailL(-0.96f, 0.68f, 2.12f);
    const glm::vec3 tailR(0.96f, 0.68f, 2.12f);
    appendQuad(body, roofLR, roofRR, tailR, tailL,
               computeFaceNormal(roofLR, roofRR, tailR), 0.0f);
    // Rear fenders left & right
    appendBox(body, {-0.98f, 0.48f, 0.70f}, {-0.72f, 0.70f, 2.14f}, 0.0f);
    appendBox(body, {0.72f, 0.48f, 0.70f}, {0.98f, 0.70f, 2.14f}, 0.0f);

    // 5 crisp retro louver slats on the rear decklid
    for (int i = 0; i < 5; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / 5.5f;
        const float z = 0.74f + t * 1.25f;
        const float y = 1.02f - t * 0.30f;
        const float halfW = 0.66f + t * 0.14f;
        appendBox(body, {-halfW, y - 0.02f, z - 0.04f}, {halfW, y + 0.025f, z + 0.05f}, 0.0f);
    }

    // 5. Rear low-profile wedge spoiler
    appendBox(body, {-0.96f, 0.76f, 1.96f}, {0.96f, 0.82f, 2.16f}, 0.0f);
    appendBox(body, {-0.84f, 0.68f, 2.02f}, {-0.74f, 0.76f, 2.14f}, 0.0f);
    appendBox(body, {0.74f, 0.68f, 2.02f}, {0.84f, 0.76f, 2.14f}, 0.0f);

    // 6. Emissive Neon Elements (emissiveMask = 1.0f):
    // Full-width horizontal tail light bar
    appendBox(body, {-0.92f, 0.46f, 2.09f}, {0.92f, 0.60f, 2.16f}, 1.0f);
    // Lower rear diffuser twin glow strips
    appendBox(body, {-0.62f, 0.25f, 2.09f}, {-0.26f, 0.32f, 2.15f}, 0.95f);
    appendBox(body, {0.26f, 0.25f, 2.09f}, {0.62f, 0.32f, 2.15f}, 0.95f);
    // Pop-up headlight slits at nose
    appendBox(body, {-0.80f, 0.36f, -2.25f}, {-0.40f, 0.42f, -2.14f}, 1.0f);
    appendBox(body, {0.40f, 0.36f, -2.25f}, {0.80f, 0.42f, -2.14f}, 1.0f);
    // Side skirt neon underglow trim
    appendBox(body, {-1.00f, 0.23f, -1.05f}, {-0.95f, 0.28f, 1.05f}, 1.0f);
    appendBox(body, {0.95f, 0.23f, -1.05f}, {1.00f, 0.28f, 1.05f}, 1.0f);

    // 7. Wheels (12 segments -> ~48 tris per wheel)
    result.wheel = buildWheelMesh(0.36f, 0.26f, 12);
    result.wheelOffsets = {{
        glm::vec3(-0.95f, 0.36f, -1.32f),  // Front Left
        glm::vec3(0.95f, 0.36f, -1.32f),   // Front Right
        glm::vec3(-0.97f, 0.36f, 1.32f),   // Rear Left
        glm::vec3(0.97f, 0.36f, 1.32f),    // Rear Right
    }};

    return result;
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
        appendTri(orb, a, b, top, computeFaceNormal(a, b, top), 2.0f);
        appendTri(orb, b, a, bot, computeFaceNormal(b, a, bot), 2.0f);
    }

    // Faceted 8-segment outer neon aura collar tilted slightly around Z for silhouette pop
    constexpr int32_t kSegs = 8;
    constexpr float kOuterR = 0.66f;
    constexpr float kHalfH = 0.14f;
    for (int32_t i = 0; i < kSegs; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(kSegs)) * 2.0f * kPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(kSegs)) * 2.0f * kPi;
        const glm::vec3 p0b(kOuterR * std::cos(a0), -kHalfH, kOuterR * std::sin(a0));
        const glm::vec3 p1b(kOuterR * std::cos(a1), -kHalfH, kOuterR * std::sin(a1));
        const glm::vec3 p1t(kOuterR * 0.92f * std::cos(a1), kHalfH, kOuterR * 0.92f * std::sin(a1));
        const glm::vec3 p0t(kOuterR * 0.92f * std::cos(a0), kHalfH, kOuterR * 0.92f * std::sin(a0));
        const glm::vec3 n = glm::normalize(glm::vec3(std::cos(0.5f * (a0 + a1)), 0.15f, std::sin(0.5f * (a0 + a1))));
        appendQuad(orb, p0b, p1b, p1t, p0t, n, 1.35f);
    }
    return orb;
}

MeshData ProceduralMeshBuilder::buildObstacleBarrier() {
    MeshData obs;
    // Distinct red/amber chevron hazard barrier spanning 1 lane: width = 2.6f, height = 1.6f
    // Dark armored base plinth
    appendBox(obs, {-1.30f, 0.00f, -0.34f}, {1.30f, 0.18f, 0.34f}, 0.0f);

    // Left & right angled armored chevron pylons (width = 2.60f total, height = 1.60f)
    appendBox(obs, {-1.30f, 0.18f, -0.28f}, {-0.96f, 1.60f, 0.28f}, 0.0f);
    appendBox(obs, {0.96f, 0.18f, -0.28f}, {1.30f, 1.60f, 0.28f}, 0.0f);

    // Top structural crossbar
    appendBox(obs, {-1.26f, 1.42f, -0.22f}, {1.26f, 1.60f, 0.22f}, 0.0f);

    // Emissive warning side trim strips (emissiveMask = 1.55f)
    appendBox(obs, {-1.32f, 0.22f, -0.30f}, {-1.24f, 1.56f, 0.30f}, 1.55f);
    appendBox(obs, {1.24f, 0.22f, -0.30f}, {1.32f, 1.56f, 0.30f}, 1.55f);

    // Twin glowing horizontal hazard laser beams (emissiveMask = 1.80f)
    appendBox(obs, {-0.98f, 0.44f, -0.14f}, {0.98f, 0.62f, 0.14f}, 1.80f);
    appendBox(obs, {-0.98f, 1.02f, -0.14f}, {0.98f, 1.20f, 0.14f}, 1.80f);

    // Center warning diamond emblem bridging the two beams (emissiveMask = 1.95f)
    const glm::vec3 dTop(0.0f, 1.32f, 0.0f);
    const glm::vec3 dBot(0.0f, 0.32f, 0.0f);
    const glm::vec3 dL(-0.34f, 0.82f, 0.0f);
    const glm::vec3 dR(0.34f, 0.82f, 0.0f);
    const glm::vec3 dF(0.0f, 0.82f, 0.24f);
    const glm::vec3 dB(0.0f, 0.82f, -0.24f);
    appendTri(obs, dL, dF, dTop, computeFaceNormal(dL, dF, dTop), 1.95f);
    appendTri(obs, dF, dR, dTop, computeFaceNormal(dF, dR, dTop), 1.95f);
    appendTri(obs, dR, dF, dBot, computeFaceNormal(dR, dF, dBot), 1.95f);
    appendTri(obs, dF, dL, dBot, computeFaceNormal(dF, dL, dBot), 1.95f);
    appendTri(obs, dR, dB, dTop, computeFaceNormal(dR, dB, dTop), 1.95f);
    appendTri(obs, dB, dL, dTop, computeFaceNormal(dB, dL, dTop), 1.95f);
    appendTri(obs, dL, dB, dBot, computeFaceNormal(dL, dB, dBot), 1.95f);
    appendTri(obs, dB, dR, dBot, computeFaceNormal(dB, dR, dBot), 1.95f);

    return obs;
}

VehicleMeshes ProceduralMeshBuilder::buildApexV8() {
    // Full implementation in Phase 4.
    return {};
}

VehicleMeshes ProceduralMeshBuilder::buildPulseX() {
    // Full implementation in Phase 4.
    return {};
}

VehicleMeshes ProceduralMeshBuilder::buildHyperionGT() {
    // Full implementation in Phase 4.
    return {};
}

}  // namespace neon
