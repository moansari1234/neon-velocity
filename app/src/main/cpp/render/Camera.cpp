#include "render/Camera.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace neon {

namespace {
constexpr std::array<CameraMode, 4> kCinematicSequence = {
    CameraMode::CinematicLow,
    CameraMode::CinematicOrbit,
    CameraMode::Chase,
    CameraMode::CinematicHighSweep,
};
}  // namespace

void Camera::reset() noexcept {
    posX_ = 0.0f;
    prevPosX_ = 0.0f;
    rollDeg_ = 0.0f;
    prevRollDeg_ = 0.0f;
    fovDeg_ = kBaseFovDeg;
    prevFovDeg_ = kBaseFovDeg;

    camPos_ = glm::vec3(0.0f, kFollowOffsetY, kFollowOffsetZ);
    prevCamPos_ = camPos_;
    lookTarget_ = glm::vec3(0.0f, 0.95f, kLookAheadZ);
    prevLookTarget_ = lookTarget_;

    activeMode_ = garageTurntable_
                      ? CameraMode::GarageTurntable
                      : (cinematicMode_ ? CameraMode::CinematicLow : CameraMode::Chase);
    cinematicTimerSec_ = 0.0f;
    cinematicOrbitPhase_ = 0.0f;
    smoothedGarageYawRad_ = targetGarageYawRad_;
    smoothedGaragePitchDeg_ = targetGaragePitchDeg_;

    shakeTimer_ = 0.0f;
    shakeAmplitude_ = 0.0f;
    shakePhase_ = 0.0f;
}

void Camera::triggerShake(float amplitude, float durationSec) noexcept {
    shakeAmplitude_ = std::max(0.0f, amplitude);
    shakeDuration_ = std::max(0.01f, durationSec);
    shakeTimer_ = shakeDuration_;
}

void Camera::setCinematicMode(bool enabled) noexcept {
    if (cinematicMode_ == enabled) {
        return;
    }
    cinematicMode_ = enabled;
    cinematicTimerSec_ = 0.0f;
    if (!garageTurntable_) {
        activeMode_ = enabled ? CameraMode::CinematicLow : CameraMode::Chase;
    }
}

void Camera::setGarageTurntable(bool enabled, float yawRad, float pitchDeg) noexcept {
    const bool wasEnabled = garageTurntable_;
    garageTurntable_ = enabled;

    const float safeYaw = std::isfinite(yawRad) ? yawRad : kGarageDefaultYawRad;
    const float safePitch = std::isfinite(pitchDeg)
                                ? std::clamp(pitchDeg, -5.0f, 55.0f)
                                : kGarageDefaultPitchDeg;
    targetGarageYawRad_ = safeYaw;
    targetGaragePitchDeg_ = safePitch;

    if (enabled) {
        if (!wasEnabled) {
            smoothedGarageYawRad_ = safeYaw;
            smoothedGaragePitchDeg_ = safePitch;
        }
        activeMode_ = CameraMode::GarageTurntable;
    } else {
        activeMode_ = cinematicMode_ ? CameraMode::CinematicLow : CameraMode::Chase;
    }
}

float Camera::computeTargetFov(float smoothEnergy,
                               float overdriveFactor,
                               float modeSpeedMult) noexcept {
    const float e = std::clamp(smoothEnergy, 0.0f, 1.0f);
    const float od = std::clamp(overdriveFactor, 0.0f, 1.0f);
    const float speedBonus = std::clamp((modeSpeedMult - 1.0f) * 8.0f, -2.0f, 4.0f);
    const float fov = kBaseFovDeg + 11.0f * e + 9.5f * od + speedBonus;
    return std::clamp(fov, kBaseFovDeg, kMaxFovDeg);
}

void Camera::computeDesiredPose(float followX,
                                CameraMode mode,
                                glm::vec3& outPos,
                                glm::vec3& outTarget) const noexcept {
    switch (mode) {
        case CameraMode::Chase:
            outPos = glm::vec3(followX, kFollowOffsetY, kFollowOffsetZ);
            outTarget = glm::vec3(followX * 0.85f, 0.95f, kLookAheadZ);
            break;

        case CameraMode::CinematicLow:
            outPos = glm::vec3(followX * 0.88f - 1.25f, 0.92f, 4.05f);
            outTarget = glm::vec3(followX * 0.65f, 0.85f, -24.0f);
            break;

        case CameraMode::CinematicOrbit: {
            const float angle = std::sin(cinematicOrbitPhase_) * 0.78f;  // +/-45 deg sweep
            const float radius = 6.2f;
            outPos = glm::vec3(followX + std::sin(angle) * radius,
                               2.25f + 0.55f * std::cos(cinematicOrbitPhase_ * 0.7f),
                               std::cos(angle) * radius);
            outTarget = glm::vec3(followX * 0.75f, 0.95f, -9.5f);
            break;
        }

        case CameraMode::CinematicHighSweep:
            outPos = glm::vec3(followX * 0.55f + std::sin(cinematicOrbitPhase_ * 0.65f) * 2.6f,
                               4.55f,
                               8.40f);
            outTarget = glm::vec3(followX * 0.45f, 0.65f, -26.0f);
            break;

        case CameraMode::GarageTurntable: {
            const float pitchRad = glm::radians(smoothedGaragePitchDeg_);
            const float horizRadius = kGarageOrbitRadius * std::cos(pitchRad);
            const float camY = std::max(0.45f, 0.58f + kGarageOrbitRadius * std::sin(pitchRad));
            outPos = glm::vec3(followX + std::sin(smoothedGarageYawRad_) * horizRadius,
                               camY,
                               std::cos(smoothedGarageYawRad_) * horizRadius);
            outTarget = glm::vec3(followX, 0.55f, 0.0f);
            break;
        }
    }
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
    prevCamPos_ = camPos_;
    prevLookTarget_ = lookTarget_;

    // Smooth camera tracking (~0.72x of car lateral movement keeps road framed nicely;
    // 1.0x in Garage turntable so orbit centers cleanly on the vehicle).
    const float desiredX = garageTurntable_ ? targetCarX : (targetCarX * 0.72f);
    const float followLerp = std::min(1.0f, dtSec * 12.0f);
    posX_ += (desiredX - posX_) * followLerp;

    if (garageTurntable_) {
        activeMode_ = CameraMode::GarageTurntable;
        const float orbitLerp = std::min(1.0f, dtSec * 14.0f);
        smoothedGarageYawRad_ += (targetGarageYawRad_ - smoothedGarageYawRad_) * orbitLerp;
        smoothedGaragePitchDeg_ += (targetGaragePitchDeg_ - smoothedGaragePitchDeg_) * orbitLerp;
    } else if (cinematicMode_) {
        cinematicTimerSec_ += dtSec;
        cinematicOrbitPhase_ += dtSec * 0.55f;
        const std::size_t idx =
            static_cast<std::size_t>(cinematicTimerSec_ / kCinematicCycleSec) %
            kCinematicSequence.size();
        activeMode_ = kCinematicSequence[idx];
    } else {
        activeMode_ = CameraMode::Chase;
    }

    const float rollScale = garageTurntable_
                                ? 0.0f
                                : ((activeMode_ == CameraMode::CinematicLow) ? 0.32f : 0.22f);
    const float desiredRoll = carRollDeg * rollScale;
    const float rollLerp = std::min(1.0f, dtSec * 10.0f);
    rollDeg_ += (desiredRoll - rollDeg_) * rollLerp;

    const float clampedFov = std::clamp(targetFovDeg, kBaseFovDeg, kMaxFovDeg);
    const float fovLerp = std::min(1.0f, dtSec * 6.0f);
    fovDeg_ += (clampedFov - fovDeg_) * fovLerp;

    glm::vec3 desiredCamPos(0.0f);
    glm::vec3 desiredTarget(0.0f);
    computeDesiredPose(posX_, activeMode_, desiredCamPos, desiredTarget);

    if (!cinematicMode_ && !garageTurntable_ &&
        glm::dot(camPos_ - desiredCamPos, camPos_ - desiredCamPos) < 0.002f) {
        camPos_ = desiredCamPos;
        lookTarget_ = desiredTarget;
    } else {
        const float poseRate = garageTurntable_ ? 10.0f : (cinematicMode_ ? 3.2f : 12.0f);
        const float poseLerp = std::min(1.0f, dtSec * poseRate);
        camPos_ += (desiredCamPos - camPos_) * poseLerp;
        lookTarget_ += (desiredTarget - lookTarget_) * poseLerp;
    }

    if (shakeTimer_ > 0.0f) {
        shakeTimer_ = std::max(0.0f, shakeTimer_ - dtSec);
        shakePhase_ += dtSec * 58.0f;
    }
}

glm::mat4 Camera::computeViewProj(float aspectRatio,
                                  float alpha,
                                  glm::vec3& outCameraPos) const noexcept {
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    const float interpRoll = prevRollDeg_ + (rollDeg_ - prevRollDeg_) * t;
    const float interpFov = prevFovDeg_ + (fovDeg_ - prevFovDeg_) * t;
    const glm::vec3 interpPos = prevCamPos_ + (camPos_ - prevCamPos_) * t;
    const glm::vec3 interpTarget = prevLookTarget_ + (lookTarget_ - prevLookTarget_) * t;

    float shakeX = 0.0f;
    float shakeY = 0.0f;
    if (shakeTimer_ > 0.0f && shakeDuration_ > 0.0f) {
        const float decay = shakeTimer_ / shakeDuration_;
        shakeX = std::sin(shakePhase_) * shakeAmplitude_ * decay;
        shakeY = std::cos(shakePhase_ * 1.37f) * shakeAmplitude_ * 0.7f * decay;
    }

    outCameraPos = interpPos + glm::vec3(shakeX, shakeY, 0.0f);
    const glm::vec3 target = interpTarget;

    const float rollRad = glm::radians(interpRoll);
    const glm::vec3 up(std::sin(rollRad), std::cos(rollRad), 0.0f);

    const glm::mat4 view = glm::lookAt(outCameraPos, target, glm::normalize(up));
    const float safeAspect = std::max(0.5f, aspectRatio);
    const glm::mat4 proj = glm::perspective(glm::radians(interpFov), safeAspect, 0.25f, 300.0f);
    return proj * view;
}

void Camera::computeBasisVectors(float alpha,
                                 glm::vec3& outRight,
                                 glm::vec3& outUp) const noexcept {
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    const float interpRoll = prevRollDeg_ + (rollDeg_ - prevRollDeg_) * t;
    const glm::vec3 interpPos = prevCamPos_ + (camPos_ - prevCamPos_) * t;
    const glm::vec3 interpTarget = prevLookTarget_ + (lookTarget_ - prevLookTarget_) * t;

    const glm::vec3 forward = glm::normalize(interpTarget - interpPos);
    const float rollRad = glm::radians(interpRoll);
    const glm::vec3 worldUp = glm::normalize(glm::vec3(std::sin(rollRad), std::cos(rollRad), 0.0f));
    outRight = glm::normalize(glm::cross(forward, worldUp));
    outUp = glm::normalize(glm::cross(outRight, forward));
}

}  // namespace neon
