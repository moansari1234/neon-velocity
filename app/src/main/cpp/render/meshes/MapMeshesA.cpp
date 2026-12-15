#include "render/ProceduralMeshBuilder.hpp"
#include "render/meshes/MeshPrimitives.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace neon {

namespace {

constexpr float kCorridorSpanZ = 232.0f;
constexpr float kMountainChunkHalfZ = 14.5f;  // 29.0f seamless chunk (232 / 8)

float deterministicHash(int32_t seed) noexcept {
    uint32_t x = static_cast<uint32_t>(seed) * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    x = (x >> 22u) ^ x;
    return static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x00FFFFFFu);
}

float smoothStep(float edge0, float edge1, float x) noexcept {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

glm::vec3 rotateAroundZ(const glm::vec3& v, float angleRad) noexcept {
    const float c = std::cos(angleRad);
    const float s = std::sin(angleRad);
    return glm::vec3(v.x * c - v.y * s, v.x * s + v.y * c, v.z);
}

glm::vec3 rotateAroundX(const glm::vec3& v, float angleRad) noexcept {
    const float c = std::cos(angleRad);
    const float s = std::sin(angleRad);
    return glm::vec3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
}

/// Appends a prism where all bottom vertices encode uv = (uvX, 0.0) and all top vertices
/// encode uv = (uvX, 1.0) so shaders can scale top height by FFT band without cap skew.
void appendEqBarPrism(MeshData& mesh,
                      const glm::vec3& minP,
                      const glm::vec3& maxP,
                      float uvX,
                      float emissiveMask) {
    const glm::vec2 uvBot(uvX, 0.0f);
    const glm::vec2 uvTop(uvX, 1.0f);

    // Top (+Y)
    mesh_prim::appendQuad(mesh,
                          {minP.x, maxP.y, maxP.z},
                          {maxP.x, maxP.y, maxP.z},
                          {maxP.x, maxP.y, minP.z},
                          {minP.x, maxP.y, minP.z},
                          {0.0f, 1.0f, 0.0f},
                          emissiveMask, uvTop, uvTop);
    // Bottom (-Y)
    mesh_prim::appendQuad(mesh,
                          {minP.x, minP.y, minP.z},
                          {maxP.x, minP.y, minP.z},
                          {maxP.x, minP.y, maxP.z},
                          {minP.x, minP.y, maxP.z},
                          {0.0f, -1.0f, 0.0f},
                          emissiveMask, uvBot, uvBot);

    auto appendWall = [&](const glm::vec3& p0,
                          const glm::vec3& p1,
                          const glm::vec3& p2,
                          const glm::vec3& p3,
                          const glm::vec3& normal) {
        const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(Vertex{p0, normal, uvBot, emissiveMask});
        mesh.vertices.push_back(Vertex{p1, normal, uvBot, emissiveMask});
        mesh.vertices.push_back(Vertex{p2, normal, uvTop, emissiveMask});
        mesh.vertices.push_back(Vertex{p3, normal, uvTop, emissiveMask});
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 1u);
        mesh.indices.push_back(base + 2u);
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 2u);
        mesh.indices.push_back(base + 3u);
    };

    // Front (-Z), Rear (+Z), Left (-X), Right (+X)
    appendWall({maxP.x, minP.y, minP.z}, {minP.x, minP.y, minP.z},
               {minP.x, maxP.y, minP.z}, {maxP.x, maxP.y, minP.z}, {0.0f, 0.0f, -1.0f});
    appendWall({minP.x, minP.y, maxP.z}, {maxP.x, minP.y, maxP.z},
               {maxP.x, maxP.y, maxP.z}, {minP.x, maxP.y, maxP.z}, {0.0f, 0.0f, 1.0f});
    appendWall({minP.x, minP.y, minP.z}, {minP.x, minP.y, maxP.z},
               {minP.x, maxP.y, maxP.z}, {minP.x, maxP.y, minP.z}, {-1.0f, 0.0f, 0.0f});
    appendWall({maxP.x, minP.y, maxP.z}, {maxP.x, minP.y, minP.z},
               {maxP.x, maxP.y, minP.z}, {maxP.x, maxP.y, maxP.z}, {1.0f, 0.0f, 0.0f});
}

void scaleVertexUvsFrom(MeshData& mesh,
                        std::size_t startVertex,
                        float uOffset,
                        float uScale,
                        float vScale) noexcept {
    for (std::size_t i = startVertex; i < mesh.vertices.size(); ++i) {
        mesh.vertices[i].uv.x = uOffset + mesh.vertices[i].uv.x * uScale;
        mesh.vertices[i].uv.y = mesh.vertices[i].uv.y * vScale;
    }
}

void appendSubdividedPyramid(MeshData& mesh,
                             const glm::vec3& baseCenter,
                             float halfW,
                             float halfD,
                             float height,
                             int32_t stacks,
                             float uOffset,
                             float uScale,
                             float vScale,
                             float emissiveMask) {
    const int32_t st = std::max(2, stacks);
    const glm::vec3 apex(baseCenter.x, baseCenter.y + height, baseCenter.z);
    const bool inverted = (height < 0.0f);

    // Base cap
    const glm::vec3 b0(baseCenter.x - halfW, baseCenter.y, baseCenter.z - halfD);
    const glm::vec3 b1(baseCenter.x + halfW, baseCenter.y, baseCenter.z - halfD);
    const glm::vec3 b2(baseCenter.x + halfW, baseCenter.y, baseCenter.z + halfD);
    const glm::vec3 b3(baseCenter.x - halfW, baseCenter.y, baseCenter.z + halfD);
    const glm::vec2 uvB0(uOffset, 0.0f);
    const glm::vec2 uvB1(uOffset + uScale, vScale);
    if (inverted) {
        mesh_prim::appendQuad(mesh, b3, b2, b1, b0, {0.0f, 1.0f, 0.0f}, emissiveMask, uvB0, uvB1);
    } else {
        mesh_prim::appendQuad(mesh, b0, b1, b2, b3, {0.0f, -1.0f, 0.0f}, emissiveMask, uvB0, uvB1);
    }

    const glm::vec3 corners[4] = {
        {baseCenter.x + halfW, baseCenter.y, baseCenter.z - halfD},
        {baseCenter.x - halfW, baseCenter.y, baseCenter.z - halfD},
        {baseCenter.x - halfW, baseCenter.y, baseCenter.z + halfD},
        {baseCenter.x + halfW, baseCenter.y, baseCenter.z + halfD},
    };

    for (int32_t side = 0; side < 4; ++side) {
        const glm::vec3 cA = inverted ? corners[(side + 1) % 4] : corners[side];
        const glm::vec3 cB = inverted ? corners[side] : corners[(side + 1) % 4];
        for (int32_t s = 0; s < st; ++s) {
            const float t0 = static_cast<float>(s) / static_cast<float>(st);
            const float t1 = static_cast<float>(s + 1) / static_cast<float>(st);
            const glm::vec3 p0 = glm::mix(cA, apex, t0);
            const glm::vec3 p1 = glm::mix(cB, apex, t0);
            const float v0 = t0 * vScale;
            const float v1 = t1 * vScale;

            if (s < st - 1) {
                const glm::vec3 p2 = glm::mix(cB, apex, t1);
                const glm::vec3 p3 = glm::mix(cA, apex, t1);
                const float w0 = (1.0f - t0) * uScale;
                const float w1 = (1.0f - t1) * uScale;
                const float pad0 = 0.5f * (uScale - w0);
                const float pad1 = 0.5f * (uScale - w1);
                const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
                const glm::vec3 n = mesh_prim::computeFaceNormal(p0, p1, p2);
                mesh.vertices.push_back(Vertex{p0, n, {uOffset + pad0, v0}, emissiveMask});
                mesh.vertices.push_back(Vertex{p1, n, {uOffset + pad0 + w0, v0}, emissiveMask});
                mesh.vertices.push_back(Vertex{p2, n, {uOffset + pad1 + w1, v1}, emissiveMask});
                mesh.vertices.push_back(Vertex{p3, n, {uOffset + pad1, v1}, emissiveMask});
                mesh.indices.push_back(base + 0u);
                mesh.indices.push_back(base + 1u);
                mesh.indices.push_back(base + 2u);
                mesh.indices.push_back(base + 0u);
                mesh.indices.push_back(base + 2u);
                mesh.indices.push_back(base + 3u);
            } else {
                const float w0 = (1.0f - t0) * uScale;
                const float pad0 = 0.5f * (uScale - w0);
                mesh_prim::appendTriAuto(mesh, p0, p1, apex, emissiveMask,
                                         {uOffset + pad0, v0},
                                         {uOffset + pad0 + w0, v0},
                                         {uOffset + 0.5f * uScale, v1});
            }
        }
    }
}

void appendPalmTreeMesh(MeshData& mesh) {
    // 1. Curved segmented trunk curving outward along +X from (0,0,0) to (0.72, 6.20, 0)
    constexpr int32_t kTrunkSegs = 6;
    constexpr float kTotalHeight = 6.20f;
    constexpr float kTotalLeanX = 0.72f;
    for (int32_t s = 0; s < kTrunkSegs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(kTrunkSegs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(kTrunkSegs);
        const float y0 = t0 * kTotalHeight;
        const float y1 = t1 * kTotalHeight;
        const float x0 = kTotalLeanX * t0 * t0;
        const float x1 = kTotalLeanX * t1 * t1;
        const float r0 = 0.28f - 0.14f * t0;
        const float r1 = 0.28f - 0.14f * t1;

        mesh_prim::appendTaperedPrism(mesh,
                                      {x0, y0, 0.0f}, r0, r0,
                                      {x1, y1, 0.0f}, r1, r1,
                                      0.12f, {0.0f, t0}, {1.0f, t1});

        // Glowing neon joint collar at top of each trunk segment
        mesh_prim::appendTaperedPrism(mesh,
                                      {x1, y1 - 0.06f, 0.0f}, r1 * 1.18f, r1 * 1.18f,
                                      {x1, y1 + 0.04f, 0.0f}, r1 * 1.12f, r1 * 1.12f,
                                      1.05f, {0.0f, t1}, {1.0f, t1 + 0.05f});
    }

    // 2. Crown emitter core + 6 arched glowing neon fronds
    const glm::vec3 crown(kTotalLeanX, kTotalHeight, 0.0f);
    mesh_prim::appendUvSphere(mesh, crown, 0.25f, 4, 6, 1.15f);

    constexpr int32_t kFronds = 6;
    constexpr int32_t kFrondSegs = 4;
    for (int32_t f = 0; f < kFronds; ++f) {
        const float yaw = (static_cast<float>(f) / static_cast<float>(kFronds)) * mesh_prim::kTwoPi + 0.22f;
        const glm::vec3 dir(std::cos(yaw), 0.0f, std::sin(yaw));
        const glm::vec3 side(-dir.z, 0.0f, dir.x);
        const float frondLen = 2.65f + ((f % 2 == 0) ? 0.25f : -0.10f);

        for (int32_t s = 0; s < kFrondSegs; ++s) {
            const float u0 = static_cast<float>(s) / static_cast<float>(kFrondSegs);
            const float u1 = static_cast<float>(s + 1) / static_cast<float>(kFrondSegs);

            auto frondPos = [&](float u) {
                const float r = 0.16f + u * frondLen;
                const float arcY = 0.62f * std::sin(u * 2.35f) - 1.38f * u * u;
                return crown + dir * r + glm::vec3(0.0f, arcY, 0.0f);
            };

            const glm::vec3 c0 = frondPos(u0);
            const glm::vec3 c1 = frondPos(u1);
            const float w0 = 0.44f * std::sin(0.25f + u0 * 2.25f) + 0.08f;
            const float w1 = (s < kFrondSegs - 1) ? (0.44f * std::sin(0.25f + u1 * 2.25f) + 0.08f) : 0.04f;
            const float drop0 = w0 * 0.28f;
            const float drop1 = w1 * 0.28f;

            const glm::vec3 l0 = c0 - side * w0 - glm::vec3(0.0f, drop0, 0.0f);
            const glm::vec3 r0 = c0 + side * w0 - glm::vec3(0.0f, drop0, 0.0f);
            const glm::vec3 l1 = c1 - side * w1 - glm::vec3(0.0f, drop1, 0.0f);
            const glm::vec3 r1 = c1 + side * w1 - glm::vec3(0.0f, drop1, 0.0f);

            // V-shaped glowing palm blade (top left wing + top right wing)
            mesh_prim::appendQuadAuto(mesh, l0, c0, c1, l1, 1.35f, {u0, 0.0f}, {u1, 0.5f});
            mesh_prim::appendQuadAuto(mesh, c0, r0, r1, c1, 1.35f, {u0, 0.5f}, {u1, 1.0f});
        }
    }
}

void appendOutrunMountainChunk(MeshData& mesh) {
    // Seamless 29-unit wireframe ridge segment along Z in [-14.5, +14.5], X in [-14.0, +22.0]
    constexpr int32_t kZCols = 8;
    constexpr int32_t kXCols = 7;
    constexpr float kXMin = -14.0f;
    constexpr float kXMax = 22.0f;

    auto evalPoint = [&](int32_t ix, int32_t iz) -> glm::vec3 {
        const float tx = static_cast<float>(ix) / static_cast<float>(kXCols);
        const float tz = static_cast<float>(iz) / static_cast<float>(kZCols);
        const float x = kXMin + (kXMax - kXMin) * tx;
        const float z = -kMountainChunkHalfZ + (2.0f * kMountainChunkHalfZ) * tz;

        // Smooth edge skirts at tx=0 and tx=1; symmetric periodic profile at tz=0 and tz=1
        const float envX = std::sin(tx * mesh_prim::kPi);
        const float envSq = envX * envX;
        const float periodicZ = 1.0f + 0.42f * std::cos(tz * mesh_prim::kTwoPi)
                              + 0.24f * std::cos(tz * 2.0f * mesh_prim::kTwoPi);
        const float cragX = 0.85f + 0.35f * std::sin(tx * mesh_prim::kPi * 3.0f);
        const float y = -0.35f + envSq * cragX * periodicZ * 10.5f;
        return glm::vec3(x, y, z);
    };

    for (int32_t iz = 0; iz < kZCols; ++iz) {
        for (int32_t ix = 0; ix < kXCols; ++ix) {
            const glm::vec3 p00 = evalPoint(ix, iz);
            const glm::vec3 p10 = evalPoint(ix + 1, iz);
            const glm::vec3 p11 = evalPoint(ix + 1, iz + 1);
            const glm::vec3 p01 = evalPoint(ix, iz + 1);

            const glm::vec2 uvMin(static_cast<float>(ix), static_cast<float>(iz));
            const glm::vec2 uvMax(static_cast<float>(ix + 1), static_cast<float>(iz + 1));
            mesh_prim::appendQuadAuto(mesh, p00, p01, p11, p10, 0.55f, uvMin, uvMax);
        }
    }
}

void appendCyberSkyscraper(MeshData& mesh) {
    // 1. Lower monolithic tier (uv.y in [0.0, 0.68], wallEmissive = 1.0f, capEmissive = 0.0f)
    mesh_prim::appendColumnBox(mesh,
                               {-3.10f, -2.0f, -3.10f},
                               {3.10f, 22.0f, 3.10f},
                               1.0f, 0.0f,
                               {0.0f, 0.0f}, {1.0f, 0.68f});

    // 2. Stepped upper tier (uv.y in [0.68, 0.94], wallEmissive = 1.0f, capEmissive = 0.0f)
    mesh_prim::appendColumnBox(mesh,
                               {-2.15f, 22.0f, -2.15f},
                               {2.15f, 30.5f, 2.15f},
                               1.0f, 0.0f,
                               {0.0f, 0.68f}, {0.72f, 0.94f});

    // 3. Dark armored mechanical penthouse + glowing spire
    mesh_prim::appendBox(mesh,
                         {-1.05f, 30.5f, -1.05f},
                         {1.05f, 32.0f, 1.05f},
                         0.0f);
    mesh_prim::appendTaperedPrism(mesh,
                                  {0.0f, 32.0f, 0.0f}, 0.24f, 0.24f,
                                  {0.0f, 38.0f, 0.0f}, 0.06f, 0.06f,
                                  1.85f, {0.0f, 0.94f}, {1.0f, 1.0f});

    // 4. Corner vertical neon trim rails (emissiveMask = 1.65f > 1.35 distinguished from windows)
    const float cornerCoords[2] = {-3.14f, 3.14f};
    for (float cx : cornerCoords) {
        for (float cz : cornerCoords) {
            const float x0 = (cx < 0.0f) ? cx : (cx - 0.14f);
            const float x1 = (cx < 0.0f) ? (cx + 0.14f) : cx;
            const float z0 = (cz < 0.0f) ? cz : (cz - 0.14f);
            const float z1 = (cz < 0.0f) ? (cz + 0.14f) : cz;
            mesh_prim::appendBox(mesh, {x0, 0.0f, z0}, {x1, 22.0f, z1}, 1.65f,
                                 {0.0f, 0.0f}, {1.0f, 0.68f});
        }
    }
}

void appendCyberHighwayArch(MeshData& mesh) {
    // Clear road width: road rails end at x = +/-5.4, clear height >= 5.6 above road
    // Left & right structural pillars outside road rails (x in [-6.40, -5.65] and [+5.65, +6.40])
    mesh_prim::appendBox(mesh, {-6.40f, -0.40f, -0.52f}, {-5.65f, 6.60f, 0.52f}, 0.0f);
    mesh_prim::appendBox(mesh, {5.65f, -0.40f, -0.52f}, {6.40f, 6.60f, 0.52f}, 0.0f);

    // Overhead dark structural gantry spanning x in [-6.40, +6.40], y in [5.92, 6.76]
    mesh_prim::appendBox(mesh, {-6.40f, 5.92f, -0.56f}, {6.40f, 6.76f, 0.56f}, 0.0f);

    // Angled knee braces strictly above y = 5.65
    mesh_prim::appendTaperedPrism(mesh,
                                  {-5.65f, 5.65f, 0.0f}, 0.35f, 0.44f,
                                  {-4.65f, 5.95f, 0.0f}, 0.35f, 0.44f,
                                  0.0f);
    mesh_prim::appendTaperedPrism(mesh,
                                  {5.65f, 5.65f, 0.0f}, 0.35f, 0.44f,
                                  {4.65f, 5.95f, 0.0f}, 0.35f, 0.44f,
                                  0.0f);

    // Vertical neon light strips on pillars (strictly outside |x| <= 5.60 road envelope)
    mesh_prim::appendBox(mesh, {-5.69f, 0.25f, -0.14f}, {-5.61f, 5.90f, 0.14f}, 1.65f);
    mesh_prim::appendBox(mesh, {5.61f, 0.25f, -0.14f}, {5.69f, 5.90f, 0.14f}, 1.65f);
    mesh_prim::appendBox(mesh, {-6.44f, 0.25f, -0.18f}, {-6.36f, 6.60f, 0.18f}, 1.50f);
    mesh_prim::appendBox(mesh, {6.36f, 0.25f, -0.18f}, {6.44f, 6.60f, 0.18f}, 1.50f);

    // Glowing overhead edge bars & underside chevron light rails (y >= 5.76 >= 5.6)
    mesh_prim::appendBox(mesh, {-6.32f, 6.72f, -0.16f}, {6.32f, 6.86f, 0.16f}, 1.60f);
    mesh_prim::appendTaperedPrism(mesh,
                                  {-2.70f, 5.78f, 0.24f}, 2.60f, 0.10f,
                                  {0.00f, 5.78f, -0.26f}, 0.36f, 0.10f,
                                  1.80f);
    mesh_prim::appendTaperedPrism(mesh,
                                  {2.70f, 5.78f, 0.24f}, 2.60f, 0.10f,
                                  {0.00f, 5.78f, -0.26f}, 0.36f, 0.10f,
                                  1.80f);
    // Center arch underside lock bar
    mesh_prim::appendBox(mesh, {-1.80f, 5.78f, -0.50f}, {1.80f, 5.92f, -0.32f}, 1.75f);
}

void appendVaporwaveBuoyMesh(MeshData& mesh) {
    // Double-pyramid wireframe diamond buoy floating in [0.6, 4.2] + tilted orbital halo torus
    appendSubdividedPyramid(mesh, {0.0f, 2.40f, 0.0f}, 1.05f, 1.05f, 1.85f, 4, 0.0f, 4.0f, 4.0f, 1.25f);
    appendSubdividedPyramid(mesh, {0.0f, 2.40f, 0.0f}, 1.05f, 1.05f, -1.75f, 4, 0.0f, 4.0f, 4.0f, 1.25f);

    const std::size_t torusStart = mesh.vertices.size();
    mesh_prim::appendTorusY(mesh, {0.0f, 0.0f, 0.0f}, 1.62f, 0.15f, 16, 6, 1.45f);
    for (std::size_t i = torusStart; i < mesh.vertices.size(); ++i) {
        const glm::vec3 p = rotateAroundX(rotateAroundZ(mesh.vertices[i].pos, 0.38f), -0.24f);
        const glm::vec3 n = mesh_prim::safeNormalize(
            rotateAroundX(rotateAroundZ(mesh.vertices[i].normal, 0.38f), -0.24f));
        mesh.vertices[i].pos = p + glm::vec3(0.0f, 2.40f, 0.0f);
        mesh.vertices[i].normal = n;
        mesh.vertices[i].uv.x *= 16.0f;
        mesh.vertices[i].uv.y *= 6.0f;
    }
}

}  // namespace

MapMeshes ProceduralMeshBuilder::buildOutrunSunsetMap() {
    MapMeshes map;
    map.mapId = MapId::OutrunSunset;
    map.corridorSpanZ = kCorridorSpanZ;
    map.roadTransparent = false;
    map.hasSkySun = true;

    // 1. Backdrop: Distant 3D wireframe mountain horizon arch + segmented sun corona frame at z = -210
    {
        constexpr int32_t kCols = 64;
        constexpr int32_t kRows = 6;
        constexpr float kXMin = -220.0f;
        constexpr float kXMax = 220.0f;
        constexpr float kZFront = -205.5f;
        constexpr float kZBack = -214.5f;

        auto evalBackdrop = [&](int32_t c, int32_t r) -> glm::vec3 {
            const float tx = static_cast<float>(c) / static_cast<float>(kCols);
            const float tz = static_cast<float>(r) / static_cast<float>(kRows);
            const float x = kXMin + (kXMax - kXMin) * tx;
            const float z = kZFront + (kZBack - kZFront) * tz;
            const float absX = std::fabs(x);

            // Wide sunset valley in center (|x| < 24) so road & sky sun shine unobstructed;
            // towering twin synthwave mountain flanks rise around x in [24, 220]
            const float flankMask = smoothStep(20.0f, 54.0f, absX);
            const float crest = 22.0f + 16.0f * std::sin(absX * 0.048f)
                              + 10.0f * std::cos(absX * 0.115f + 0.5f)
                              + 6.5f * std::abs(std::sin(absX * 0.19f));
            const float valleyFloor = 1.6f * std::sin(absX * 0.25f) + 0.8f;
            const float peakY = valleyFloor + flankMask * crest;
            const float ridgeDepth = std::sin(tz * mesh_prim::kPi);
            const float y = -2.5f + ridgeDepth * (peakY + 2.5f);
            return glm::vec3(x, y, z);
        };

        for (int32_t r = 0; r < kRows; ++r) {
            for (int32_t c = 0; c < kCols; ++c) {
                const glm::vec3 p00 = evalBackdrop(c, r);
                const glm::vec3 p10 = evalBackdrop(c + 1, r);
                const glm::vec3 p11 = evalBackdrop(c + 1, r + 1);
                const glm::vec3 p01 = evalBackdrop(c, r + 1);
                mesh_prim::appendQuadAuto(map.backdropMesh, p00, p10, p11, p01, 0.50f,
                                          {static_cast<float>(c), static_cast<float>(r)},
                                          {static_cast<float>(c + 1), static_cast<float>(r + 1)});
            }
        }

        // Segmented geometric sun corona frame arching around upper sun center (0, 18.5, -210.5)
        const glm::vec3 sunCenter(0.0f, 18.5f, -210.5f);
        constexpr int32_t kArcSegs = 16;
        constexpr float kAngleStart = -0.14f;
        constexpr float kAngleEnd = mesh_prim::kPi + 0.14f;
        for (int32_t i = 0; i < kArcSegs; ++i) {
            const float frac0 = static_cast<float>(i) / static_cast<float>(kArcSegs);
            const float frac1 = (static_cast<float>(i) + 0.72f) / static_cast<float>(kArcSegs);
            const float a0 = kAngleStart + (kAngleEnd - kAngleStart) * frac0;
            const float a1 = kAngleStart + (kAngleEnd - kAngleStart) * frac1;
            const float rIn = 40.2f;
            const float rOut = 42.6f;

            const glm::vec3 i0 = sunCenter + glm::vec3(std::cos(a0) * rIn, std::sin(a0) * rIn, 0.0f);
            const glm::vec3 i1 = sunCenter + glm::vec3(std::cos(a1) * rIn, std::sin(a1) * rIn, 0.0f);
            const glm::vec3 o1 = sunCenter + glm::vec3(std::cos(a1) * rOut, std::sin(a1) * rOut, 0.0f);
            const glm::vec3 o0 = sunCenter + glm::vec3(std::cos(a0) * rOut, std::sin(a0) * rOut, 0.0f);
            const glm::vec3 depthOff(0.0f, 0.0f, -1.1f);

            const float uvU = (static_cast<float>(i) + 0.5f) / static_cast<float>(kArcSegs);
            mesh_prim::appendQuad(map.backdropMesh, i0, i1, o1, o0, {0.0f, 0.0f, 1.0f},
                                  1.65f, {uvU, 0.0f}, {uvU, 1.0f});
            mesh_prim::appendQuadAuto(map.backdropMesh, o0, o1, o1 + depthOff, o0 + depthOff,
                                      1.45f, {uvU, 0.0f}, {uvU, 1.0f});
        }

        // Radial corona spikes pulsing with sub-bass
        constexpr int32_t kRays = 13;
        for (int32_t i = 0; i < kRays; ++i) {
            const float frac = static_cast<float>(i) / static_cast<float>(kRays - 1);
            const float a = -0.08f + (mesh_prim::kPi + 0.16f) * frac;
            const glm::vec3 rad(std::cos(a), std::sin(a), 0.0f);
            const glm::vec3 tan(-rad.y, rad.x, 0.0f);
            const float rBase = 44.2f;
            const float rTip = 52.8f;

            const glm::vec3 bL = sunCenter + rad * rBase - tan * 1.15f;
            const glm::vec3 bR = sunCenter + rad * rBase + tan * 1.15f;
            const glm::vec3 tR = sunCenter + rad * rTip + tan * 0.35f;
            const glm::vec3 tL = sunCenter + rad * rTip - tan * 0.35f;
            mesh_prim::appendQuad(map.backdropMesh, bL, bR, tR, tL, {0.0f, 0.0f, 1.0f},
                                  1.85f, {frac, 0.0f}, {frac, 1.0f});
        }
    }

    // 2. Secondary: 32-band horizon equalizer silhouettes at z = -196, x spanning [-58, +58]
    {
        constexpr int32_t kBands = 32;
        constexpr float kBarHalfW = 1.25f;
        constexpr float kCenterSpan = 58.0f - kBarHalfW;  // 56.75 -> outer edges exactly +/-58.0
        for (int32_t b = 0; b < kBands; ++b) {
            const float t = static_cast<float>(b) / static_cast<float>(kBands - 1);
            const float cx = -kCenterSpan + (2.0f * kCenterSpan) * t;
            const float uvX = (static_cast<float>(b) + 0.5f) / 32.0f;
            appendEqBarPrism(map.secondaryMesh,
                             {cx - kBarHalfW, -0.8f, -196.8f},
                             {cx + kBarHalfW, 9.2f, -195.2f},
                             uvX, 1.25f);
        }
    }

    // 3. Corridor prop: Stylized neon palm trees (~18 placements along x = +/-7.4..+/-9.8)
    appendPalmTreeMesh(map.corridorPropMesh);
    {
        constexpr int32_t kPalmCount = 18;
        map.corridorPlacements.reserve(kPalmCount);
        for (int32_t i = 0; i < kPalmCount; ++i) {
            const float side = (i % 2 == 0) ? -1.0f : 1.0f;
            const float xMag = 7.65f + 1.95f * deterministicHash(100 + i);
            const float phaseZ = (static_cast<float>(i) + 0.5f) * (kCorridorSpanZ / static_cast<float>(kPalmCount));
            const float scale = 0.92f + 0.28f * deterministicHash(200 + i);
            const float yawBase = (side < 0.0f) ? mesh_prim::kPi : 0.0f;
            const float yawJitter = (deterministicHash(300 + i) - 0.5f) * 0.45f;
            const float bandIdx = static_cast<float>((i * 5) % 32);
            const float phase = static_cast<float>(i) * 0.35f;

            map.corridorPlacements.push_back(MapPropPlacement{
                glm::vec4(side * xMag, -0.10f, phaseZ, scale),
                glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
                glm::vec4(yawBase + yawJitter, bandIdx, phase, 0.0f),
            });
        }
    }

    // 4. Corridor aux prop: Seamless 29-unit wireframe synthwave mountain ridge segments (16 placements)
    appendOutrunMountainChunk(map.corridorAuxPropMesh);
    {
        constexpr int32_t kSegmentsPerSide = 8;  // 8 * 29 = 232u
        map.corridorAuxPlacements.reserve(kSegmentsPerSide * 2);
        for (int32_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
            const float side = (sideIdx == 0) ? -1.0f : 1.0f;
            const float yaw = (side < 0.0f) ? mesh_prim::kPi : 0.0f;
            for (int32_t seg = 0; seg < kSegmentsPerSide; ++seg) {
                const float phaseZ = (static_cast<float>(seg) + 0.5f) * 29.0f;
                const float bandIdx = static_cast<float>((seg * 4 + sideIdx * 2) % 32);
                map.corridorAuxPlacements.push_back(MapPropPlacement{
                    glm::vec4(side * 25.0f, 0.0f, phaseZ, 1.0f),
                    glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
                    glm::vec4(yaw, bandIdx, static_cast<float>(seg) * 0.125f, 0.0f),
                });
            }
        }
    }

    return map;
}

MapMeshes ProceduralMeshBuilder::buildCyberpunkMetropolisMap() {
    MapMeshes map;
    map.mapId = MapId::CyberpunkMetropolis;
    map.corridorSpanZ = kCorridorSpanZ;
    map.roadTransparent = false;
    map.hasSkySun = false;

    // 1. Backdrop: Distant cyberpunk mega-tower skyline silhouettes at z = -208
    {
        constexpr int32_t kTowers = 22;
        for (int32_t i = 0; i < kTowers; ++i) {
            const float frac = static_cast<float>(i) / static_cast<float>(kTowers - 1);
            float cx = -188.0f + 376.0f * frac;
            // Nudge out of dead-center highway corridor [-11, +11] to create dramatic cyber canyon
            if (std::fabs(cx) < 12.0f) {
                cx = (cx < 0.0f) ? -15.0f : 15.0f;
            }
            const float halfW = 5.2f + 4.8f * deterministicHash(10 + i);
            const float halfD = 4.2f + 2.8f * deterministicHash(40 + i);
            const float height = 34.0f + 56.0f * deterministicHash(70 + i);
            const float cz = -208.0f + (deterministicHash(90 + i) - 0.5f) * 8.0f;
            const float uvBand = static_cast<float>(i) / static_cast<float>(kTowers);

            mesh_prim::appendColumnBox(map.backdropMesh,
                                       {cx - halfW, -24.0f, cz - halfD},
                                       {cx + halfW, height, cz + halfD},
                                       1.0f, 0.0f,
                                       {uvBand, 0.0f}, {uvBand + 0.15f, 0.85f});
            // Stepped upper citadel + beacon spire
            mesh_prim::appendColumnBox(map.backdropMesh,
                                       {cx - halfW * 0.62f, height, cz - halfD * 0.62f},
                                       {cx + halfW * 0.62f, height + 10.5f, cz + halfD * 0.62f},
                                       1.0f, 0.0f,
                                       {uvBand, 0.85f}, {uvBand + 0.10f, 0.96f});
            mesh_prim::appendBox(map.backdropMesh,
                                 {cx - 0.45f, height + 10.5f, cz - 0.45f},
                                 {cx + 0.45f, height + 21.0f, cz + 0.45f},
                                 1.75f, {uvBand, 0.96f}, {uvBand + 0.04f, 1.0f});
        }
    }

    // 2. Secondary: Distant horizon cyber laser pylons / grid frame at z = -188
    {
        for (float side : {-1.0f, 1.0f}) {
            const float px = side * 29.0f;
            mesh_prim::appendTaperedPrism(map.secondaryMesh,
                                          {px, -10.0f, -188.0f}, 2.4f, 2.2f,
                                          {px * 0.82f, 56.0f, -188.0f}, 1.1f, 1.4f,
                                          0.0f);
            // Glowing vertical laser conduits on pylon inner/outer edges
            mesh_prim::appendTaperedPrism(map.secondaryMesh,
                                          {px - side * 2.5f, -8.0f, -187.4f}, 0.32f, 0.28f,
                                          {px * 0.82f - side * 1.2f, 57.5f, -187.4f}, 0.22f, 0.24f,
                                          1.70f, {0.2f, 0.0f}, {0.25f, 1.0f});
        }
        // Overhead cyber portal crossbeams
        mesh_prim::appendBox(map.secondaryMesh, {-26.0f, 44.0f, -188.8f}, {26.0f, 46.8f, -187.2f}, 0.0f);
        mesh_prim::appendBox(map.secondaryMesh, {-24.8f, 44.3f, -187.1f}, {24.8f, 45.2f, -186.7f}, 1.80f);
        mesh_prim::appendBox(map.secondaryMesh, {-24.8f, 48.2f, -187.5f}, {24.8f, 49.0f, -187.0f}, 1.65f);

        // Vertical cyber energy laser fins spanning horizon flanks
        constexpr int32_t kLaserFins = 16;
        for (int32_t i = 0; i < kLaserFins; ++i) {
            const float side = (i < 8) ? -1.0f : 1.0f;
            const int32_t localIdx = i % 8;
            const float fx = side * (13.5f + static_cast<float>(localIdx) * 3.8f);
            const float uvBand = (static_cast<float>(i) + 0.5f) / static_cast<float>(kLaserFins);
            appendEqBarPrism(map.secondaryMesh,
                             {fx - 0.42f, -6.0f, -188.4f},
                             {fx + 0.42f, 36.0f, -187.6f},
                             uvBand, 1.55f);
        }
    }

    // 3. Corridor prop: Towering dark skyscrapers (~24 towers at x = +/-11.5..+/-24.0)
    appendCyberSkyscraper(map.corridorPropMesh);
    {
        constexpr int32_t kTowerCount = 24;
        map.corridorPlacements.reserve(kTowerCount);
        for (int32_t i = 0; i < kTowerCount; ++i) {
            const float side = (i % 2 == 0) ? -1.0f : 1.0f;
            const float scale = 0.85f + 0.58f * deterministicHash(400 + i);
            const float xMag = 12.1f + 11.4f * deterministicHash(500 + i);
            const float phaseZ = (static_cast<float>(i) + 0.5f) * (kCorridorSpanZ / static_cast<float>(kTowerCount));
            const float yaw = static_cast<float>(i % 4) * (mesh_prim::kPi * 0.5f);
            const float bandIdx = static_cast<float>((i * 5 + ((side > 0.0f) ? 2 : 0)) % 32);
            const float phase = deterministicHash(550 + i) * mesh_prim::kTwoPi;

            map.corridorPlacements.push_back(MapPropPlacement{
                glm::vec4(side * xMag, 0.0f, phaseZ, scale),
                glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
                glm::vec4(yaw, bandIdx, phase, 0.0f),
            });
        }
    }

    // 4. Corridor aux prop: Overhead glowing highway arches (~8 arches across 232u)
    appendCyberHighwayArch(map.corridorAuxPropMesh);
    {
        constexpr int32_t kArchCount = 8;
        map.corridorAuxPlacements.reserve(kArchCount);
        for (int32_t i = 0; i < kArchCount; ++i) {
            const float phaseZ = (static_cast<float>(i) + 0.5f) * (kCorridorSpanZ / static_cast<float>(kArchCount));
            const float bandIdx = static_cast<float>((i * 4) % 32);
            const float rolePhase = static_cast<float>(i) / static_cast<float>(kArchCount);
            map.corridorAuxPlacements.push_back(MapPropPlacement{
                glm::vec4(0.0f, 0.0f, phaseZ, 1.0f),
                glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
                glm::vec4(0.0f, bandIdx, rolePhase, 0.0f),
            });
        }
    }

    return map;
}

MapMeshes ProceduralMeshBuilder::buildVaporwaveOceanMap() {
    MapMeshes map;
    map.mapId = MapId::VaporwaveOcean;
    map.corridorSpanZ = kCorridorSpanZ;
    map.roadTransparent = false;
    map.hasSkySun = true;

    // 1. Backdrop: High-density grid ocean flanking both sides of highway
    //    x in [-92, -5.6] and [+5.6, +92], Z in [12, -220], 24x64 grid quads per side (>= 18x56)
    {
        constexpr int32_t kCols = 24;
        constexpr int32_t kRows = 64;
        constexpr float kOceanY = -0.35f;
        constexpr float kNearEdge = 5.6f;
        constexpr float kFarEdge = 92.0f;
        constexpr float kSpanX = kFarEdge - kNearEdge;

        for (float side : {-1.0f, 1.0f}) {
            const std::size_t vStart = map.backdropMesh.vertices.size();
            const uint32_t base = static_cast<uint32_t>(vStart);

            for (int32_t r = 0; r <= kRows; ++r) {
                const float tz = static_cast<float>(r) / static_cast<float>(kRows);
                const float z = kRoadZStart + (kRoadZEnd - kRoadZStart) * tz;

                for (int32_t c = 0; c <= kCols; ++c) {
                    const float tx = static_cast<float>(c) / static_cast<float>(kCols);
                    // Concentrate grid detail closer to the highway for silky-smooth near-field waves
                    const float xDist = kNearEdge + kSpanX * std::pow(tx, 1.35f);
                    const float x = side * xDist;
                    map.backdropMesh.vertices.push_back(Vertex{
                        glm::vec3(x, kOceanY, z),
                        glm::vec3(0.0f, 1.0f, 0.0f),
                        glm::vec2(x * 0.25f, z * 0.25f),
                        0.65f,
                    });
                }
            }

            const int32_t stride = kCols + 1;
            for (int32_t r = 0; r < kRows; ++r) {
                for (int32_t c = 0; c < kCols; ++c) {
                    const uint32_t i00 = base + static_cast<uint32_t>(r * stride + c);
                    const uint32_t i10 = i00 + 1u;
                    const uint32_t i01 = i00 + static_cast<uint32_t>(stride);
                    const uint32_t i11 = i01 + 1u;

                    if (side > 0.0f) {
                        map.backdropMesh.indices.push_back(i00);
                        map.backdropMesh.indices.push_back(i10);
                        map.backdropMesh.indices.push_back(i11);
                        map.backdropMesh.indices.push_back(i00);
                        map.backdropMesh.indices.push_back(i11);
                        map.backdropMesh.indices.push_back(i01);
                    } else {
                        map.backdropMesh.indices.push_back(i00);
                        map.backdropMesh.indices.push_back(i11);
                        map.backdropMesh.indices.push_back(i10);
                        map.backdropMesh.indices.push_back(i00);
                        map.backdropMesh.indices.push_back(i01);
                        map.backdropMesh.indices.push_back(i11);
                    }
                }
            }
        }
    }

    // 2. Secondary: Giant floating wireframe geometric monoliths (Pyramid=0, Torus=1, UV Sphere=2)
    //    orbiting the horizon in z in [-115, -185], encoded via uv.x offset (0 / 100 / 200)
    {
        // Monolith 0: Giant Wireframe Pyramid centered around (-36, 18, -142)
        appendSubdividedPyramid(map.secondaryMesh,
                                {-36.0f, 7.0f, -142.0f},
                                13.5f, 13.5f, 22.0f, 6,
                                0.0f, 6.0f, 6.0f, 1.25f);

        // Monolith 1: Giant Wireframe Torus centered at (+38, 22, -162)
        const std::size_t torusStart = map.secondaryMesh.vertices.size();
        mesh_prim::appendTorusZ(map.secondaryMesh, {38.0f, 22.0f, -162.0f},
                                12.5f, 3.8f, 24, 12, 1.25f);
        scaleVertexUvsFrom(map.secondaryMesh, torusStart, 100.0f, 24.0f, 12.0f);

        // Monolith 2: Giant Wireframe UV Sphere centered at (+14, 29, -168)
        const std::size_t sphereStart = map.secondaryMesh.vertices.size();
        mesh_prim::appendUvSphere(map.secondaryMesh, {14.0f, 29.0f, -168.0f},
                                  11.0f, 12, 20, 1.25f);
        scaleVertexUvsFrom(map.secondaryMesh, sphereStart, 200.0f, 20.0f, 12.0f);
    }

    // 3. Corridor prop: Floating wireframe geometric monolith buoys (~16 placements at x = +/-12..+/-22)
    appendVaporwaveBuoyMesh(map.corridorPropMesh);
    {
        constexpr int32_t kBuoyCount = 16;
        map.corridorPlacements.reserve(kBuoyCount);
        for (int32_t i = 0; i < kBuoyCount; ++i) {
            const float side = (i % 2 == 0) ? -1.0f : 1.0f;
            const float xMag = 12.6f + 8.8f * deterministicHash(600 + i);
            const float yBase = 0.45f + 0.55f * deterministicHash(700 + i);
            const float phaseZ = (static_cast<float>(i) + 0.5f) * (kCorridorSpanZ / static_cast<float>(kBuoyCount));
            const float scale = 0.85f + 0.40f * deterministicHash(800 + i);
            const float yaw = deterministicHash(900 + i) * mesh_prim::kTwoPi;
            const float bandIdx = static_cast<float>((i * 2) % 32);
            const float phase = static_cast<float>(i) * 0.65f;

            map.corridorPlacements.push_back(MapPropPlacement{
                glm::vec4(side * xMag, yBase, phaseZ, scale),
                glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
                glm::vec4(yaw, bandIdx, phase, 0.0f),
            });
        }
    }

    return map;
}

}  // namespace neon
