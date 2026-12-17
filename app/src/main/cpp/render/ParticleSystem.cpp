#include "render/ParticleSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>

#ifdef __ANDROID__
#include "render/Shader.hpp"
#include <GLES3/gl3.h>
#endif

namespace neon {

namespace {
constexpr float kTwoPi = 6.28318530718f;
}  // namespace

ParticleSystem::~ParticleSystem() {
    shutdown();
}

bool ParticleSystem::init() noexcept {
    clear();
    rngState_ = 0x517CC1B7u;
    return true;
}

void ParticleSystem::clear() noexcept {
    for (auto& p : pool_) {
        p.active = false;
        p.lifeRemaining = 0.0f;
    }
    nextCursor_ = 0;
    activeCount_ = 0;
}

float ParticleSystem::nextRand01() noexcept {
    uint32_t x = rngState_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState_ = (x != 0u) ? x : 0x9E3779B9u;
    return static_cast<float>(rngState_ & 0xFFFFu) / 65535.0f;
}

float ParticleSystem::nextRandSigned() noexcept {
    return nextRand01() * 2.0f - 1.0f;
}

void ParticleSystem::setGraphicsTier(GraphicsTier tier) noexcept {
    tier_ = tier;
    const uint32_t newCap = std::clamp(maxParticlesForTier(tier), 1u, kMaxParticles);
    if (newCap == activeCap_) {
        return;
    }
    activeCap_ = newCap;
    if (nextCursor_ >= activeCap_) {
        nextCursor_ %= activeCap_;
    }
    uint32_t alive = 0;
    for (uint32_t i = 0; i < kMaxParticles; ++i) {
        if (i >= activeCap_) {
            pool_[i].active = false;
            pool_[i].lifeRemaining = 0.0f;
        } else if (pool_[i].active) {
            ++alive;
        }
    }
    activeCount_ = alive;
}

uint32_t ParticleSystem::scaleEmitCount(uint32_t requestedCount) const noexcept {
    if (requestedCount == 0u) {
        return 0u;
    }
    const uint32_t cap = std::clamp(activeCap_, 1u, kMaxParticles);
    uint32_t scaled = requestedCount;
    if (tier_ == GraphicsTier::Low) {
        scaled = std::max(1u, (requestedCount + 1u) / 2u);
    } else if (tier_ == GraphicsTier::Medium) {
        scaled = std::max(1u, (requestedCount * 3u + 3u) / 4u);
    }
    return std::min(scaled, cap);
}

ParticleSystem::ParticleSlot& ParticleSystem::allocateSlot() noexcept {
    const uint32_t cap = std::clamp(activeCap_, 1u, kMaxParticles);
    if (nextCursor_ >= cap) {
        nextCursor_ %= cap;
    }
    for (uint32_t n = 0; n < cap; ++n) {
        const uint32_t idx = (nextCursor_ + n) % cap;
        if (!pool_[idx].active) {
            nextCursor_ = (idx + 1u) % cap;
            return pool_[idx];
        }
    }
    // Pool full: overwrite oldest cursor slot cleanly without allocation.
    const uint32_t idx = nextCursor_;
    nextCursor_ = (nextCursor_ + 1u) % cap;
    return pool_[idx];
}

void ParticleSystem::emitBurst(const ParticleEmitParams& baseParams, uint32_t count) noexcept {
    const uint32_t clamped = scaleEmitCount(count);
    for (uint32_t i = 0; i < clamped; ++i) {
        ParticleSlot& p = allocateSlot();
        const float angle = nextRand01() * kTwoPi;
        const float speedSpread = 1.5f + 3.5f * nextRand01();
        const float upBoost = 1.0f + 2.8f * nextRand01();

        p.pos = baseParams.position;
        p.vel = baseParams.velocity +
                glm::vec3(std::cos(angle) * speedSpread, upBoost, std::sin(angle) * speedSpread);
        p.color = baseParams.color;
        p.maxLife = std::max(0.05f, baseParams.lifetimeSec * (0.75f + 0.50f * nextRand01()));
        p.lifeRemaining = p.maxLife;
        p.size = std::max(0.04f, baseParams.size * (0.75f + 0.50f * nextRand01()));
        p.drag = baseParams.drag;
        p.gravity = baseParams.gravity;
        p.active = true;
    }
}

void ParticleSystem::emitSparks(const glm::vec3& origin,
                                uint32_t count,
                                const glm::vec4& color) noexcept {
    const uint32_t clamped = scaleEmitCount(count);
    for (uint32_t i = 0; i < clamped; ++i) {
        ParticleSlot& p = allocateSlot();
        const float angle = nextRand01() * kTwoPi;
        const float horizSpeed = 5.5f + 12.5f * nextRand01();
        const float vertSpeed = 4.0f + 9.5f * nextRand01();

        p.pos = origin + glm::vec3(nextRandSigned() * 0.45f, nextRand01() * 0.35f, nextRandSigned() * 0.35f);
        p.vel = glm::vec3(std::cos(angle) * horizSpeed,
                          vertSpeed,
                          std::sin(angle) * horizSpeed * 0.65f + 6.0f);
        // Mix primary hit color with hot white-amber spark tips
        const float hot = nextRand01() * 0.55f;
        p.color = glm::mix(color, glm::vec4(1.0f, 0.92f, 0.55f, 1.0f), hot);
        p.color.a = 1.6f;
        p.maxLife = 0.28f + 0.34f * nextRand01();
        p.lifeRemaining = p.maxLife;
        p.size = 0.14f + 0.16f * nextRand01();
        p.drag = 1.4f;
        p.gravity = 24.0f;
        p.active = true;
    }
}

void ParticleSystem::emitOrbBurst(const glm::vec3& origin,
                                  const glm::vec4& color,
                                  bool isPerfect) noexcept {
    const uint32_t baseCount = isPerfect ? 20u : 12u;
    const uint32_t count = scaleEmitCount(baseCount);
    for (uint32_t i = 0; i < count; ++i) {
        ParticleSlot& p = allocateSlot();
        const float angle = (static_cast<float>(i) / static_cast<float>(count)) * kTwoPi +
                            nextRandSigned() * 0.22f;
        const float ringSpeed = (isPerfect ? 6.5f : 4.5f) * (0.70f + 0.60f * nextRand01());
        const float ySpeed = 1.5f + 4.5f * nextRand01();

        p.pos = origin + glm::vec3(0.0f, 0.12f, 0.0f);
        p.vel = glm::vec3(std::cos(angle) * ringSpeed, ySpeed, std::sin(angle) * ringSpeed * 0.45f);
        p.color = isPerfect
                      ? glm::mix(color, glm::vec4(1.0f, 1.0f, 1.0f, 1.0f), 0.35f * nextRand01())
                      : color;
        p.color.a = isPerfect ? 1.55f : 1.15f;
        p.maxLife = 0.24f + 0.22f * nextRand01();
        p.lifeRemaining = p.maxLife;
        p.size = (isPerfect ? 0.28f : 0.20f) * (0.80f + 0.40f * nextRand01());
        p.drag = 3.6f;
        p.gravity = 4.0f;
        p.active = true;
    }
}

void ParticleSystem::emitWheelTrail(const glm::vec3& leftPos,
                                    const glm::vec3& rightPos,
                                    const glm::vec4& color,
                                    float overdriveFactor) noexcept {
    const float od = std::clamp(overdriveFactor, 0.0f, 1.0f);
    const std::array<glm::vec3, 2> wheels = {leftPos, rightPos};
    for (const glm::vec3& wp : wheels) {
        ParticleSlot& p = allocateSlot();
        p.pos = wp + glm::vec3(nextRandSigned() * 0.05f, 0.06f, 0.0f);
        p.vel = glm::vec3(nextRandSigned() * 0.25f, 0.18f + 0.25f * od, 0.0f);
        p.color = glm::mix(color, glm::vec4(1.0f, 0.85f, 0.25f, 1.0f), od * 0.35f);
        p.color.a = 0.85f + 0.65f * od;
        p.maxLife = 0.16f + 0.12f * od;
        p.lifeRemaining = p.maxLife;
        p.size = 0.22f + 0.14f * od;
        p.drag = 0.5f;
        p.gravity = 0.0f;
        p.active = true;
    }
}

void ParticleSystem::step(float dtSec, float worldScrollSpeed) noexcept {
    if (dtSec <= 0.0f) {
        return;
    }

    const uint32_t cap = std::clamp(activeCap_, 1u, kMaxParticles);
    uint32_t alive = 0;
    for (uint32_t i = 0; i < cap; ++i) {
        ParticleSlot& p = pool_[i];
        if (!p.active) {
            continue;
        }
        p.lifeRemaining -= dtSec;
        if (p.lifeRemaining <= 0.0f) {
            p.active = false;
            continue;
        }

        p.vel.y -= p.gravity * dtSec;
        const float damp = std::exp(-p.drag * dtSec);
        p.vel *= damp;

        p.pos += p.vel * dtSec;
        p.pos.z += worldScrollSpeed * dtSec;

        // Crisp road bounce for sparks
        if (p.gravity > 1.0f && p.pos.y < 0.06f) {
            p.pos.y = 0.06f;
            if (p.vel.y < 0.0f) {
                p.vel.y = -p.vel.y * 0.45f;
            }
        }

        ++alive;
    }
    activeCount_ = alive;
}

#ifdef __ANDROID__

bool ParticleSystem::initGpu(AAssetManager* assetManager) {
    static_assert(std::is_same_v<GLuint, uint32_t>, "GLuint must match uint32_t");
    shutdown();
    init();

    if (!assetManager) {
        return false;
    }

    Shader shader;
    if (!shader.loadFromAssets(assetManager, "shaders/particle.vert", "shaders/particle.frag")) {
        return false;
    }
    locRight_ = shader.uniformLocation("uBillboardRight");
    locUp_ = shader.uniformLocation("uBillboardUp");
    shaderProgram_ = shader.release();

    static constexpr float kQuadVerts[8] = {
        -0.5f, -0.5f,
         0.5f, -0.5f,
         0.5f,  0.5f,
        -0.5f,  0.5f,
    };

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &quadVbo_);
    glGenBuffers(1, &instVbo_);

    glBindVertexArray(vao_);

    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVerts), kQuadVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);

    glBindBuffer(GL_ARRAY_BUFFER, instVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(kMaxParticles * sizeof(ParticleInstanceGpu)),
                 nullptr,
                 GL_DYNAMIC_DRAW);

    constexpr GLsizei instStride = static_cast<GLsizei>(sizeof(ParticleInstanceGpu));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, instStride,
                          reinterpret_cast<const void*>(offsetof(ParticleInstanceGpu, posSize)));
    glVertexAttribDivisor(1, 1);

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, instStride,
                          reinterpret_cast<const void*>(offsetof(ParticleInstanceGpu, color)));
    glVertexAttribDivisor(2, 1);

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    gpuReady_ = true;
    return true;
}

void ParticleSystem::shutdown() noexcept {
    if (instVbo_ != 0) {
        glDeleteBuffers(1, &instVbo_);
        instVbo_ = 0;
    }
    if (quadVbo_ != 0) {
        glDeleteBuffers(1, &quadVbo_);
        quadVbo_ = 0;
    }
    if (vao_ != 0) {
        glDeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
    if (shaderProgram_ != 0) {
        glDeleteProgram(shaderProgram_);
        shaderProgram_ = 0;
    }
    locRight_ = -1;
    locUp_ = -1;
    gpuReady_ = false;
    clear();
}

void ParticleSystem::render(const glm::mat4& /*viewProj*/,
                            const glm::vec3& camRight,
                            const glm::vec3& camUp) noexcept {
    if (!gpuReady_ || shaderProgram_ == 0 || vao_ == 0) {
        return;
    }

    const uint32_t cap = std::clamp(activeCap_, 1u, kMaxParticles);
    uint32_t instanceCount = 0;
    for (uint32_t i = 0; i < cap; ++i) {
        const ParticleSlot& p = pool_[i];
        if (!p.active || p.maxLife <= 0.0f) {
            continue;
        }
        const float t = std::clamp(p.lifeRemaining / p.maxLife, 0.0f, 1.0f);
        const float sizeScale = p.size * (0.45f + 0.55f * t);
        const float alphaFade = t * t * p.color.a;
        gpuBuffer_[instanceCount++] = ParticleInstanceGpu{
            glm::vec4(p.pos, sizeScale),
            glm::vec4(p.color.r, p.color.g, p.color.b, alphaFade),
        };
    }

    if (instanceCount == 0) {
        return;
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    glUseProgram(shaderProgram_);
    if (locRight_ >= 0) {
        glUniform3f(locRight_, camRight.x, camRight.y, camRight.z);
    }
    if (locUp_ >= 0) {
        glUniform3f(locUp_, camUp.x, camUp.y, camUp.z);
    }

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo_);
    glBufferSubData(GL_ARRAY_BUFFER,
                    0,
                    static_cast<GLsizeiptr>(instanceCount * sizeof(ParticleInstanceGpu)),
                    gpuBuffer_.data());

    glDrawArraysInstanced(GL_TRIANGLE_FAN, 0, 4, static_cast<GLsizei>(instanceCount));

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void ParticleSystem::render(const glm::mat4& viewProj) noexcept {
    render(viewProj, glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
}

#else

bool ParticleSystem::initGpu(AAssetManager* /*assetManager*/) {
    return init();
}

void ParticleSystem::shutdown() noexcept {
    clear();
    gpuReady_ = false;
}

void ParticleSystem::render(const glm::mat4& /*viewProj*/,
                            const glm::vec3& /*camRight*/,
                            const glm::vec3& /*camUp*/) noexcept {}

void ParticleSystem::render(const glm::mat4& /*viewProj*/) noexcept {}

#endif

}  // namespace neon
