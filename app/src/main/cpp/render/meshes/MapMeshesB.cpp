#include "render/ProceduralMeshBuilder.hpp"
#include "render/meshes/MeshPrimitives.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace neon {

namespace {

using mesh_prim::kPi;
using mesh_prim::kTwoPi;

glm::vec2 tunnelInwardNormal2D(const glm::vec2& pt, const glm::vec2& center) noexcept {
    const glm::vec2 d = center - pt;
    const float lenSq = glm::dot(d, d);
    if (lenSq < 1e-8f) {
        return glm::vec2(0.0f, 1.0f);
    }
    return d / std::sqrt(lenSq);
}

void appendExtrudedTunnelProfile(MeshData& mesh,
                                 const std::array<glm::vec2, 8>& profile,
                                 float zStart,
                                 float zEnd,
                                 int32_t segments,
                                 float emissiveMask,
                                 float vScale) {
    const int32_t segs = std::max(1, segments);
    for (int32_t s = 0; s < segs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(segs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(segs);
        const float z0 = zStart + (zEnd - zStart) * t0;
        const float z1 = zStart + (zEnd - zStart) * t1;
        const float v0 = t0 * vScale;
        const float v1 = t1 * vScale;

        for (std::size_t i = 0; i < profile.size(); ++i) {
            const std::size_t next = (i + 1u) % profile.size();
            const glm::vec3 p0(profile[i].x, profile[i].y, z0);
            const glm::vec3 p1(profile[next].x, profile[next].y, z0);
            const glm::vec3 p2(profile[next].x, profile[next].y, z1);
            const glm::vec3 p3(profile[i].x, profile[i].y, z1);
            const float u0 = static_cast<float>(i) / static_cast<float>(profile.size());
            const float u1 = static_cast<float>(i + 1u) / static_cast<float>(profile.size());
            mesh_prim::appendQuadAuto(mesh, p0, p1, p2, p3, emissiveMask, {u0, v0}, {u1, v1});
        }
    }
}

void appendLongitudinalConduitStrip(MeshData& mesh,
                                    const glm::vec2& center2D,
                                    const glm::vec2& inwardDir2D,
                                    float halfWidth,
                                    float zStart,
                                    float zEnd,
                                    int32_t segments,
                                    float emissiveMask,
                                    float uBandNorm) {
    const glm::vec2 tan2D(-inwardDir2D.y, inwardDir2D.x);
    const glm::vec2 left2D = center2D - tan2D * halfWidth;
    const glm::vec2 right2D = center2D + tan2D * halfWidth;
    const glm::vec3 nInward(inwardDir2D.x, inwardDir2D.y, 0.0f);
    const int32_t segs = std::max(1, segments);

    for (int32_t s = 0; s < segs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(segs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(segs);
        const float z0 = zStart + (zEnd - zStart) * t0;
        const float z1 = zStart + (zEnd - zStart) * t1;

        const glm::vec3 p0(left2D.x, left2D.y, z0);
        const glm::vec3 p1(right2D.x, right2D.y, z0);
        const glm::vec3 p2(right2D.x, right2D.y, z1);
        const glm::vec3 p3(left2D.x, left2D.y, z1);
        mesh_prim::appendQuad(mesh, p0, p1, p2, p3, nInward, emissiveMask,
                              {uBandNorm, t0 * 24.0f}, {uBandNorm, t1 * 24.0f});
    }
}

void appendLongitudinalRailPrism(MeshData& mesh,
                                 const glm::vec2& center2D,
                                 const glm::vec2& inwardDir2D,
                                 float halfWidth,
                                 float height,
                                 float zStart,
                                 float zEnd,
                                 int32_t segments,
                                 float emissiveMask,
                                 float uBandNorm) {
    const glm::vec2 tan2D(-inwardDir2D.y, inwardDir2D.x);
    const glm::vec2 baseL = center2D - tan2D * halfWidth;
    const glm::vec2 baseR = center2D + tan2D * halfWidth;
    const glm::vec2 topL = baseL + inwardDir2D * height * 0.8f - tan2D * (halfWidth * 0.25f);
    const glm::vec2 topR = baseR + inwardDir2D * height * 0.8f + tan2D * (halfWidth * 0.25f);
    const int32_t segs = std::max(1, segments);

    for (int32_t s = 0; s < segs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(segs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(segs);
        const float z0 = zStart + (zEnd - zStart) * t0;
        const float z1 = zStart + (zEnd - zStart) * t1;

        mesh_prim::appendQuadAuto(mesh,
                                  {topL.x, topL.y, z0},
                                  {topR.x, topR.y, z0},
                                  {topR.x, topR.y, z1},
                                  {topL.x, topL.y, z1},
                                  emissiveMask,
                                  {uBandNorm, t0 * 20.0f},
                                  {uBandNorm, t1 * 20.0f});
        mesh_prim::appendQuadAuto(mesh,
                                  {baseL.x, baseL.y, z0},
                                  {topL.x, topL.y, z0},
                                  {topL.x, topL.y, z1},
                                  {baseL.x, baseL.y, z1},
                                  emissiveMask * 0.85f,
                                  {uBandNorm, t0 * 20.0f},
                                  {uBandNorm, t1 * 20.0f});
        mesh_prim::appendQuadAuto(mesh,
                                  {topR.x, topR.y, z0},
                                  {baseR.x, baseR.y, z0},
                                  {baseR.x, baseR.y, z1},
                                  {topR.x, topR.y, z1},
                                  emissiveMask * 0.85f,
                                  {uBandNorm, t0 * 20.0f},
                                  {uBandNorm, t1 * 20.0f});
    }
}

void appendWarpChevron(MeshData& mesh,
                       const glm::vec2& facetCenter2D,
                       const glm::vec2& inwardDir2D,
                       float zTip,
                       float halfSpan,
                       float zSweep,
                       float barThickness,
                       float emissiveMask,
                       float uBandNorm) {
    const glm::vec2 tan2D(-inwardDir2D.y, inwardDir2D.x);
    const glm::vec2 pCenter = facetCenter2D + inwardDir2D * 0.25f;

    auto emitBlade = [&](float sideSign) {
        const glm::vec2 tip = pCenter;
        const glm::vec2 wing = pCenter + tan2D * (sideSign * halfSpan);
        const glm::vec2 tipInner = tip + inwardDir2D * barThickness;
        const glm::vec2 wingInner = wing + inwardDir2D * barThickness;

        const glm::vec3 a0(tip.x, tip.y, zTip);
        const glm::vec3 a1(tip.x, tip.y, zTip + 0.55f);
        const glm::vec3 b0(wing.x, wing.y, zTip + zSweep);
        const glm::vec3 b1(wing.x, wing.y, zTip + zSweep + 0.55f);

        const glm::vec3 ai0(tipInner.x, tipInner.y, zTip);
        const glm::vec3 ai1(tipInner.x, tipInner.y, zTip + 0.55f);
        const glm::vec3 bi0(wingInner.x, wingInner.y, zTip + zSweep);
        const glm::vec3 bi1(wingInner.x, wingInner.y, zTip + zSweep + 0.55f);

        if (sideSign > 0.0f) {
            mesh_prim::appendQuadAuto(mesh, ai0, bi0, bi1, ai1, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
            mesh_prim::appendQuadAuto(mesh, a0, b0, bi0, ai0, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
            mesh_prim::appendQuadAuto(mesh, ai1, bi1, b1, a1, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
            mesh_prim::appendQuadAuto(mesh, b0, a0, a1, b1, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
        } else {
            mesh_prim::appendQuadAuto(mesh, bi0, ai0, ai1, bi1, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
            mesh_prim::appendQuadAuto(mesh, b0, a0, ai0, bi0, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
            mesh_prim::appendQuadAuto(mesh, bi1, ai1, a1, b1, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
            mesh_prim::appendQuadAuto(mesh, a0, b0, b1, a1, emissiveMask,
                                      {uBandNorm, 0.0f}, {uBandNorm, 1.0f});
        }
    };

    emitBlade(-1.0f);
    emitBlade(+1.0f);
}

void appendOctagonalTunnelRib(MeshData& mesh) {
    // Beveled structural octagonal arch ring + glowing inner laser edge ring.
    // Bottom edge sits strictly below y = -0.4f so it never clips the road surface.
    const std::array<glm::vec2, 8> ribOuter = {{
        {-6.60f, -0.60f},
        { 6.60f, -0.60f},
        {11.15f,  2.85f},
        {10.55f,  8.25f},
        { 4.65f, 13.55f},
        {-4.65f, 13.55f},
        {-10.55f, 8.25f},
        {-11.15f, 2.85f},
    }};
    const std::array<glm::vec2, 8> ribInner = {{
        {-6.00f, -0.48f},
        { 6.00f, -0.48f},
        {10.05f,  2.95f},
        { 9.52f,  7.68f},
        { 4.18f, 12.45f},
        {-4.18f, 12.45f},
        {-9.52f,  7.68f},
        {-10.05f, 2.95f},
    }};
    const std::array<glm::vec2, 8> ribLaser = {{
        {-5.82f, -0.42f},
        { 5.82f, -0.42f},
        { 9.76f,  2.98f},
        { 9.25f,  7.52f},
        { 4.05f, 12.16f},
        {-4.05f, 12.16f},
        {-9.25f,  7.52f},
        {-9.76f,  2.98f},
    }};

    constexpr float kOuterHalfZ = 0.44f;
    constexpr float kInnerHalfZ = 0.24f;
    constexpr float kLaserHalfZ = 0.11f;

    for (std::size_t i = 0; i < 8u; ++i) {
        const std::size_t next = (i + 1u) % 8u;
        const float u0 = static_cast<float>(i) / 8.0f;
        const float u1 = static_cast<float>(i + 1u) / 8.0f;

        const glm::vec3 o0F(ribOuter[i].x, ribOuter[i].y, +kOuterHalfZ);
        const glm::vec3 o1F(ribOuter[next].x, ribOuter[next].y, +kOuterHalfZ);
        const glm::vec3 o0B(ribOuter[i].x, ribOuter[i].y, -kOuterHalfZ);
        const glm::vec3 o1B(ribOuter[next].x, ribOuter[next].y, -kOuterHalfZ);

        const glm::vec3 i0F(ribInner[i].x, ribInner[i].y, +kInnerHalfZ);
        const glm::vec3 i1F(ribInner[next].x, ribInner[next].y, +kInnerHalfZ);
        const glm::vec3 i0B(ribInner[i].x, ribInner[i].y, -kInnerHalfZ);
        const glm::vec3 i1B(ribInner[next].x, ribInner[next].y, -kInnerHalfZ);

        // Beveled dark structural arch body (emissiveMask = 0.0f)
        mesh_prim::appendQuadAuto(mesh, o0F, o1F, i1F, i0F, 0.0f, {u0, 0.0f}, {u1, 0.5f});
        mesh_prim::appendQuadAuto(mesh, i0B, i1B, o1B, o0B, 0.0f, {u0, 0.0f}, {u1, 0.5f});
        mesh_prim::appendQuadAuto(mesh, o0B, o1B, o1F, o0F, 0.0f, {u0, 0.0f}, {u1, 1.0f});
        mesh_prim::appendQuadAuto(mesh, i0F, i1F, i1B, i0B, 0.0f, {u0, 0.5f}, {u1, 1.0f});

        // Glowing inner laser edge ring protruding inward (emissiveMask = 1.65f)
        const glm::vec3 i0LF(ribInner[i].x, ribInner[i].y, +kLaserHalfZ);
        const glm::vec3 i1LF(ribInner[next].x, ribInner[next].y, +kLaserHalfZ);
        const glm::vec3 i0LB(ribInner[i].x, ribInner[i].y, -kLaserHalfZ);
        const glm::vec3 i1LB(ribInner[next].x, ribInner[next].y, -kLaserHalfZ);

        const glm::vec3 l0F(ribLaser[i].x, ribLaser[i].y, +kLaserHalfZ);
        const glm::vec3 l1F(ribLaser[next].x, ribLaser[next].y, +kLaserHalfZ);
        const glm::vec3 l0B(ribLaser[i].x, ribLaser[i].y, -kLaserHalfZ);
        const glm::vec3 l1B(ribLaser[next].x, ribLaser[next].y, -kLaserHalfZ);

        mesh_prim::appendQuadAuto(mesh, i0LF, i1LF, l1F, l0F, 1.55f, {u0, 0.0f}, {u1, 1.0f});
        mesh_prim::appendQuadAuto(mesh, l0B, l1B, i1LB, i0LB, 1.55f, {u0, 0.0f}, {u1, 1.0f});
        mesh_prim::appendQuadAuto(mesh, l0F, l1F, l1B, l0B, 1.80f, {u0, 0.0f}, {u1, 1.0f});
    }
}

void appendSymmetricSpeedFin(MeshData& mesh) {
    // Oriented for right lower octagon wall (+X base -> -X/+Y inward tip), mirrored cleanly via yaw=PI.
    const glm::vec3 baseBotF(0.90f, -0.52f, -0.62f);
    const glm::vec3 baseBotR(0.90f, -0.52f, 0.62f);
    const glm::vec3 baseTopF(0.68f, 0.68f, -0.54f);
    const glm::vec3 baseTopR(0.68f, 0.68f, 0.54f);

    const glm::vec3 midBotF(-0.35f, 0.08f, -0.92f);
    const glm::vec3 midBotR(-0.35f, 0.08f, 0.92f);
    const glm::vec3 midTopF(-0.48f, 0.96f, -0.82f);
    const glm::vec3 midTopR(-0.48f, 0.96f, 0.82f);

    mesh_prim::appendQuadAuto(mesh, baseBotR, baseBotF, baseTopF, baseTopR, 0.0f);
    mesh_prim::appendQuadAuto(mesh, midBotF, midBotR, midTopR, midTopF, 0.0f);
    mesh_prim::appendQuadAuto(mesh, baseTopF, midTopF, midTopR, baseTopR, 0.0f);
    mesh_prim::appendQuadAuto(mesh, midBotF, baseBotF, baseBotR, midBotR, 0.0f);
    mesh_prim::appendQuadAuto(mesh, baseBotF, midBotF, midTopF, baseTopF, 0.0f);
    mesh_prim::appendQuadAuto(mesh, midBotR, baseBotR, baseTopR, midTopR, 0.0f);

    // Razor neon speed-fin blade (emissiveMask = 1.65f)
    const glm::vec3 finRootF(-0.36f, 0.24f, -0.78f);
    const glm::vec3 finRootR(-0.36f, 0.24f, 0.78f);
    const glm::vec3 finRootTopF(-0.44f, 0.82f, -0.68f);
    const glm::vec3 finRootTopR(-0.44f, 0.82f, 0.68f);

    const glm::vec3 finTipF(-1.18f, 0.84f, -1.36f);
    const glm::vec3 finTipR(-1.18f, 0.84f, 1.36f);
    const glm::vec3 finTipTopF(-1.22f, 1.24f, -1.24f);
    const glm::vec3 finTipTopR(-1.22f, 1.24f, 1.24f);

    mesh_prim::appendQuadAuto(mesh, finTipF, finTipR, finTipTopR, finTipTopF, 1.75f);
    mesh_prim::appendQuadAuto(mesh, finRootTopF, finTipTopF, finTipTopR, finRootTopR, 1.55f);
    mesh_prim::appendQuadAuto(mesh, finTipF, finRootF, finRootR, finTipR, 1.55f);
    mesh_prim::appendQuadAuto(mesh, finRootF, finTipF, finTipTopF, finRootTopF, 1.65f);
    mesh_prim::appendQuadAuto(mesh, finTipR, finRootR, finRootTopR, finTipTopR, 1.65f);
}

uint32_t xorshift32(uint32_t& state) noexcept {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

float randRange(uint32_t& state, float lo, float hi) noexcept {
    const float u = static_cast<float>(xorshift32(state) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    return lo + (hi - lo) * u;
}

void appendOctahedronStar(MeshData& mesh,
                          const glm::vec3& center,
                          float radius,
                          float emissiveMask,
                          const glm::vec2& starUv) {
    const float r = std::max(0.08f, radius);
    const glm::vec3 top(center.x, center.y + r * 1.25f, center.z);
    const glm::vec3 bot(center.x, center.y - r * 1.25f, center.z);
    const glm::vec3 p0(center.x + r, center.y, center.z);
    const glm::vec3 p1(center.x, center.y, center.z + r);
    const glm::vec3 p2(center.x - r, center.y, center.z);
    const glm::vec3 p3(center.x, center.y, center.z - r);

    const std::array<glm::vec3, 4> ring = {p0, p1, p2, p3};
    for (std::size_t i = 0; i < 4u; ++i) {
        const glm::vec3& a = ring[i];
        const glm::vec3& b = ring[(i + 1u) % 4u];
        mesh_prim::appendTriAuto(mesh, b, a, top, emissiveMask, starUv, starUv, starUv);
        mesh_prim::appendTriAuto(mesh, a, b, bot, emissiveMask, starUv, starUv, starUv);
    }
}

void appendOutwardUvSphere(MeshData& mesh,
                           const glm::vec3& center,
                           float radius,
                           int32_t stacks,
                           int32_t slices,
                           float emissiveMask) {
    const int32_t st = std::max(6, stacks);
    const int32_t sl = std::max(8, slices);
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());

    for (int32_t i = 0; i <= st; ++i) {
        const float v = static_cast<float>(i) / static_cast<float>(st);  // 0=south, 1=north
        const float phi = (1.0f - v) * kPi;
        const float sinPhi = std::sin(phi);
        const float cosPhi = std::cos(phi);

        for (int32_t j = 0; j <= sl; ++j) {
            const float u = static_cast<float>(j) / static_cast<float>(sl);
            const float theta = u * kTwoPi;
            const glm::vec3 n = mesh_prim::safeNormalize(
                glm::vec3(sinPhi * std::cos(theta), cosPhi, sinPhi * std::sin(theta)));
            const glm::vec3 p = center + n * radius;
            mesh.vertices.push_back(Vertex{p, n, glm::vec2(u, v), emissiveMask});
        }
    }

    const int32_t stride = sl + 1;
    for (int32_t i = 0; i < st; ++i) {
        for (int32_t j = 0; j < sl; ++j) {
            const uint32_t i00 = base + static_cast<uint32_t>(i * stride + j);
            const uint32_t i10 = base + static_cast<uint32_t>(i * stride + (j + 1));
            const uint32_t i01 = base + static_cast<uint32_t>((i + 1) * stride + j);
            const uint32_t i11 = base + static_cast<uint32_t>((i + 1) * stride + (j + 1));

            if (i > 0) {
                mesh.indices.push_back(i00);
                mesh.indices.push_back(i01);
                mesh.indices.push_back(i10);
            }
            if (i < st - 1) {
                mesh.indices.push_back(i10);
                mesh.indices.push_back(i01);
                mesh.indices.push_back(i11);
            }
        }
    }
}

void appendTiltedPlanetaryRingBand(MeshData& mesh,
                                   const glm::vec3& center,
                                   const glm::mat3& orientation,
                                   float innerR,
                                   float outerR,
                                   float halfThickness,
                                   int32_t segments,
                                   float emissiveMask,
                                   float bandU) {
    const int32_t segs = std::max(12, segments);
    for (int32_t s = 0; s < segs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(segs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(segs);
        const float a0 = t0 * kTwoPi;
        const float a1 = t1 * kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        auto xform = [&](float r, float c, float sn, float yOff) {
            return center + orientation * glm::vec3(r * c, yOff, r * sn);
        };

        const glm::vec3 iTop0 = xform(innerR, c0, s0, +halfThickness);
        const glm::vec3 iTop1 = xform(innerR, c1, s1, +halfThickness);
        const glm::vec3 oTop0 = xform(outerR, c0, s0, +halfThickness);
        const glm::vec3 oTop1 = xform(outerR, c1, s1, +halfThickness);

        const glm::vec3 iBot0 = xform(innerR, c0, s0, -halfThickness);
        const glm::vec3 iBot1 = xform(innerR, c1, s1, -halfThickness);
        const glm::vec3 oBot0 = xform(outerR, c0, s0, -halfThickness);
        const glm::vec3 oBot1 = xform(outerR, c1, s1, -halfThickness);

        const glm::vec2 uv0(bandU, t0);
        const glm::vec2 uv1(bandU, t1);

        mesh_prim::appendQuadAuto(mesh, iTop0, oTop0, oTop1, iTop1, emissiveMask, uv0, uv1);
        mesh_prim::appendQuadAuto(mesh, oBot0, iBot0, iBot1, oBot1, emissiveMask, uv0, uv1);
        mesh_prim::appendQuadAuto(mesh, iBot0, iTop0, iTop1, iBot1, emissiveMask, uv0, uv1);
        mesh_prim::appendQuadAuto(mesh, oTop0, oBot0, oBot1, oTop1, emissiveMask, uv0, uv1);
    }
}

void appendCircularRingZ(MeshData& mesh,
                         float innerR,
                         float outerR,
                         float halfZ,
                         int32_t segments,
                         float emissiveMask,
                         const glm::vec2& uvOffset = glm::vec2(0.0f)) {
    const int32_t segs = std::max(8, segments);
    for (int32_t s = 0; s < segs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(segs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(segs);
        const float a0 = t0 * kTwoPi;
        const float a1 = t1 * kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        const glm::vec3 iF0(innerR * c0, innerR * s0, +halfZ);
        const glm::vec3 iF1(innerR * c1, innerR * s1, +halfZ);
        const glm::vec3 oF0(outerR * c0, outerR * s0, +halfZ);
        const glm::vec3 oF1(outerR * c1, outerR * s1, +halfZ);

        const glm::vec3 iB0(innerR * c0, innerR * s0, -halfZ);
        const glm::vec3 iB1(innerR * c1, innerR * s1, -halfZ);
        const glm::vec3 oB0(outerR * c0, outerR * s0, -halfZ);
        const glm::vec3 oB1(outerR * c1, outerR * s1, -halfZ);

        const glm::vec2 uv0 = uvOffset + glm::vec2(t0, 0.0f);
        const glm::vec2 uv1 = uvOffset + glm::vec2(t1, 1.0f);

        mesh_prim::appendQuad(mesh, iF0, oF0, oF1, iF1, {0.0f, 0.0f, 1.0f}, emissiveMask, uv0, uv1);
        mesh_prim::appendQuad(mesh, oB0, iB0, iB1, oB1, {0.0f, 0.0f, -1.0f}, emissiveMask, uv0, uv1);
        mesh_prim::appendQuadAuto(mesh, iB0, iF0, iF1, iB1, emissiveMask, uv0, uv1);
        mesh_prim::appendQuadAuto(mesh, oF0, oB0, oB1, oF1, emissiveMask, uv0, uv1);
    }
}

void appendRotatedRingBox(MeshData& mesh,
                          float angleRad,
                          float rMin,
                          float rMax,
                          float halfTan,
                          float halfZ,
                          float emissiveMask,
                          const glm::vec2& uv = glm::vec2(0.5f, 0.5f)) {
    const float c = std::cos(angleRad);
    const float s = std::sin(angleRad);
    auto rot = [&](float r, float tan, float z) {
        return glm::vec3(r * c - tan * s, r * s + tan * c, z);
    };

    const glm::vec3 iLF = rot(rMin, -halfTan, +halfZ);
    const glm::vec3 iRF = rot(rMin, +halfTan, +halfZ);
    const glm::vec3 oRF = rot(rMax, +halfTan, +halfZ);
    const glm::vec3 oLF = rot(rMax, -halfTan, +halfZ);

    const glm::vec3 iLB = rot(rMin, -halfTan, -halfZ);
    const glm::vec3 iRB = rot(rMin, +halfTan, -halfZ);
    const glm::vec3 oRB = rot(rMax, +halfTan, -halfZ);
    const glm::vec3 oLB = rot(rMax, -halfTan, -halfZ);

    mesh_prim::appendQuadAuto(mesh, iLF, iRF, oRF, oLF, emissiveMask, uv, uv);
    mesh_prim::appendQuadAuto(mesh, oLB, oRB, iRB, iLB, emissiveMask, uv, uv);
    mesh_prim::appendQuadAuto(mesh, iLB, iRB, iRF, iLF, emissiveMask, uv, uv);
    mesh_prim::appendQuadAuto(mesh, oLF, oRF, oRB, oLB, emissiveMask, uv, uv);
    mesh_prim::appendQuadAuto(mesh, iLB, iLF, oLF, oLB, emissiveMask, uv, uv);
    mesh_prim::appendQuadAuto(mesh, oRB, oRF, iRF, iRB, emissiveMask, uv, uv);
}

void appendOrbitalBeaconArc(MeshData& mesh,
                            const glm::vec3& center,
                            float radius,
                            int32_t segments) {
    const int32_t segs = std::max(8, segments);
    constexpr float kAngleStart = 0.10f * kPi;
    constexpr float kAngleEnd = 0.90f * kPi;

    for (int32_t s = 0; s < segs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(segs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(segs);
        const float a0 = kAngleStart + (kAngleEnd - kAngleStart) * t0;
        const float a1 = kAngleStart + (kAngleEnd - kAngleStart) * t1;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        // Dark structural orbital truss
        const float rIn = radius - 0.85f;
        const float rOut = radius + 0.85f;
        const float halfZ = 0.90f;

        const glm::vec3 iF0(center.x + rIn * c0, center.y + rIn * s0, center.z + halfZ);
        const glm::vec3 iF1(center.x + rIn * c1, center.y + rIn * s1, center.z + halfZ);
        const glm::vec3 oF0(center.x + rOut * c0, center.y + rOut * s0, center.z + halfZ);
        const glm::vec3 oF1(center.x + rOut * c1, center.y + rOut * s1, center.z + halfZ);

        const glm::vec3 iB0(center.x + rIn * c0, center.y + rIn * s0, center.z - halfZ);
        const glm::vec3 iB1(center.x + rIn * c1, center.y + rIn * s1, center.z - halfZ);
        const glm::vec3 oB0(center.x + rOut * c0, center.y + rOut * s0, center.z - halfZ);
        const glm::vec3 oB1(center.x + rOut * c1, center.y + rOut * s1, center.z - halfZ);

        mesh_prim::appendQuad(mesh, iF0, oF0, oF1, iF1, {0.0f, 0.0f, 1.0f}, 0.0f, {t0, 0.0f}, {t1, 1.0f});
        mesh_prim::appendQuad(mesh, oB0, iB0, iB1, oB1, {0.0f, 0.0f, -1.0f}, 0.0f, {t0, 0.0f}, {t1, 1.0f});
        mesh_prim::appendQuadAuto(mesh, iB0, iF0, iF1, iB1, 0.0f, {t0, 0.0f}, {t1, 1.0f});
        mesh_prim::appendQuadAuto(mesh, oF0, oB0, oB1, oF1, 0.0f, {t0, 0.0f}, {t1, 1.0f});

        // Glowing inner beacon rail
        const float rGlowIn = radius - 1.35f;
        const float rGlowOut = radius - 0.85f;
        const float gZ = 0.35f;
        const glm::vec3 giF0(center.x + rGlowIn * c0, center.y + rGlowIn * s0, center.z + gZ);
        const glm::vec3 giF1(center.x + rGlowIn * c1, center.y + rGlowIn * s1, center.z + gZ);
        const glm::vec3 goF0(center.x + rGlowOut * c0, center.y + rGlowOut * s0, center.z + gZ);
        const glm::vec3 goF1(center.x + rGlowOut * c1, center.y + rGlowOut * s1, center.z + gZ);
        mesh_prim::appendQuad(mesh, giF0, goF0, goF1, giF1, {0.0f, 0.0f, 1.0f}, 1.30f,
                              {t0, 0.25f}, {t1, 0.75f});
    }

    // 16 audio-reactive beacon pylons along the arc (uv.x encodes FFT band)
    constexpr int32_t kBeaconCount = 16;
    for (int32_t b = 0; b < kBeaconCount; ++b) {
        const float t = (static_cast<float>(b) + 0.5f) / static_cast<float>(kBeaconCount);
        const float angle = kAngleStart + (kAngleEnd - kAngleStart) * t;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const float uBand = (static_cast<float>((b * 2) % 32) + 0.5f) / 32.0f;

        auto pt = [&](float r, float tan, float zOff) {
            return glm::vec3(center.x + r * c - tan * s,
                             center.y + r * s + tan * c,
                             center.z + zOff);
        };

        const float rMin = radius - 3.0f;
        const float rMax = radius + 2.4f;
        const float halfW = 0.42f;
        const float halfD = 0.55f;

        const glm::vec3 p0 = pt(rMin, -halfW, +halfD);
        const glm::vec3 p1 = pt(rMin, +halfW, +halfD);
        const glm::vec3 p2 = pt(rMax, +halfW, +halfD);
        const glm::vec3 p3 = pt(rMax, -halfW, +halfD);
        const glm::vec3 q0 = pt(rMin, -halfW, -halfD);
        const glm::vec3 q1 = pt(rMin, +halfW, -halfD);
        const glm::vec3 q2 = pt(rMax, +halfW, -halfD);
        const glm::vec3 q3 = pt(rMax, -halfW, -halfD);

        const glm::vec2 uv(uBand, 1.0f);
        mesh_prim::appendQuadAuto(mesh, p0, p1, p2, p3, 1.75f, uv, uv);
        mesh_prim::appendQuadAuto(mesh, q1, q0, q3, q2, 1.75f, uv, uv);
        mesh_prim::appendQuadAuto(mesh, q0, q1, p1, p0, 1.75f, uv, uv);
        mesh_prim::appendQuadAuto(mesh, p3, p2, q2, q3, 1.75f, uv, uv);
        mesh_prim::appendQuadAuto(mesh, q0, p0, p3, q3, 1.75f, uv, uv);
        mesh_prim::appendQuadAuto(mesh, p1, q1, q2, p2, 1.75f, uv, uv);
    }
}

}  // namespace

MapMeshes ProceduralMeshBuilder::buildHyperspaceTunnelMap() {
    MapMeshes map;
    map.mapId = MapId::HyperspaceTunnel;
    map.corridorSpanZ = 232.0f;
    map.roadTransparent = false;
    map.hasSkySun = false;

    const glm::vec2 tunnelCenter(0.0f, 3.2f);
    // Enclosed octagonal outer shell (radius ~11.4 around y=3.2), bottom flattened under y = -0.4f.
    const std::array<glm::vec2, 8> outerOct = {{
        {-6.80f, -0.65f},  // 0: Floor left
        { 6.80f, -0.65f},  // 1: Floor right
        {11.40f,  2.80f},  // 2: Lower-right hip
        {10.80f,  8.40f},  // 3: Upper-right hip
        { 4.80f, 13.80f},  // 4: Roof right
        {-4.80f, 13.80f},  // 5: Roof left
        {-10.80f, 8.40f},  // 6: Upper-left hip
        {-11.40f, 2.80f},  // 7: Lower-left hip
    }};

    constexpr float kZStart = 14.0f;
    constexpr float kZEnd = -220.0f;
    constexpr int32_t kLongSegments = 52;

    // 1. backdropMesh: dark octagonal hull + longitudinal speed-streak neon conduits
    appendExtrudedTunnelProfile(map.backdropMesh, outerOct, kZStart, kZEnd, kLongSegments, 0.0f, 24.0f);

    for (std::size_t idx : {std::size_t{2}, std::size_t{3}, std::size_t{4},
                            std::size_t{5}, std::size_t{6}, std::size_t{7}}) {
        const glm::vec2 inward = tunnelInwardNormal2D(outerOct[idx], tunnelCenter);
        const glm::vec2 stripPos = outerOct[idx] + inward * 0.14f;
        const float uBand = (static_cast<float>(idx * 4u) + 0.5f) / 32.0f;
        appendLongitudinalConduitStrip(map.backdropMesh, stripPos, inward, 0.13f,
                                       kZStart, kZEnd, kLongSegments, 1.30f, uBand);
    }
    // Lower edge conduits below the road deck
    appendLongitudinalConduitStrip(map.backdropMesh, {-6.35f, -0.52f}, {0.0f, 1.0f}, 0.11f,
                                   kZStart, kZEnd, kLongSegments, 1.05f, 2.5f / 32.0f);
    appendLongitudinalConduitStrip(map.backdropMesh, {6.35f, -0.52f}, {0.0f, 1.0f}, 0.11f,
                                   kZStart, kZEnd, kLongSegments, 1.05f, 4.5f / 32.0f);

    // 2. secondaryMesh: glowing internal conduit rails + warp chevrons on upper tunnel facets
    const std::array<std::pair<std::size_t, uint32_t>, 4> upperFacetMidpoints = {{
        {2u, 14u},  // Right wall facet (2->3)
        {3u, 20u},  // Upper-right facet (3->4)
        {5u, 24u},  // Upper-left facet (5->6)
        {6u, 18u},  // Left wall facet (6->7)
    }};
    for (const auto& [facetIdx, band] : upperFacetMidpoints) {
        const std::size_t next = (facetIdx + 1u) % outerOct.size();
        const glm::vec2 midPt = 0.5f * (outerOct[facetIdx] + outerOct[next]);
        const glm::vec2 inward = tunnelInwardNormal2D(midPt, tunnelCenter);
        const float uBand = (static_cast<float>(band) + 0.5f) / 32.0f;
        appendLongitudinalRailPrism(map.secondaryMesh, midPt + inward * 0.28f, inward,
                                    0.12f, 0.18f, 12.0f, kZEnd, kLongSegments, 1.45f, uBand);
    }
    for (float xOff : {-2.1f, 2.1f}) {
        const float uBand = (xOff < 0.0f) ? (27.5f / 32.0f) : (29.5f / 32.0f);
        appendLongitudinalRailPrism(map.secondaryMesh, {xOff, 13.52f}, {0.0f, -1.0f},
                                    0.11f, 0.16f, 12.0f, kZEnd, kLongSegments, 1.50f, uBand);
    }

    // 16 warp chevrons speeding along ceiling & upper diagonal facets
    constexpr int32_t kChevronCount = 16;
    const glm::vec2 upperRightCenter = 0.5f * (outerOct[3] + outerOct[4]);
    const glm::vec2 upperLeftCenter = 0.5f * (outerOct[5] + outerOct[6]);
    const glm::vec2 upperRightIn = tunnelInwardNormal2D(upperRightCenter, tunnelCenter);
    const glm::vec2 upperLeftIn = tunnelInwardNormal2D(upperLeftCenter, tunnelCenter);

    for (int32_t c = 0; c < kChevronCount; ++c) {
        const float zPos = 4.0f - static_cast<float>(c) * 13.8f;
        const float roofBand = (static_cast<float>(16u + (c % 16)) + 0.5f) / 32.0f;
        const float sideBand = (static_cast<float>(12u + ((c * 3) % 20)) + 0.5f) / 32.0f;

        appendWarpChevron(map.secondaryMesh, {0.0f, 13.38f}, {0.0f, -1.0f},
                          zPos, 2.05f, 2.00f, 0.15f, 1.75f, roofBand);
        appendWarpChevron(map.secondaryMesh, upperRightCenter, upperRightIn,
                          zPos - 4.4f, 1.45f, 1.65f, 0.14f, 1.60f, sideBand);
        appendWarpChevron(map.secondaryMesh, upperLeftCenter, upperLeftIn,
                          zPos - 4.4f, 1.45f, 1.65f, 0.14f, 1.60f, sideBand);
    }

    // 3. corridorPropMesh + corridorPlacements: 22 sculpted octagonal tunnel ribs
    appendOctagonalTunnelRib(map.corridorPropMesh);
    constexpr int32_t kRibCount = 22;
    map.corridorPlacements.reserve(static_cast<std::size_t>(kRibCount));
    for (int32_t i = 0; i < kRibCount; ++i) {
        const float phaseZ = (static_cast<float>(i) + 0.5f) * (map.corridorSpanZ / static_cast<float>(kRibCount));
        const float wavePhase = static_cast<float>(i) / static_cast<float>(kRibCount);
        const float bandIdx = static_cast<float>((i * 3) % 32);
        map.corridorPlacements.push_back(MapPropPlacement{
            glm::vec4(0.0f, 0.0f, phaseZ, 1.0f),
            glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
            glm::vec4(0.0f, bandIdx, wavePhase, 0.0f),
        });
    }

    // 4. corridorAuxPropMesh + corridorAuxPlacements: 22 pairs of lower-wall speed-fin pylons
    appendSymmetricSpeedFin(map.corridorAuxPropMesh);
    constexpr int32_t kFinPairs = 22;
    map.corridorAuxPlacements.reserve(static_cast<std::size_t>(kFinPairs * 2));
    for (int32_t i = 0; i < kFinPairs; ++i) {
        const float phaseZ = static_cast<float>(i) * (map.corridorSpanZ / static_cast<float>(kFinPairs));
        const float wavePhase = static_cast<float>(i) / static_cast<float>(kFinPairs);
        const float bandIdx = static_cast<float>((i * 2 + 1) % 32);

        // Right lower wall fin
        map.corridorAuxPlacements.push_back(MapPropPlacement{
            glm::vec4(8.75f, 1.25f, phaseZ, 1.0f),
            glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
            glm::vec4(0.0f, bandIdx, wavePhase, 1.0f),
        });
        // Left lower wall fin (mirrored 180 deg around Y)
        map.corridorAuxPlacements.push_back(MapPropPlacement{
            glm::vec4(-8.75f, 1.25f, phaseZ, 1.0f),
            glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
            glm::vec4(kPi, bandIdx, wavePhase, 1.0f),
        });
    }

    return map;
}

MapMeshes ProceduralMeshBuilder::buildOrbitalSpaceRingMap() {
    MapMeshes map;
    map.mapId = MapId::OrbitalSpaceRing;
    map.corridorSpanZ = 232.0f;
    map.roadTransparent = true;
    map.hasSkySun = false;

    // 1. backdropMesh: Deep 3D starfield cluster (above AND below y=0) + Giant Ringed Synth Planet
    uint32_t rng = 0x5EED4049u;
    constexpr int32_t kStarsAbove = 140;
    constexpr int32_t kStarsBelow = 140;

    auto emitStar = [&](bool belowHorizon) {
        float x = randRange(rng, -112.0f, 112.0f);
        float y = belowHorizon ? randRange(rng, -74.0f, -4.5f) : randRange(rng, 5.5f, 86.0f);
        const float z = randRange(rng, -234.0f, -12.0f);

        // Keep stars strictly clear of the orbital rings (R = 12.2 around y=0) and road corridor
        if (std::abs(x) < 14.5f && y > -14.5f && y < 14.5f) {
            if (belowHorizon) {
                y = -15.0f - randRange(rng, 0.0f, 38.0f);
            } else {
                y = 15.0f + randRange(rng, 0.0f, 38.0f);
            }
        }

        const float distFactor = std::clamp(-z / 220.0f, 0.25f, 1.0f);
        const float radius = randRange(rng, 0.16f, 0.34f) * (0.65f + 0.75f * distFactor);
        const float emissive = randRange(rng, 2.15f, 2.85f);
        const glm::vec2 starUv(randRange(rng, 0.0f, 1.0f), randRange(rng, 0.0f, 1.0f));
        appendOctahedronStar(map.backdropMesh, {x, y, z}, radius, emissive, starUv);
    };

    for (int32_t i = 0; i < kStarsAbove; ++i) {
        emitStar(false);
    }
    for (int32_t i = 0; i < kStarsBelow; ++i) {
        emitStar(true);
    }

    // Giant Ringed Synth Planet in upper distant skybox (well inside 300.0 far plane)
    const glm::vec3 planetCenter(26.0f, 38.0f, -228.0f);
    appendOutwardUvSphere(map.backdropMesh, planetCenter, 24.0f, 18, 28, 0.35f);

    const glm::mat4 ringRot =
        glm::rotate(glm::mat4(1.0f), glm::radians(22.0f), glm::vec3(0.0f, 0.0f, 1.0f)) *
        glm::rotate(glm::mat4(1.0f), glm::radians(66.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::mat3 ringOrient(ringRot);

    appendTiltedPlanetaryRingBand(map.backdropMesh, planetCenter, ringOrient,
                                  29.5f, 34.2f, 0.25f, 36, 1.45f, 0.15f);
    appendTiltedPlanetaryRingBand(map.backdropMesh, planetCenter, ringOrient,
                                  35.8f, 40.8f, 0.28f, 36, 1.75f, 0.50f);
    appendTiltedPlanetaryRingBand(map.backdropMesh, planetCenter, ringOrient,
                                  42.4f, 45.8f, 0.22f, 36, 1.25f, 0.85f);

    // 2. secondaryMesh: Distant secondary moon + deep orbital beacon arc framing the skybox
    const glm::vec3 moonCenter(-38.0f, 26.0f, -212.0f);
    appendOutwardUvSphere(map.secondaryMesh, moonCenter, 8.2f, 12, 18, 0.35f);

    const glm::mat4 moonRingRot =
        glm::rotate(glm::mat4(1.0f), glm::radians(-18.0f), glm::vec3(0.0f, 0.0f, 1.0f)) *
        glm::rotate(glm::mat4(1.0f), glm::radians(72.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    appendTiltedPlanetaryRingBand(map.secondaryMesh, moonCenter, glm::mat3(moonRingRot),
                                  10.8f, 12.2f, 0.16f, 24, 1.35f, 0.50f);

    appendOrbitalBeaconArc(map.secondaryMesh, {0.0f, -8.0f, -206.0f}, 74.0f, 24);

    // 3. corridorPropMesh + corridorPlacements: 12 Giant 360-degree rotating orbital rings (R ~ 12.2)
    appendCircularRingZ(map.corridorPropMesh, 11.88f, 12.52f, 0.36f, 24, 0.0f);
    appendCircularRingZ(map.corridorPropMesh, 11.62f, 11.88f, 0.14f, 24, 1.45f);
    appendCircularRingZ(map.corridorPropMesh, 12.52f, 12.74f, 0.12f, 24, 1.25f);

    constexpr int32_t kOuterNodeCount = 8;
    for (int32_t k = 0; k < kOuterNodeCount; ++k) {
        const float angle = (static_cast<float>(k) / static_cast<float>(kOuterNodeCount)) * kTwoPi;
        const float nodeU = static_cast<float>(k) / static_cast<float>(kOuterNodeCount);
        // Dark structural node collar
        appendRotatedRingBox(map.corridorPropMesh, angle, 11.30f, 13.20f, 0.42f, 0.48f, 0.0f, {nodeU, 0.5f});
        // Glowing inward energy strut & outward plasma beacon
        appendRotatedRingBox(map.corridorPropMesh, angle, 10.55f, 11.30f, 0.18f, 0.22f, 1.80f, {nodeU, 0.5f});
        appendRotatedRingBox(map.corridorPropMesh, angle, 13.20f, 13.85f, 0.16f, 0.20f, 1.70f, {nodeU, 0.5f});
    }

    constexpr int32_t kOrbitalRingCount = 12;
    map.corridorPlacements.reserve(static_cast<std::size_t>(kOrbitalRingCount));
    for (int32_t i = 0; i < kOrbitalRingCount; ++i) {
        const float phaseZ =
            (static_cast<float>(i) + 0.5f) * (map.corridorSpanZ / static_cast<float>(kOrbitalRingCount));
        const float dir = (i % 2 == 0) ? 1.0f : -1.0f;
        const float phase = static_cast<float>(i) / static_cast<float>(kOrbitalRingCount);
        const float bandIdx = static_cast<float>((i * 5) % 32);

        map.corridorPlacements.push_back(MapPropPlacement{
            glm::vec4(0.0f, 0.0f, phaseZ, 1.0f),
            glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
            glm::vec4(phase * kTwoPi, bandIdx, dir * (0.35f + phase), 0.0f),
        });
    }

    // 4. corridorAuxPropMesh + corridorAuxPlacements: 12 counter-rotating inner gyro rings (R ~ 8.8)
    appendCircularRingZ(map.corridorAuxPropMesh, 8.60f, 9.02f, 0.20f, 20, 0.0f);
    appendCircularRingZ(map.corridorAuxPropMesh, 8.42f, 8.60f, 0.09f, 20, 1.60f);

    constexpr int32_t kGyroFins = 4;
    for (int32_t k = 0; k < kGyroFins; ++k) {
        const float angle = (static_cast<float>(k) / static_cast<float>(kGyroFins)) * kTwoPi;
        const float finU = static_cast<float>(k) / static_cast<float>(kGyroFins);
        appendRotatedRingBox(map.corridorAuxPropMesh, angle, 8.25f, 9.35f, 0.26f, 0.28f, 0.0f, {finU, 0.5f});
        appendRotatedRingBox(map.corridorAuxPropMesh, angle, 7.85f, 8.25f, 0.12f, 0.14f, 1.85f, {finU, 0.5f});
        appendRotatedRingBox(map.corridorAuxPropMesh, angle, 9.35f, 9.68f, 0.12f, 0.14f, 1.85f, {finU, 0.5f});
    }

    map.corridorAuxPlacements.reserve(static_cast<std::size_t>(kOrbitalRingCount));
    for (int32_t i = 0; i < kOrbitalRingCount; ++i) {
        const float phaseZ =
            (static_cast<float>(i) + 0.5f) * (map.corridorSpanZ / static_cast<float>(kOrbitalRingCount));
        const float dir = (i % 2 == 0) ? -1.0f : 1.0f;  // Strictly counter-rotating
        const float phase = static_cast<float>(i) / static_cast<float>(kOrbitalRingCount);
        const float compBandIdx = static_cast<float>(((i * 5) + 16) % 32);

        map.corridorAuxPlacements.push_back(MapPropPlacement{
            glm::vec4(0.0f, 0.0f, phaseZ, 1.0f),
            glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
            glm::vec4(phase * kTwoPi + 0.7854f, compBandIdx, dir * (0.45f + phase), 1.0f),
        });
    }

    return map;
}

}  // namespace neon
