#pragma once

#include <glm/glm.hpp>

namespace neon {

/// Chase camera with smooth lateral follow, subtle banking roll tilt,
/// dynamic FOV lerp (62..84 deg), and damped hit-shake impulse.
class Camera {
public:
    static constexpr float kBaseFovDeg = 62.0f;
    static constexpr float kMaxFovDeg = 84.0f;
    static constexpr float kFollowOffsetY = 2.45f;
    static constexpr float kFollowOffsetZ = 5.85f;
    static constexpr float kLookAheadZ = -18.0f;

    Camera() noexcept = default;

    void reset() noexcept;

    /// Triggers a 220 ms damped screen shake (used on obstacle collisions in Phase 3).
    void triggerShake(float amplitude = 0.35f, float durationSec = 0.22f) noexcept;

    /// Advances camera smoothing at fixed simulation step.
    void step(float dtSec,
              float targetCarX,
              float carRollDeg,
              float targetFovDeg) noexcept;

    /// Computes interpolated camera position and ViewProjection matrix.
    glm::mat4 computeViewProj(float aspectRatio,
                              float alpha,
                              glm::vec3& outCameraPos) const noexcept;

    float fovDeg() const noexcept { return fovDeg_; }

private:
    float posX_ = 0.0f;
    float prevPosX_ = 0.0f;
    float rollDeg_ = 0.0f;
    float prevRollDeg_ = 0.0f;
    float fovDeg_ = kBaseFovDeg;
    float prevFovDeg_ = kBaseFovDeg;

    float shakeTimer_ = 0.0f;
    float shakeDuration_ = 0.22f;
    float shakeAmplitude_ = 0.0f;
    float shakePhase_ = 0.0f;
};

}  // namespace neon
