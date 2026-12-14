#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace neon {

/// Parameters for emitting particles into the pre-allocated 512-slot GPU particle pool.
struct ParticleEmitParams {
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    glm::vec4 color{1.0f};
    float lifetimeSec = 0.4f;
    float size = 0.18f;
};

/// Stub interface for Phase 3 GPU-instanced additive particle system (512 fixed slots, zero alloc).
class ParticleSystem {
public:
    static constexpr uint32_t kMaxParticles = 512;

    virtual ~ParticleSystem() = default;

    virtual bool init() = 0;
    virtual void shutdown() noexcept = 0;
    virtual void emitBurst(const ParticleEmitParams& baseParams, uint32_t count) noexcept = 0;
    virtual void step(float dtSec) noexcept = 0;
    virtual void render(const glm::mat4& viewProj) noexcept = 0;
    virtual uint32_t activeCount() const noexcept = 0;
};

}  // namespace neon
