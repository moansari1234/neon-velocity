#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstdint>

struct AAssetManager;

namespace neon {

/// Parameters for emitting particles into the pre-allocated 512-slot GPU particle pool.
struct ParticleEmitParams {
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    glm::vec4 color{1.0f};
    float lifetimeSec = 0.4f;
    float size = 0.18f;
    float drag = 1.5f;
    float gravity = 0.0f;
};

/// 512-slot GPU-instanced additive particle system (sparks, orb bursts, wheel light trails).
/// Zero heap allocations after init(). Simulation runs cleanly on both desktop tests and Android.
class ParticleSystem {
public:
    static constexpr uint32_t kMaxParticles = 512;

    ParticleSystem() noexcept = default;
    ~ParticleSystem();

    ParticleSystem(const ParticleSystem&) = delete;
    ParticleSystem& operator=(const ParticleSystem&) = delete;

    bool init() noexcept;
    bool initGpu(AAssetManager* assetManager);
    void shutdown() noexcept;
    void clear() noexcept;

    void emitBurst(const ParticleEmitParams& baseParams, uint32_t count) noexcept;
    void emitSparks(const glm::vec3& origin, uint32_t count, const glm::vec4& color) noexcept;
    void emitOrbBurst(const glm::vec3& origin, const glm::vec4& color, bool isPerfect) noexcept;
    void emitWheelTrail(const glm::vec3& leftPos,
                        const glm::vec3& rightPos,
                        const glm::vec4& color,
                        float overdriveFactor) noexcept;

    void step(float dtSec, float worldScrollSpeed = 0.0f) noexcept;
    void render(const glm::mat4& viewProj,
                const glm::vec3& camRight,
                const glm::vec3& camUp) noexcept;
    void render(const glm::mat4& viewProj) noexcept;

    uint32_t activeCount() const noexcept { return activeCount_; }

private:
    struct ParticleSlot {
        glm::vec3 pos{0.0f};
        glm::vec3 vel{0.0f};
        glm::vec4 color{1.0f};
        float lifeRemaining = 0.0f;
        float maxLife = 0.4f;
        float size = 0.18f;
        float drag = 1.5f;
        float gravity = 0.0f;
        bool active = false;
    };

    struct alignas(16) ParticleInstanceGpu {
        glm::vec4 posSize{0.0f};
        glm::vec4 color{1.0f};
    };

    ParticleSlot& allocateSlot() noexcept;
    float nextRand01() noexcept;
    float nextRandSigned() noexcept;

    std::array<ParticleSlot, kMaxParticles> pool_{};
    std::array<ParticleInstanceGpu, kMaxParticles> gpuBuffer_{};
    uint32_t nextCursor_ = 0;
    uint32_t activeCount_ = 0;
    uint32_t rngState_ = 0x517CC1B7u;

    uint32_t vao_ = 0;
    uint32_t quadVbo_ = 0;
    uint32_t instVbo_ = 0;
    uint32_t shaderProgram_ = 0;
    int32_t locRight_ = -1;
    int32_t locUp_ = -1;
    bool gpuReady_ = false;
};

}  // namespace neon
