#pragma once

#include "render/MeshData.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace neon::mesh_prim {

constexpr float kPi = 3.14159265359f;
constexpr float kTwoPi = 6.28318530718f;

inline glm::vec3 safeNormalize(const glm::vec3& v) noexcept {
    const float lenSq = glm::dot(v, v);
    if (!std::isfinite(lenSq) || lenSq < 1e-10f) {
        return glm::vec3(0.0f, 1.0f, 0.0f);
    }
    const glm::vec3 n = v / std::sqrt(lenSq);
    if (!std::isfinite(n.x) || !std::isfinite(n.y) || !std::isfinite(n.z)) {
        return glm::vec3(0.0f, 1.0f, 0.0f);
    }
    return n;
}

inline glm::vec3 computeFaceNormal(const glm::vec3& a,
                                   const glm::vec3& b,
                                   const glm::vec3& c) noexcept {
    return safeNormalize(glm::cross(b - a, c - a));
}

inline void appendTri(MeshData& mesh,
                      const glm::vec3& p0,
                      const glm::vec3& p1,
                      const glm::vec3& p2,
                      const glm::vec3& normal,
                      float emissiveMask = 0.0f,
                      const glm::vec2& uv0 = glm::vec2(0.0f, 0.0f),
                      const glm::vec2& uv1 = glm::vec2(1.0f, 0.0f),
                      const glm::vec2& uv2 = glm::vec2(0.5f, 1.0f)) {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 n = safeNormalize(normal);
    mesh.vertices.push_back(Vertex{p0, n, uv0, emissiveMask});
    mesh.vertices.push_back(Vertex{p1, n, uv1, emissiveMask});
    mesh.vertices.push_back(Vertex{p2, n, uv2, emissiveMask});
    mesh.indices.push_back(base + 0u);
    mesh.indices.push_back(base + 1u);
    mesh.indices.push_back(base + 2u);
}

inline void appendTriAuto(MeshData& mesh,
                          const glm::vec3& p0,
                          const glm::vec3& p1,
                          const glm::vec3& p2,
                          float emissiveMask = 0.0f,
                          const glm::vec2& uv0 = glm::vec2(0.0f, 0.0f),
                          const glm::vec2& uv1 = glm::vec2(1.0f, 0.0f),
                          const glm::vec2& uv2 = glm::vec2(0.5f, 1.0f)) {
    appendTri(mesh, p0, p1, p2, computeFaceNormal(p0, p1, p2), emissiveMask, uv0, uv1, uv2);
}

inline void appendQuad(MeshData& mesh,
                       const glm::vec3& p0,
                       const glm::vec3& p1,
                       const glm::vec3& p2,
                       const glm::vec3& p3,
                       const glm::vec3& normal,
                       float emissiveMask = 0.0f,
                       const glm::vec2& uvMin = glm::vec2(0.0f, 0.0f),
                       const glm::vec2& uvMax = glm::vec2(1.0f, 1.0f)) {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 n = safeNormalize(normal);
    mesh.vertices.push_back(Vertex{p0, n, glm::vec2(uvMin.x, uvMin.y), emissiveMask});
    mesh.vertices.push_back(Vertex{p1, n, glm::vec2(uvMax.x, uvMin.y), emissiveMask});
    mesh.vertices.push_back(Vertex{p2, n, glm::vec2(uvMax.x, uvMax.y), emissiveMask});
    mesh.vertices.push_back(Vertex{p3, n, glm::vec2(uvMin.x, uvMax.y), emissiveMask});

    mesh.indices.push_back(base + 0u);
    mesh.indices.push_back(base + 1u);
    mesh.indices.push_back(base + 2u);
    mesh.indices.push_back(base + 0u);
    mesh.indices.push_back(base + 2u);
    mesh.indices.push_back(base + 3u);
}

inline void appendQuadAuto(MeshData& mesh,
                           const glm::vec3& p0,
                           const glm::vec3& p1,
                           const glm::vec3& p2,
                           const glm::vec3& p3,
                           float emissiveMask = 0.0f,
                           const glm::vec2& uvMin = glm::vec2(0.0f, 0.0f),
                           const glm::vec2& uvMax = glm::vec2(1.0f, 1.0f)) {
    appendQuad(mesh, p0, p1, p2, p3, computeFaceNormal(p0, p1, p2), emissiveMask, uvMin, uvMax);
}

inline void appendBox(MeshData& mesh,
                      const glm::vec3& minP,
                      const glm::vec3& maxP,
                      float emissiveMask = 0.0f,
                      const glm::vec2& uvMin = glm::vec2(0.0f, 0.0f),
                      const glm::vec2& uvMax = glm::vec2(1.0f, 1.0f)) {
    // Top (+Y)
    appendQuad(mesh,
               {minP.x, maxP.y, maxP.z},
               {maxP.x, maxP.y, maxP.z},
               {maxP.x, maxP.y, minP.z},
               {minP.x, maxP.y, minP.z},
               {0.0f, 1.0f, 0.0f},
               emissiveMask, uvMin, uvMax);
    // Bottom (-Y)
    appendQuad(mesh,
               {minP.x, minP.y, minP.z},
               {maxP.x, minP.y, minP.z},
               {maxP.x, minP.y, maxP.z},
               {minP.x, minP.y, maxP.z},
               {0.0f, -1.0f, 0.0f},
               emissiveMask, uvMin, uvMax);
    // Front (-Z)
    appendQuad(mesh,
               {maxP.x, minP.y, minP.z},
               {minP.x, minP.y, minP.z},
               {minP.x, maxP.y, minP.z},
               {maxP.x, maxP.y, minP.z},
               {0.0f, 0.0f, -1.0f},
               emissiveMask, uvMin, uvMax);
    // Rear (+Z)
    appendQuad(mesh,
               {minP.x, minP.y, maxP.z},
               {maxP.x, minP.y, maxP.z},
               {maxP.x, maxP.y, maxP.z},
               {minP.x, maxP.y, maxP.z},
               {0.0f, 0.0f, 1.0f},
               emissiveMask, uvMin, uvMax);
    // Left (-X)
    appendQuad(mesh,
               {minP.x, minP.y, minP.z},
               {minP.x, minP.y, maxP.z},
               {minP.x, maxP.y, maxP.z},
               {minP.x, maxP.y, minP.z},
               {-1.0f, 0.0f, 0.0f},
               emissiveMask, uvMin, uvMax);
    // Right (+X)
    appendQuad(mesh,
               {maxP.x, minP.y, maxP.z},
               {maxP.x, minP.y, minP.z},
               {maxP.x, maxP.y, minP.z},
               {maxP.x, maxP.y, maxP.z},
               {1.0f, 0.0f, 0.0f},
               emissiveMask, uvMin, uvMax);
}

inline void appendColumnBox(MeshData& mesh,
                            const glm::vec3& minP,
                            const glm::vec3& maxP,
                            float wallEmissive,
                            float capEmissive,
                            const glm::vec2& uvMin = glm::vec2(0.0f, 0.0f),
                            const glm::vec2& uvMax = glm::vec2(1.0f, 1.0f)) {
    // Top (+Y) & Bottom (-Y)
    appendQuad(mesh,
               {minP.x, maxP.y, maxP.z},
               {maxP.x, maxP.y, maxP.z},
               {maxP.x, maxP.y, minP.z},
               {minP.x, maxP.y, minP.z},
               {0.0f, 1.0f, 0.0f},
               capEmissive, uvMin, uvMax);
    appendQuad(mesh,
               {minP.x, minP.y, minP.z},
               {maxP.x, minP.y, minP.z},
               {maxP.x, minP.y, maxP.z},
               {minP.x, minP.y, maxP.z},
               {0.0f, -1.0f, 0.0f},
               capEmissive, uvMin, uvMax);
    // 4 Side Walls
    appendQuad(mesh,
               {maxP.x, minP.y, minP.z},
               {minP.x, minP.y, minP.z},
               {minP.x, maxP.y, minP.z},
               {maxP.x, maxP.y, minP.z},
               {0.0f, 0.0f, -1.0f},
               wallEmissive, uvMin, uvMax);
    appendQuad(mesh,
               {minP.x, minP.y, maxP.z},
               {maxP.x, minP.y, maxP.z},
               {maxP.x, maxP.y, maxP.z},
               {minP.x, maxP.y, maxP.z},
               {0.0f, 0.0f, 1.0f},
               wallEmissive, uvMin, uvMax);
    appendQuad(mesh,
               {minP.x, minP.y, minP.z},
               {minP.x, minP.y, maxP.z},
               {minP.x, maxP.y, maxP.z},
               {minP.x, maxP.y, minP.z},
               {-1.0f, 0.0f, 0.0f},
               wallEmissive, uvMin, uvMax);
    appendQuad(mesh,
               {maxP.x, minP.y, maxP.z},
               {maxP.x, minP.y, minP.z},
               {maxP.x, maxP.y, minP.z},
               {maxP.x, maxP.y, maxP.z},
               {1.0f, 0.0f, 0.0f},
               wallEmissive, uvMin, uvMax);
}

inline void appendTaperedPrism(MeshData& mesh,
                               const glm::vec3& baseCenter,
                               float botHalfW,
                               float botHalfD,
                               const glm::vec3& topCenter,
                               float topHalfW,
                               float topHalfD,
                               float emissiveMask = 0.0f,
                               const glm::vec2& uvMin = glm::vec2(0.0f, 0.0f),
                               const glm::vec2& uvMax = glm::vec2(1.0f, 1.0f)) {
    const glm::vec3 bFL(baseCenter.x - botHalfW, baseCenter.y, baseCenter.z - botHalfD);
    const glm::vec3 bFR(baseCenter.x + botHalfW, baseCenter.y, baseCenter.z - botHalfD);
    const glm::vec3 bRR(baseCenter.x + botHalfW, baseCenter.y, baseCenter.z + botHalfD);
    const glm::vec3 bRL(baseCenter.x - botHalfW, baseCenter.y, baseCenter.z + botHalfD);

    const glm::vec3 tFL(topCenter.x - topHalfW, topCenter.y, topCenter.z - topHalfD);
    const glm::vec3 tFR(topCenter.x + topHalfW, topCenter.y, topCenter.z - topHalfD);
    const glm::vec3 tRR(topCenter.x + topHalfW, topCenter.y, topCenter.z + topHalfD);
    const glm::vec3 tRL(topCenter.x - topHalfW, topCenter.y, topCenter.z + topHalfD);

    // Bottom & Top
    appendQuad(mesh, bFL, bFR, bRR, bRL, {0.0f, -1.0f, 0.0f}, emissiveMask, uvMin, uvMax);
    appendQuad(mesh, tRL, tRR, tFR, tFL, {0.0f, 1.0f, 0.0f}, emissiveMask, uvMin, uvMax);
    // Front (-Z), Rear (+Z), Left (-X), Right (+X)
    appendQuadAuto(mesh, bFR, bFL, tFL, tFR, emissiveMask, uvMin, uvMax);
    appendQuadAuto(mesh, bRL, bRR, tRR, tRL, emissiveMask, uvMin, uvMax);
    appendQuadAuto(mesh, bFL, bRL, tRL, tFL, emissiveMask, uvMin, uvMax);
    appendQuadAuto(mesh, bRR, bFR, tFR, tRR, emissiveMask, uvMin, uvMax);
}

inline void appendPyramid(MeshData& mesh,
                          const glm::vec3& baseCenter,
                          float halfW,
                          float halfD,
                          float height,
                          float emissiveMask = 0.0f,
                          const glm::vec2& uvMin = glm::vec2(0.0f, 0.0f),
                          const glm::vec2& uvMax = glm::vec2(1.0f, 1.0f)) {
    const glm::vec3 bFL(baseCenter.x - halfW, baseCenter.y, baseCenter.z - halfD);
    const glm::vec3 bFR(baseCenter.x + halfW, baseCenter.y, baseCenter.z - halfD);
    const glm::vec3 bRR(baseCenter.x + halfW, baseCenter.y, baseCenter.z + halfD);
    const glm::vec3 bRL(baseCenter.x - halfW, baseCenter.y, baseCenter.z + halfD);
    const glm::vec3 apex(baseCenter.x, baseCenter.y + height, baseCenter.z);

    appendQuad(mesh, bFL, bFR, bRR, bRL, {0.0f, -1.0f, 0.0f}, emissiveMask, uvMin, uvMax);
    appendTriAuto(mesh, bFR, bFL, apex, emissiveMask,
                  {uvMin.x, uvMin.y}, {uvMax.x, uvMin.y}, {0.5f * (uvMin.x + uvMax.x), uvMax.y});
    appendTriAuto(mesh, bRL, bRR, apex, emissiveMask,
                  {uvMin.x, uvMin.y}, {uvMax.x, uvMin.y}, {0.5f * (uvMin.x + uvMax.x), uvMax.y});
    appendTriAuto(mesh, bFL, bRL, apex, emissiveMask,
                  {uvMin.x, uvMin.y}, {uvMax.x, uvMin.y}, {0.5f * (uvMin.x + uvMax.x), uvMax.y});
    appendTriAuto(mesh, bRR, bFR, apex, emissiveMask,
                  {uvMin.x, uvMin.y}, {uvMax.x, uvMin.y}, {0.5f * (uvMin.x + uvMax.x), uvMax.y});
}

inline void appendCylinderY(MeshData& mesh,
                            const glm::vec3& baseCenter,
                            float rBottom,
                            float rTop,
                            float height,
                            int32_t segments,
                            float emissiveMask = 0.0f,
                            bool capTop = true,
                            bool capBottom = true,
                            const glm::vec2& uvOffset = glm::vec2(0.0f, 0.0f)) {
    const int32_t segs = std::max(3, segments);
    const glm::vec3 topCenter = baseCenter + glm::vec3(0.0f, height, 0.0f);

    for (int32_t i = 0; i < segs; ++i) {
        const float u0 = static_cast<float>(i) / static_cast<float>(segs);
        const float u1 = static_cast<float>(i + 1) / static_cast<float>(segs);
        const float a0 = u0 * kTwoPi;
        const float a1 = u1 * kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        const glm::vec3 pB0(baseCenter.x + rBottom * c0, baseCenter.y, baseCenter.z + rBottom * s0);
        const glm::vec3 pB1(baseCenter.x + rBottom * c1, baseCenter.y, baseCenter.z + rBottom * s1);
        const glm::vec3 pT0(topCenter.x + rTop * c0, topCenter.y, topCenter.z + rTop * s0);
        const glm::vec3 pT1(topCenter.x + rTop * c1, topCenter.y, topCenter.z + rTop * s1);

        if (rTop > 1e-4f) {
            appendQuadAuto(mesh, pB1, pB0, pT0, pT1, emissiveMask,
                           uvOffset + glm::vec2(u0, 0.0f), uvOffset + glm::vec2(u1, 1.0f));
        } else {
            appendTriAuto(mesh, pB1, pB0, topCenter, emissiveMask,
                          uvOffset + glm::vec2(u0, 0.0f),
                          uvOffset + glm::vec2(u1, 0.0f),
                          uvOffset + glm::vec2(0.5f * (u0 + u1), 1.0f));
        }

        if (capBottom && rBottom > 1e-4f) {
            appendTri(mesh, baseCenter, pB0, pB1, {0.0f, -1.0f, 0.0f}, emissiveMask);
        }
        if (capTop && rTop > 1e-4f) {
            appendTri(mesh, topCenter, pT1, pT0, {0.0f, 1.0f, 0.0f}, emissiveMask);
        }
    }
}

inline void appendCylinderZ(MeshData& mesh,
                            const glm::vec3& center,
                            float rFront,
                            float rRear,
                            float length,
                            int32_t segments,
                            float emissiveMask = 0.0f,
                            bool capFront = true,
                            bool capRear = true) {
    const int32_t segs = std::max(3, segments);
    const float halfL = length * 0.5f;
    const glm::vec3 frontCenter(center.x, center.y, center.z - halfL);
    const glm::vec3 rearCenter(center.x, center.y, center.z + halfL);

    for (int32_t i = 0; i < segs; ++i) {
        const float u0 = static_cast<float>(i) / static_cast<float>(segs);
        const float u1 = static_cast<float>(i + 1) / static_cast<float>(segs);
        const float a0 = u0 * kTwoPi;
        const float a1 = u1 * kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        const glm::vec3 pF0(frontCenter.x + rFront * c0, frontCenter.y + rFront * s0, frontCenter.z);
        const glm::vec3 pF1(frontCenter.x + rFront * c1, frontCenter.y + rFront * s1, frontCenter.z);
        const glm::vec3 pR0(rearCenter.x + rRear * c0, rearCenter.y + rRear * s0, rearCenter.z);
        const glm::vec3 pR1(rearCenter.x + rRear * c1, rearCenter.y + rRear * s1, rearCenter.z);

        appendQuadAuto(mesh, pF0, pF1, pR1, pR0, emissiveMask, {u0, 0.0f}, {u1, 1.0f});
        if (capFront && rFront > 1e-4f) {
            appendTri(mesh, frontCenter, pF1, pF0, {0.0f, 0.0f, -1.0f}, emissiveMask);
        }
        if (capRear && rRear > 1e-4f) {
            appendTri(mesh, rearCenter, pR0, pR1, {0.0f, 0.0f, 1.0f}, emissiveMask);
        }
    }
}

inline void appendWheelX(MeshData& mesh,
                         float radius,
                         float width,
                         int32_t segments,
                         float rimRatio = 0.62f,
                         float rimEmissiveBase = 0.72f,
                         float rimEmissiveAccent = 1.0f) {
    const int32_t segs = std::max(6, segments);
    const float halfW = width * 0.5f;
    const float rimRadius = radius * rimRatio;

    for (int32_t i = 0; i < segs; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * kTwoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);
        const glm::vec3 nOuter(0.0f, std::sin((a0 + a1) * 0.5f), std::cos((a0 + a1) * 0.5f));

        appendQuad(mesh,
                   {-halfW, radius * s0, radius * c0},
                   {halfW, radius * s0, radius * c0},
                   {halfW, radius * s1, radius * c1},
                   {-halfW, radius * s1, radius * c1},
                   nOuter,
                   0.0f);

        const float emissive = (i % 2 == 0) ? rimEmissiveAccent : rimEmissiveBase;
        appendTri(mesh,
                  {halfW + 0.005f, 0.0f, 0.0f},
                  {halfW + 0.005f, rimRadius * s1, rimRadius * c1},
                  {halfW + 0.005f, rimRadius * s0, rimRadius * c0},
                  {1.0f, 0.0f, 0.0f},
                  emissive);
        appendTri(mesh,
                  {-halfW - 0.005f, 0.0f, 0.0f},
                  {-halfW - 0.005f, rimRadius * s0, rimRadius * c0},
                  {-halfW - 0.005f, rimRadius * s1, rimRadius * c1},
                  {-1.0f, 0.0f, 0.0f},
                  emissive);
    }
}

inline void appendTorusZ(MeshData& mesh,
                         const glm::vec3& center,
                         float majorR,
                         float minorR,
                         int32_t majorSegs,
                         int32_t minorSegs,
                         float emissiveMask = 1.0f,
                         const glm::vec2& uvOffset = glm::vec2(0.0f, 0.0f)) {
    const int32_t maj = std::max(6, majorSegs);
    const int32_t minS = std::max(4, minorSegs);
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());

    for (int32_t i = 0; i <= maj; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(maj);
        const float phi = u * kTwoPi;
        const float cp = std::cos(phi);
        const float sp = std::sin(phi);
        const glm::vec3 ringCenter(center.x + majorR * cp, center.y + majorR * sp, center.z);

        for (int32_t j = 0; j <= minS; ++j) {
            const float v = static_cast<float>(j) / static_cast<float>(minS);
            const float theta = v * kTwoPi;
            const float ct = std::cos(theta);
            const float st = std::sin(theta);

            const glm::vec3 n = safeNormalize(glm::vec3(cp * ct, sp * ct, st));
            const glm::vec3 p = ringCenter + n * minorR;
            mesh.vertices.push_back(Vertex{p, n, uvOffset + glm::vec2(u, v), emissiveMask});
        }
    }

    const int32_t stride = minS + 1;
    for (int32_t i = 0; i < maj; ++i) {
        for (int32_t j = 0; j < minS; ++j) {
            const uint32_t i0 = base + static_cast<uint32_t>(i * stride + j);
            const uint32_t i1 = base + static_cast<uint32_t>((i + 1) * stride + j);
            const uint32_t i2 = i1 + 1u;
            const uint32_t i3 = i0 + 1u;
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
        }
    }
}

inline void appendTorusY(MeshData& mesh,
                         const glm::vec3& center,
                         float majorR,
                         float minorR,
                         int32_t majorSegs,
                         int32_t minorSegs,
                         float emissiveMask = 1.0f,
                         const glm::vec2& uvOffset = glm::vec2(0.0f, 0.0f)) {
    const int32_t maj = std::max(6, majorSegs);
    const int32_t minS = std::max(4, minorSegs);
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());

    for (int32_t i = 0; i <= maj; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(maj);
        const float phi = u * kTwoPi;
        const float cp = std::cos(phi);
        const float sp = std::sin(phi);
        const glm::vec3 ringCenter(center.x + majorR * cp, center.y, center.z + majorR * sp);

        for (int32_t j = 0; j <= minS; ++j) {
            const float v = static_cast<float>(j) / static_cast<float>(minS);
            const float theta = v * kTwoPi;
            const float ct = std::cos(theta);
            const float st = std::sin(theta);

            const glm::vec3 n = safeNormalize(glm::vec3(cp * ct, st, sp * ct));
            const glm::vec3 p = ringCenter + n * minorR;
            mesh.vertices.push_back(Vertex{p, n, uvOffset + glm::vec2(u, v), emissiveMask});
        }
    }

    const int32_t stride = minS + 1;
    for (int32_t i = 0; i < maj; ++i) {
        for (int32_t j = 0; j < minS; ++j) {
            const uint32_t i0 = base + static_cast<uint32_t>(i * stride + j);
            const uint32_t i1 = base + static_cast<uint32_t>((i + 1) * stride + j);
            const uint32_t i2 = i1 + 1u;
            const uint32_t i3 = i0 + 1u;
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
        }
    }
}

inline void appendUvSphere(MeshData& mesh,
                           const glm::vec3& center,
                           float radius,
                           int32_t stacks,
                           int32_t slices,
                           float emissiveMask = 0.0f,
                           const glm::vec2& uvOffset = glm::vec2(0.0f, 0.0f)) {
    const int32_t st = std::max(4, stacks);
    const int32_t sl = std::max(6, slices);

    for (int32_t i = 0; i < st; ++i) {
        const float v0 = static_cast<float>(i) / static_cast<float>(st);
        const float v1 = static_cast<float>(i + 1) / static_cast<float>(st);
        const float phi0 = v0 * kPi;
        const float phi1 = v1 * kPi;

        for (int32_t j = 0; j < sl; ++j) {
            const float u0 = static_cast<float>(j) / static_cast<float>(sl);
            const float u1 = static_cast<float>(j + 1) / static_cast<float>(sl);
            const float th0 = u0 * kTwoPi;
            const float th1 = u1 * kTwoPi;

            auto pt = [&](float phi, float th) {
                const float sp = std::sin(phi);
                return glm::vec3(sp * std::cos(th), std::cos(phi), sp * std::sin(th));
            };

            const glm::vec3 n00 = safeNormalize(pt(phi0, th0));
            const glm::vec3 n10 = safeNormalize(pt(phi0, th1));
            const glm::vec3 n01 = safeNormalize(pt(phi1, th0));
            const glm::vec3 n11 = safeNormalize(pt(phi1, th1));

            const glm::vec3 p00 = center + n00 * radius;
            const glm::vec3 p10 = center + n10 * radius;
            const glm::vec3 p01 = center + n01 * radius;
            const glm::vec3 p11 = center + n11 * radius;

            if (i == 0) {
                appendTriAuto(mesh, p00, p11, p01, emissiveMask,
                              uvOffset + glm::vec2(u0, v0),
                              uvOffset + glm::vec2(u1, v1),
                              uvOffset + glm::vec2(u0, v1));
            } else if (i == st - 1) {
                appendTriAuto(mesh, p00, p10, p01, emissiveMask,
                              uvOffset + glm::vec2(u0, v0),
                              uvOffset + glm::vec2(u1, v0),
                              uvOffset + glm::vec2(u0, v1));
            } else {
                appendQuadAuto(mesh, p01, p11, p10, p00, emissiveMask,
                               uvOffset + glm::vec2(u0, v1),
                               uvOffset + glm::vec2(u1, v0));
            }
        }
    }
}

}  // namespace neon::mesh_prim
