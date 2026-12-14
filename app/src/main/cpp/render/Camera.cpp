#include "render/Camera.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace neon {

void Camera::reset() noexcept {
    posX_ = 0.0f;
    prevPosX_ = 0.0f;
    rollDeg_ = 0.0f;
    prevRollDeg_ = 0.0f;
    fovDeg_ = kBaseFovDeg;
    prevFovDeg_ = kBaseFovDeg;
    shakeTimer_ = 0.0f;
    shakeAmplitude_ = 0.0f;
    shakePhase_ = 0.0f;
}

void Camera::triggerShake(float amplitude, float durationSec) noexcept {
    shakeAmplitude_ = std::max(0.0f, amplitude);
    shakeDuration_ = std::max(0.01f, durationSec);
    shakeTimer_ = shakeDuration_;
}

void Camera::step(float dtSec,
                  float targetCarX,
                  float carRollDeg,
                  float targetFovDeg) noexcept {
    if (dtSec <= 0.0f) {
        return;
    }

    prevPosX_ = posX_;
    prevRollDeg_ = rollDeg_;
    prevFovDeg_ = fovDeg_;

    // Smooth camera tracking (~0.72x of car lateral movement keeps road framed nicely)
    const float desiredX = targetCarX * 0.72f;
    const float followLerp = std::min(1.0f, dtSec * 12.0f);
    posX_ += (desiredX - posX_) * followLerp;

    const float desiredRoll = carRollDeg * 0.22f;
    const float rollLerp = std::min(1.0f, dtSec * 10.0f);
    rollDeg_ += (desiredRoll - rollDeg_) * rollLerp;

    const float clampedFov = std::clamp(targetFovDeg, kBaseFovDeg, kMaxFovDeg);
    const float fovLerp = std::min(1.0f, dtSec * 6.0f);
    fovDeg_ += (clampedFov - fovDeg_) * fovLerp;

    if (shakeTimer_ > 0.0f) {
        shakeTimer_ = std::max(0.0f, shakeTimer_ - dtSec);
        shakePhase_ += dtSec * 58.0f;
    }
}

glm::mat4 Camera::computeViewProj(float aspectRatio,
                                  float alpha,
                                  glm::vec3& outCameraPos) const noexcept {
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    const float interpX = prevPosX_ + (posX_ - prevPosX_) * t;
    const float interpRoll = prevRollDeg_ + (rollDeg_ - prevRollDeg_) * t;
    const float interpFov = prevFovDeg_ + (fovDeg_ - prevFovDeg_) * t;

    float shakeX = 0.0f;
    float shakeY = 0.0f;
    if (shakeTimer_ > 0.0f && shakeDuration_ > 0.0f) {
        const float decay = shakeTimer_ / shakeDuration_;
        shakeX = std::sin(shakePhase_) * shakeAmplitude_ * decay;
        shakeY = std::cos(shakePhase_ * 1.37f) * shakeAmplitude_ * 0.7f * decay;
    }

    outCameraPos = glm::vec3(interpX + shakeX, kFollowOffsetY + shakeY, kFollowOffsetZ);
    const glm::vec3 target(interpX * 0.85f, 0.95f, kLookAheadZ);

    const float rollRad = glm::radians(interpRoll);
    const glm::vec3 up(std::sin(rollRad), std::cos(rollRad), 0.0f);

    const glm::mat4 view = glm::lookAt(outCameraPos, target, glm::normalize(up));
    const float safeAspect = std::max(0.5f, aspectRatio);
    const glm::mat4 proj = glm::perspective(glm::radians(interpFov), safeAspect, 0.25f, 300.0f);
    return proj * view;
}

}  // namespace neon
