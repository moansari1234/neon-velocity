#include "render/ProceduralMeshBuilder.hpp"
#include "render/meshes/MeshPrimitives.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace neon {

namespace {

glm::vec3 mirrorX(const glm::vec3& p) noexcept {
    return glm::vec3(-p.x, p.y, p.z);
}

void appendMirroredBox(MeshData& mesh,
                       float innerX,
                       float outerX,
                       float minY,
                       float maxY,
                       float minZ,
                       float maxZ,
                       float emissiveMask = 0.0f) {
    const float x0 = std::min(innerX, outerX);
    const float x1 = std::max(innerX, outerX);
    mesh_prim::appendBox(mesh, {-x1, minY, minZ}, {-x0, maxY, maxZ}, emissiveMask);
    mesh_prim::appendBox(mesh, {x0, minY, minZ}, {x1, maxY, maxZ}, emissiveMask);
}

/// Appends a closed 6-face hexahedron with outward CCW winding.
/// Corners follow Front(-Z)/Rear(+Z) and Left(-X)/Right(+X) naming.
void appendHexahedron(MeshData& mesh,
                      const glm::vec3& bFL,
                      const glm::vec3& bFR,
                      const glm::vec3& bRR,
                      const glm::vec3& bRL,
                      const glm::vec3& tFL,
                      const glm::vec3& tFR,
                      const glm::vec3& tRR,
                      const glm::vec3& tRL,
                      float emissiveMask = 0.0f) {
    mesh_prim::appendQuadAuto(mesh, bFL, bFR, bRR, bRL, emissiveMask);  // Bottom
    mesh_prim::appendQuadAuto(mesh, tRL, tRR, tFR, tFL, emissiveMask);  // Top
    mesh_prim::appendQuadAuto(mesh, bFR, bFL, tFL, tFR, emissiveMask);  // Front (-Z)
    mesh_prim::appendQuadAuto(mesh, bRL, bRR, tRR, tRL, emissiveMask);  // Rear (+Z)
    mesh_prim::appendQuadAuto(mesh, bFL, bRL, tRL, tFL, emissiveMask);  // Left (-X)
    mesh_prim::appendQuadAuto(mesh, bRR, bFR, tFR, tRR, emissiveMask);  // Right (+X)
}

/// Appends a hexahedron and its X-mirrored counterpart with preserved outward winding.
void appendMirroredHexahedron(MeshData& mesh,
                              const glm::vec3& bFL,
                              const glm::vec3& bFR,
                              const glm::vec3& bRR,
                              const glm::vec3& bRL,
                              const glm::vec3& tFL,
                              const glm::vec3& tFR,
                              const glm::vec3& tRR,
                              const glm::vec3& tRL,
                              float emissiveMask = 0.0f) {
    appendHexahedron(mesh, bFL, bFR, bRR, bRL, tFL, tFR, tRR, tRL, emissiveMask);
    appendHexahedron(mesh,
                     mirrorX(bFR),
                     mirrorX(bFL),
                     mirrorX(bRL),
                     mirrorX(bRR),
                     mirrorX(tFR),
                     mirrorX(tFL),
                     mirrorX(tRL),
                     mirrorX(tRR),
                     emissiveMask);
}

/// Appends a symmetric Z-aligned sloped wedge hull (closed 6-face hexahedron).
void appendSymmetricWedge(MeshData& mesh,
                          float zFront,
                          float frontHalfW,
                          float frontBotY,
                          float frontTopY,
                          float zRear,
                          float rearHalfW,
                          float rearBotY,
                          float rearTopY,
                          float emissiveMask = 0.0f) {
    appendHexahedron(mesh,
                     {-frontHalfW, frontBotY, zFront},
                     {frontHalfW, frontBotY, zFront},
                     {rearHalfW, rearBotY, zRear},
                     {-rearHalfW, rearBotY, zRear},
                     {-frontHalfW, frontTopY, zFront},
                     {frontHalfW, frontTopY, zFront},
                     {rearHalfW, rearTopY, zRear},
                     {-rearHalfW, rearTopY, zRear},
                     emissiveMask);
}

/// Appends a sharp closed triangular prism blade facing +Z (base) with edge at (fB, fT).
void appendWedgeBlade(MeshData& mesh,
                      const glm::vec3& rBL,
                      const glm::vec3& rBR,
                      const glm::vec3& rTL,
                      const glm::vec3& rTR,
                      const glm::vec3& fB,
                      const glm::vec3& fT,
                      float emissiveMask = 0.0f) {
    mesh_prim::appendQuadAuto(mesh, rBL, rBR, rTR, rTL, emissiveMask);  // Base face
    mesh_prim::appendQuadAuto(mesh, fB, rBL, rTL, fT, emissiveMask);    // Left bevel
    mesh_prim::appendQuadAuto(mesh, rBR, fB, fT, rTR, emissiveMask);    // Right bevel
    mesh_prim::appendTriAuto(mesh, rTL, rTR, fT, emissiveMask);         // Top cap
    mesh_prim::appendTriAuto(mesh, rBR, rBL, fB, emissiveMask);         // Bottom cap
}

void appendMirroredWedgeBlade(MeshData& mesh,
                              const glm::vec3& rBL,
                              const glm::vec3& rBR,
                              const glm::vec3& rTL,
                              const glm::vec3& rTR,
                              const glm::vec3& fB,
                              const glm::vec3& fT,
                              float emissiveMask = 0.0f) {
    appendWedgeBlade(mesh, rBL, rBR, rTL, rTR, fB, fT, emissiveMask);
    appendWedgeBlade(mesh,
                     mirrorX(rBR),
                     mirrorX(rBL),
                     mirrorX(rTR),
                     mirrorX(rTL),
                     mirrorX(fB),
                     mirrorX(fT),
                     emissiveMask);
}

/// Appends a closed 4-sided spear pyramid pointing toward -Z.
void appendForwardSpear(MeshData& mesh,
                        float zBase,
                        float halfW,
                        float yBot,
                        float yTop,
                        float zTip,
                        float yTip,
                        float emissiveMask = 0.0f) {
    const glm::vec3 bL(-halfW, yBot, zBase);
    const glm::vec3 bR(halfW, yBot, zBase);
    const glm::vec3 tR(halfW, yTop, zBase);
    const glm::vec3 tL(-halfW, yTop, zBase);
    const glm::vec3 tip(0.0f, yTip, zTip);

    mesh_prim::appendQuadAuto(mesh, bL, bR, tR, tL, emissiveMask);
    mesh_prim::appendTriAuto(mesh, bL, tip, bR, emissiveMask);
    mesh_prim::appendTriAuto(mesh, tR, tip, tL, emissiveMask);
    mesh_prim::appendTriAuto(mesh, tL, tip, bL, emissiveMask);
    mesh_prim::appendTriAuto(mesh, bR, tip, tR, emissiveMask);
}

/// Builds a deep-dish muscle wheel with recessed conical barrel and glowing center hub.
void appendDeepDishWheelX(MeshData& mesh,
                          float radius,
                          float width,
                          int32_t segments) {
    const int32_t segs = std::max(6, segments);
    const float halfW = width * 0.5f;
    const float dishX = halfW - 0.06f;
    const float rimRadius = radius * 0.66f;

    for (int32_t i = 0; i < segs; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * mesh_prim::kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * mesh_prim::kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);
        const glm::vec3 nOuter =
            mesh_prim::safeNormalize(glm::vec3(0.0f, std::sin((a0 + a1) * 0.5f), std::cos((a0 + a1) * 0.5f)));

        // Outer rubber tire tread
        mesh_prim::appendQuad(mesh,
                              {-halfW, radius * s0, radius * c0},
                              {halfW, radius * s0, radius * c0},
                              {halfW, radius * s1, radius * c1},
                              {-halfW, radius * s1, radius * c1},
                              nOuter,
                              0.0f);

        // Conical deep-dish barrel lip (+X and -X)
        mesh_prim::appendQuadAuto(mesh,
                                  {halfW, radius * s0, radius * c0},
                                  {dishX, rimRadius * s0, rimRadius * c0},
                                  {dishX, rimRadius * s1, rimRadius * c1},
                                  {halfW, radius * s1, radius * c1},
                                  0.0f);
        mesh_prim::appendQuadAuto(mesh,
                                  {-halfW, radius * s1, radius * c1},
                                  {-dishX, rimRadius * s1, rimRadius * c1},
                                  {-dishX, rimRadius * s0, rimRadius * c0},
                                  {-halfW, radius * s0, radius * c0},
                                  0.0f);

        // Recessed glowing turbine spoke disc
        const float emissive = (i % 2 == 0) ? 1.15f : 0.78f;
        mesh_prim::appendTri(mesh,
                             {dishX, 0.0f, 0.0f},
                             {dishX, rimRadius * s1, rimRadius * c1},
                             {dishX, rimRadius * s0, rimRadius * c0},
                             {1.0f, 0.0f, 0.0f},
                             emissive);
        mesh_prim::appendTri(mesh,
                             {-dishX, 0.0f, 0.0f},
                             {-dishX, rimRadius * s0, rimRadius * c0},
                             {-dishX, rimRadius * s1, rimRadius * c1},
                             {-1.0f, 0.0f, 0.0f},
                             emissive);
    }
}

/// Builds a hypercar wheel with 12-segment dark tire and proud 6-sided glowing hex neon rim.
void appendHexRimWheelX(MeshData& mesh,
                        float radius,
                        float width) {
    constexpr int32_t kTireSegs = 12;
    constexpr int32_t kHexSegs = 6;
    const float halfW = width * 0.5f;
    const float hexOuterR = radius * 0.70f;
    const float hexInnerR = radius * 0.44f;

    for (int32_t i = 0; i < kTireSegs; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(kTireSegs)) * mesh_prim::kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(kTireSegs)) * mesh_prim::kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);
        const glm::vec3 nOuter =
            mesh_prim::safeNormalize(glm::vec3(0.0f, std::sin((a0 + a1) * 0.5f), std::cos((a0 + a1) * 0.5f)));

        mesh_prim::appendQuad(mesh,
                              {-halfW, radius * s0, radius * c0},
                              {halfW, radius * s0, radius * c0},
                              {halfW, radius * s1, radius * c1},
                              {-halfW, radius * s1, radius * c1},
                              nOuter,
                              0.0f);

        // Dark recessed brake disc backing
        mesh_prim::appendTri(mesh,
                             {halfW, 0.0f, 0.0f},
                             {halfW, radius * s1, radius * c1},
                             {halfW, radius * s0, radius * c0},
                             {1.0f, 0.0f, 0.0f},
                             0.0f);
        mesh_prim::appendTri(mesh,
                             {-halfW, 0.0f, 0.0f},
                             {-halfW, radius * s0, radius * c0},
                             {-halfW, radius * s1, radius * c1},
                             {-1.0f, 0.0f, 0.0f},
                             0.0f);
    }

    // 6-sided hexagonal glowing neon rim ring on +X and -X wheel faces
    const float xPos = halfW + 0.010f;
    const float xNeg = -halfW - 0.010f;
    for (int32_t k = 0; k < kHexSegs; ++k) {
        const float a0 = (static_cast<float>(k) / static_cast<float>(kHexSegs)) * mesh_prim::kTwoPi;
        const float a1 = (static_cast<float>(k + 1) / static_cast<float>(kHexSegs)) * mesh_prim::kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        mesh_prim::appendQuad(mesh,
                              {xPos, hexInnerR * s0, hexInnerR * c0},
                              {xPos, hexInnerR * s1, hexInnerR * c1},
                              {xPos, hexOuterR * s1, hexOuterR * c1},
                              {xPos, hexOuterR * s0, hexOuterR * c0},
                              {1.0f, 0.0f, 0.0f},
                              1.25f);
        mesh_prim::appendQuad(mesh,
                              {xNeg, hexInnerR * s0, hexInnerR * c0},
                              {xNeg, hexOuterR * s0, hexOuterR * c0},
                              {xNeg, hexOuterR * s1, hexOuterR * c1},
                              {xNeg, hexInnerR * s1, hexInnerR * c1},
                              {-1.0f, 0.0f, 0.0f},
                              1.25f);
    }
}

}  // namespace

VehicleMeshes ProceduralMeshBuilder::buildVector84() {
    VehicleMeshes result;
    result.wheelCount = 4;
    result.isHoverbike = false;
    MeshData& body = result.chassis;

    // 1. Lower sculpted chassis tub (clears wheel height y >= 0.22)
    mesh_prim::appendBox(body, {-0.88f, 0.22f, -2.02f}, {0.88f, 0.46f, 2.08f}, 0.0f);

    // 2. Sloped 80s wedge nose + sharp lower chin splitter
    appendSymmetricWedge(body, -2.24f, 0.86f, 0.24f, 0.35f, -0.55f, 0.92f, 0.24f, 0.66f, 0.0f);
    mesh_prim::appendBox(body, {-0.92f, 0.20f, -2.28f}, {0.92f, 0.25f, -2.02f}, 0.0f);

    // 3. Raked cabin prism + side sill intake pods
    mesh_prim::appendTaperedPrism(body, {0.0f, 0.65f, 0.08f}, 0.88f, 0.64f,
                                  {0.0f, 1.05f, 0.32f}, 0.68f, 0.32f, 0.0f);
    appendMirroredBox(body, 0.86f, 0.99f, 0.28f, 0.52f, -0.58f, 0.68f, 0.0f);

    // 4. Rear fastback haunches + sloped rear deck + 5-slat louvered window
    appendSymmetricWedge(body, 0.64f, 0.72f, 0.46f, 1.03f, 2.12f, 0.94f, 0.46f, 0.68f, 0.0f);
    appendMirroredBox(body, 0.72f, 1.00f, 0.46f, 0.72f, 0.68f, 2.14f, 0.0f);

    for (int i = 0; i < 5; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / 5.5f;
        const float z = 0.74f + t * 1.24f;
        const float y = 1.02f - t * 0.31f;
        const float halfW = 0.65f + t * 0.15f;
        mesh_prim::appendBox(body,
                             {-halfW, y - 0.02f, z - 0.04f},
                             {halfW, y + 0.025f, z + 0.045f},
                             0.0f);
    }

    // 5. Rear pedestal wedge spoiler with endplates
    mesh_prim::appendBox(body, {-0.98f, 0.78f, 1.94f}, {0.98f, 0.85f, 2.16f}, 0.0f);
    appendMirroredBox(body, 0.72f, 0.82f, 0.68f, 0.79f, 1.99f, 2.13f, 0.0f);
    appendMirroredBox(body, 0.95f, 1.01f, 0.70f, 0.88f, 1.92f, 2.18f, 0.0f);

    // 6. Emissive neon strips (emissiveMask >= 0.95f)
    mesh_prim::appendBox(body, {-0.94f, 0.48f, 2.10f}, {0.94f, 0.61f, 2.17f}, 1.05f);
    appendMirroredBox(body, 0.24f, 0.62f, 0.24f, 0.32f, 2.10f, 2.16f, 0.95f);
    appendMirroredBox(body, 0.38f, 0.80f, 0.35f, 0.43f, -2.26f, -2.14f, 1.00f);
    appendMirroredBox(body, 0.96f, 1.01f, 0.22f, 0.27f, -1.04f, 1.04f, 1.00f);
    mesh_prim::appendBox(body, {-0.94f, 0.79f, 2.14f}, {0.94f, 0.84f, 2.18f}, 0.95f);

    // 7. Retro 12-segment wheels (48 tris per wheel)
    mesh_prim::appendWheelX(result.wheel, 0.36f, 0.26f, 12, 0.62f, 0.72f, 1.00f);
    result.wheelOffsets = {{
        glm::vec3(-0.95f, 0.36f, -1.32f),
        glm::vec3(0.95f, 0.36f, -1.32f),
        glm::vec3(-0.97f, 0.36f, 1.32f),
        glm::vec3(0.97f, 0.36f, 1.32f),
    }};

    return result;
}

VehicleMeshes ProceduralMeshBuilder::buildApexV8() {
    VehicleMeshes result;
    result.wheelCount = 4;
    result.isHoverbike = false;
    MeshData& body = result.chassis;

    // 1. Muscular chassis core, blunt power hood, and front chin splitter
    mesh_prim::appendBox(body, {-0.88f, 0.24f, -2.14f}, {0.88f, 0.54f, 2.12f}, 0.0f);
    appendSymmetricWedge(body, -2.20f, 0.84f, 0.28f, 0.60f, -0.50f, 0.88f, 0.28f, 0.72f, 0.0f);
    mesh_prim::appendBox(body, {-1.02f, 0.20f, -2.25f}, {1.02f, 0.27f, -2.02f}, 0.0f);

    // 2. Wide flared front & rear overfenders + muscular side beltline sills
    appendMirroredHexahedron(body,
                             {-1.10f, 0.28f, -1.92f}, {-0.86f, 0.28f, -1.92f},
                             {-0.86f, 0.28f, -0.66f}, {-1.10f, 0.28f, -0.66f},
                             {-1.00f, 0.66f, -1.84f}, {-0.82f, 0.66f, -1.84f},
                             {-0.82f, 0.70f, -0.68f}, {-1.00f, 0.70f, -0.68f},
                             0.0f);
    appendMirroredHexahedron(body,
                             {-1.14f, 0.28f, 0.58f}, {-0.86f, 0.28f, 0.58f},
                             {-0.86f, 0.28f, 2.12f}, {-1.14f, 0.28f, 2.12f},
                             {-1.02f, 0.74f, 0.64f}, {-0.82f, 0.74f, 0.64f},
                             {-0.82f, 0.80f, 2.06f}, {-1.02f, 0.80f, 2.06f},
                             0.0f);
    appendMirroredBox(body, 0.86f, 1.00f, 0.30f, 0.60f, -0.68f, 0.60f, 0.0f);

    // 3. Aggressive fastback cabin & rear ducktail lip spoiler
    mesh_prim::appendTaperedPrism(body, {0.0f, 0.70f, 0.14f}, 0.84f, 0.66f,
                                  {0.0f, 1.09f, 0.12f}, 0.68f, 0.36f, 0.0f);
    appendSymmetricWedge(body, 0.46f, 0.70f, 0.54f, 1.08f, 2.08f, 0.86f, 0.54f, 0.76f, 0.0f);
    mesh_prim::appendBox(body, {-0.96f, 0.74f, 1.98f}, {0.96f, 0.87f, 2.18f}, 0.0f);

    // 4. Exposed glowing supercharger intake blower on hood
    mesh_prim::appendBox(body, {-0.24f, 0.64f, -1.66f}, {0.24f, 0.88f, -1.04f}, 0.0f);
    mesh_prim::appendTaperedPrism(body, {0.0f, 0.88f, -1.36f}, 0.25f, 0.28f,
                                  {0.0f, 1.00f, -1.33f}, 0.21f, 0.23f, 0.0f);
    mesh_prim::appendBox(body, {-0.19f, 0.86f, -1.69f}, {0.19f, 0.97f, -1.58f}, 1.35f);
    appendMirroredBox(body, 0.22f, 0.26f, 0.74f, 0.83f, -1.58f, -1.10f, 1.05f);

    // 5. Twin vertical thruster exhausts at rear with glowing plasma cores + corner tail slits
    appendMirroredBox(body, 0.42f, 0.68f, 0.28f, 0.72f, 2.06f, 2.22f, 0.0f);
    appendMirroredBox(body, 0.47f, 0.63f, 0.33f, 0.67f, 2.18f, 2.26f, 1.40f);
    appendMirroredBox(body, 0.72f, 1.04f, 0.58f, 0.67f, 2.08f, 2.16f, 1.10f);

    // 6. Sharp front light slits & side exhaust trim
    appendMirroredBox(body, 0.46f, 0.94f, 0.46f, 0.54f, -2.24f, -2.14f, 1.15f);
    appendMirroredBox(body, 0.98f, 1.05f, 0.24f, 0.32f, -0.58f, 0.62f, 0.95f);

    // 7. Deep-dish muscle wheels (80 tris per wheel)
    appendDeepDishWheelX(result.wheel, 0.37f, 0.32f, 10);
    result.wheelOffsets = {{
        glm::vec3(-1.00f, 0.37f, -1.32f),
        glm::vec3(1.00f, 0.37f, -1.32f),
        glm::vec3(-1.04f, 0.37f, 1.30f),
        glm::vec3(1.04f, 0.37f, 1.30f),
    }};

    return result;
}

VehicleMeshes ProceduralMeshBuilder::buildPulseX() {
    VehicleMeshes result;
    result.wheelCount = 2;
    result.isHoverbike = true;
    MeshData& body = result.chassis;

    // 1. Sleek monocoque central keel & front hover cowl + forward spear prow
    appendSymmetricWedge(body, -1.62f, 0.22f, 0.42f, 0.66f, 1.54f, 0.28f, 0.42f, 0.66f, 0.0f);
    appendSymmetricWedge(body, -1.82f, 0.14f, 0.48f, 0.58f, -0.64f, 0.34f, 0.48f, 0.84f, 0.0f);
    appendForwardSpear(body, -1.82f, 0.14f, 0.48f, 0.58f, -2.06f, 0.52f, 0.0f);

    // 2. Sharp forward-swept glowing canopy + rear rider spine fairing + side visor rails
    appendHexahedron(body,
                     {-0.26f, 0.78f, -0.82f}, {0.26f, 0.78f, -0.82f},
                     {0.28f, 0.86f, 0.02f}, {-0.28f, 0.86f, 0.02f},
                     {-0.16f, 0.90f, -0.96f}, {0.16f, 0.90f, -0.96f},
                     {0.18f, 1.18f, -0.22f}, {-0.18f, 1.18f, -0.22f},
                     1.05f);
    appendSymmetricWedge(body, -0.22f, 0.24f, 0.82f, 1.18f, 0.76f, 0.18f, 0.82f, 0.88f, 0.0f);
    appendMirroredHexahedron(body,
                             {-0.29f, 0.76f, -0.86f}, {-0.22f, 0.76f, -0.86f},
                             {-0.22f, 0.88f, 0.08f}, {-0.29f, 0.88f, 0.08f},
                             {-0.26f, 0.82f, -0.92f}, {-0.20f, 0.82f, -0.92f},
                             {-0.20f, 0.95f, 0.02f}, {-0.26f, 0.95f, 0.02f},
                             1.15f);

    // 3. Slim structural dorsal spine & glowing spine strip + side intake pods
    mesh_prim::appendBox(body, {-0.07f, 0.64f, 0.42f}, {0.07f, 0.86f, 1.62f}, 0.0f);
    mesh_prim::appendBox(body, {-0.035f, 0.86f, 0.66f}, {0.035f, 0.92f, 1.60f}, 1.15f);
    appendMirroredHexahedron(body,
                             {-0.38f, 0.48f, -0.66f}, {-0.22f, 0.48f, -0.66f},
                             {-0.22f, 0.48f, 0.88f}, {-0.38f, 0.48f, 0.88f},
                             {-0.32f, 0.76f, -0.56f}, {-0.20f, 0.76f, -0.56f},
                             {-0.20f, 0.76f, 0.82f}, {-0.32f, 0.76f, 0.82f},
                             0.0f);

    // 4. Twin swept rear stabilizer fins with glowing trailing edges
    appendMirroredHexahedron(body,
                             {-0.22f, 0.72f, 0.84f}, {-0.14f, 0.72f, 0.84f},
                             {-0.14f, 0.72f, 1.64f}, {-0.22f, 0.72f, 1.64f},
                             {-0.49f, 1.30f, 1.26f}, {-0.42f, 1.30f, 1.26f},
                             {-0.42f, 1.30f, 1.82f}, {-0.49f, 1.30f, 1.82f},
                             0.0f);
    appendMirroredHexahedron(body,
                             {-0.21f, 0.72f, 1.60f}, {-0.15f, 0.72f, 1.60f},
                             {-0.15f, 0.72f, 1.68f}, {-0.21f, 0.72f, 1.68f},
                             {-0.48f, 1.30f, 1.78f}, {-0.43f, 1.30f, 1.78f},
                             {-0.43f, 1.30f, 1.86f}, {-0.48f, 1.30f, 1.86f},
                             1.20f);

    // 5. Rear thruster core & front laser slit
    mesh_prim::appendBox(body, {-0.12f, 0.54f, 1.60f}, {0.12f, 0.70f, 1.74f}, 1.35f);
    mesh_prim::appendBox(body, {-0.11f, 0.50f, -1.94f}, {0.11f, 0.56f, -1.80f}, 1.25f);

    // 6. Horizontal hovering plasma glow rings + inner emitter hubs (2x)
    mesh_prim::appendTorusY(result.wheel, {0.0f, 0.0f, 0.0f}, 0.44f, 0.065f, 12, 5, 1.25f);
    mesh_prim::appendCylinderY(result.wheel, {0.0f, -0.05f, 0.0f}, 0.22f, 0.16f, 0.11f, 8, 0.0f);
    mesh_prim::appendCylinderY(result.wheel, {0.0f, -0.07f, 0.0f}, 0.12f, 0.12f, 0.15f, 6, 1.40f);

    result.wheelOffsets = {{
        glm::vec3(0.0f, 0.34f, -1.24f),
        glm::vec3(0.0f, 0.34f, 1.24f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
    }};

    return result;
}

VehicleMeshes ProceduralMeshBuilder::buildHyperionGT() {
    VehicleMeshes result;
    result.wheelCount = 4;
    result.isHoverbike = false;
    result.activeWingRestOffset = glm::vec3(0.0f, 0.86f, 1.88f);
    result.activeWingOverdriveOffset = glm::vec3(0.0f, 0.28f, 0.08f);
    result.activeWingOverdrivePitchDeg = -14.0f;

    MeshData& body = result.chassis;

    // 1. Low hypercar floor, swept front nose, and razor chin splitter
    mesh_prim::appendBox(body, {-0.90f, 0.20f, -2.18f}, {0.90f, 0.36f, 2.12f}, 0.0f);
    appendSymmetricWedge(body, -2.32f, 0.64f, 0.22f, 0.31f, -0.58f, 0.88f, 0.22f, 0.56f, 0.0f);
    mesh_prim::appendBox(body, {-0.96f, 0.19f, -2.36f}, {0.96f, 0.24f, -2.14f}, 0.0f);

    // 2. Low sculpted teardrop cockpit + glowing canopy outline trim
    appendSymmetricWedge(body, -0.92f, 0.56f, 0.52f, 0.58f, 0.26f, 0.66f, 0.52f, 0.94f, 0.0f);
    appendSymmetricWedge(body, 0.26f, 0.66f, 0.52f, 0.94f, 1.12f, 0.34f, 0.52f, 0.68f, 0.0f);
    appendMirroredHexahedron(body,
                             {-0.46f, 0.88f, -0.36f}, {-0.41f, 0.88f, -0.36f},
                             {-0.41f, 0.88f, 0.24f}, {-0.46f, 0.88f, 0.24f},
                             {-0.44f, 0.93f, -0.32f}, {-0.39f, 0.93f, -0.32f},
                             {-0.39f, 0.93f, 0.22f}, {-0.44f, 0.93f, 0.22f},
                             0.95f);

    // 3. Sweeping side aero intakes, front wheel pods, and sculpted rear haunches
    appendMirroredHexahedron(body,
                             {-1.04f, 0.22f, -1.86f}, {-0.76f, 0.22f, -1.86f},
                             {-0.76f, 0.22f, -0.78f}, {-1.04f, 0.22f, -0.78f},
                             {-0.96f, 0.54f, -1.78f}, {-0.74f, 0.54f, -1.78f},
                             {-0.74f, 0.56f, -0.82f}, {-0.96f, 0.56f, -0.82f},
                             0.0f);
    appendMirroredHexahedron(body,
                             {-0.94f, 0.24f, -0.68f}, {-0.72f, 0.24f, -0.68f},
                             {-0.76f, 0.24f, 0.72f}, {-1.09f, 0.24f, 0.72f},
                             {-0.88f, 0.54f, -0.62f}, {-0.70f, 0.54f, -0.62f},
                             {-0.74f, 0.64f, 0.72f}, {-1.04f, 0.64f, 0.72f},
                             0.0f);
    appendMirroredBox(body, 0.98f, 1.09f, 0.34f, 0.54f, 0.22f, 0.30f, 1.10f);
    appendMirroredHexahedron(body,
                             {-1.08f, 0.24f, 0.68f}, {-0.68f, 0.24f, 0.68f},
                             {-0.68f, 0.24f, 2.10f}, {-1.08f, 0.24f, 2.10f},
                             {-0.98f, 0.68f, 0.72f}, {-0.62f, 0.68f, 0.72f},
                             {-0.62f, 0.68f, 2.04f}, {-0.98f, 0.68f, 2.04f},
                             0.0f);

    // 4. Central dorsal aero spine & glowing spine razor strip
    mesh_prim::appendTaperedPrism(body, {0.0f, 0.62f, 1.04f}, 0.06f, 0.78f,
                                  {0.0f, 0.98f, 1.08f}, 0.02f, 0.58f, 0.0f);
    mesh_prim::appendBox(body, {-0.022f, 0.96f, 0.52f}, {0.022f, 1.02f, 1.66f}, 1.15f);

    // 5. Triple vertical/angled tail-light blades on each side of rear (6 blades total)
    for (int k = 0; k < 3; ++k) {
        const float kf = static_cast<float>(k);
        const float bx = 0.50f + kf * 0.19f;
        const float bz = 2.09f - kf * 0.03f;
        appendMirroredWedgeBlade(body,
                                 {-(bx + 0.035f), 0.42f, bz + 0.09f},
                                 {-(bx - 0.035f), 0.42f, bz + 0.09f},
                                 {-(bx + 0.085f), 0.66f, bz + 0.11f},
                                 {-(bx + 0.015f), 0.66f, bz + 0.11f},
                                 {-(bx), 0.42f, bz},
                                 {-(bx + 0.05f), 0.66f, bz + 0.02f},
                                 1.35f);
    }

    // 6. Razor front DRL blades & rear diffuser light bar
    appendMirroredWedgeBlade(body,
                             {-0.88f, 0.31f, -2.04f},
                             {-0.44f, 0.31f, -2.20f},
                             {-0.86f, 0.39f, -2.02f},
                             {-0.44f, 0.39f, -2.18f},
                             {-0.64f, 0.31f, -2.33f},
                             {-0.64f, 0.39f, -2.30f},
                             1.25f);
    mesh_prim::appendBox(body, {-0.38f, 0.22f, 2.08f}, {0.38f, 0.28f, 2.15f}, 1.05f);

    // 7. Glowing 6-sided hexagonal wheel rims (72 tris per wheel)
    appendHexRimWheelX(result.wheel, 0.36f, 0.28f);
    result.wheelOffsets = {{
        glm::vec3(-0.96f, 0.36f, -1.36f),
        glm::vec3(0.96f, 0.36f, -1.36f),
        glm::vec3(-1.00f, 0.36f, 1.32f),
        glm::vec3(1.00f, 0.36f, 1.32f),
    }};

    // 8. Separate activeWing split rear wing sub-mesh centered around local origin (0,0,0)
    MeshData& wing = result.activeWing;
    appendMirroredHexahedron(wing,
                             {-1.04f, -0.01f, -0.14f}, {-0.14f, -0.03f, -0.18f},
                             {-0.14f, -0.03f, 0.16f}, {-1.04f, -0.01f, 0.20f},
                             {-1.04f, 0.055f, -0.12f}, {-0.14f, 0.03f, -0.16f},
                             {-0.14f, 0.03f, 0.16f}, {-1.04f, 0.055f, 0.20f},
                             0.0f);
    appendMirroredBox(wing, 0.30f, 0.38f, -0.20f, -0.02f, -0.10f, 0.08f, 0.0f);
    appendMirroredBox(wing, 1.01f, 1.07f, -0.08f, 0.12f, -0.16f, 0.22f, 0.0f);
    appendMirroredHexahedron(wing,
                             {-1.02f, 0.01f, 0.19f}, {-0.15f, -0.015f, 0.15f},
                             {-0.15f, -0.015f, 0.20f}, {-1.02f, 0.01f, 0.24f},
                             {-1.02f, 0.055f, 0.19f}, {-0.15f, 0.03f, 0.15f},
                             {-0.15f, 0.03f, 0.20f}, {-1.02f, 0.055f, 0.24f},
                             1.25f);

    return result;
}

VehicleMeshes ProceduralMeshBuilder::buildVehicle(VehicleId id) {
    switch (id) {
        case VehicleId::Vector84:
            return buildVector84();
        case VehicleId::ApexV8:
            return buildApexV8();
        case VehicleId::PulseX:
            return buildPulseX();
        case VehicleId::HyperionGT:
            return buildHyperionGT();
    }
    return buildVector84();
}

}  // namespace neon
