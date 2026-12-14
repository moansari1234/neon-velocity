#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace neon {

/// Canonical vertex layout matching HANDOFF.md Section 4.3.
struct Vertex {
    glm::vec3 pos{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 uv{0.0f};
    float emissiveMask = 0.0f;
};

/// CPU-side indexed triangle mesh buffer (platform-independent, testable on desktop).
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    uint32_t triangleCount() const noexcept {
        return static_cast<uint32_t>(indices.size() / 3);
    }

    bool empty() const noexcept {
        return vertices.empty() || indices.empty();
    }
};

}  // namespace neon
