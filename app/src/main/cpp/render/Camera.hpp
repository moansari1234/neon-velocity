#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace neon {

/// Camera angle presets (Chase in normal gameplay; cycles across dramatic angles in Cinematic mode).
enum class CameraMode : uint8_t {
    Chase = 0,
    CinematicLow,
    CinematicOrbit,
    CinematicHighSweep,
    GarageTurntable
};

/// Chase camera with smooth lateral follow, subtle banking roll tilt,
/// dynamic FOV lerp (62..84 deg), 220 ms damped hit-shake impulse, and Cinematic mode cycling.
class Camera {
public:
    static constexpr float kBaseFovDeg = 62.0f;
    static constexpr float kMaxFovDeg = 84.0f;
    static constexpr float kFollowOffsetY = 2.45f;
    static constexpr float kFollowOffsetZ = 5.85f;
    static constexpr float kLookAheadZ = -18.0f;
    static constexpr float kCinematicCycleSec = 6.5f;
    static constexpr float kGarageOrbitRadius = 5.4f;
    static constexpr float kGarageDefaultYawRad = 0.65f;
    static constexpr float kGarageDefaultPitchDeg = 10.0f;

    Camera() noexcept = default;

    void reset() noexcept;

    /// Triggers a 220 ms damped screen shake (used on obstacle collisions).
    void triggerShake(float amplitude = 0.35f, float durationSec = 0.22f) noexcept;

    /// Enables or disables automatic dramatic angle cycling for Cinematic race mode.
    void setCinematicMode(bool enabled) noexcept;
    bool isCinematicMode() const noexcept { return cinematicMode_; }

    /// Enables or disables 360-degree Garage turntable orbit around the vehicle.
    void setGarageTurntable(bool enabled,
                            float yawRad = kGarageDefaultYawRad,
                            float pitchDeg = kGarageDefaultPitchDeg) noexcept;
    bool isGarageTurntable() const noexcept { return garageTurntable_; }

    CameraMode activeCameraMode() const noexcept { return activeMode_; }

    /// Computes dynamic target FOV in [62, 84] deg from smooth energy, Overdrive, and mode speed.
    static float computeTargetFov(float smoothEnergy,
                                  float overdriveFactor,
                                  float modeSpeedMult = 1.0f) noexcept;

    /// Advances camera smoothing at fixed simulation step.
    void step(float dtSec,
              float targetCarX,
              float carRollDeg,
              float targetFovDeg) noexcept;

    /// Computes interpolated camera position and ViewProjection matrix.
    glm::mat4 computeViewProj(float aspectRatio,
                              float alpha,
                              glm::vec3& outCameraPos) const noexcept;

    /// Computes camera-facing right and up basis vectors for particle billboarding.
    void computeBasisVectors(float alpha,
                             glm::vec3& outRight,
                             glm::vec3& outUp) const noexcept;

    float fovDeg() const noexcept { return fovDeg_; }

private:
    void computeDesiredPose(float carX,
                            CameraMode mode,
                            glm::vec3& outOffset,
                            glm::vec3& outTarget) const noexcept;

    float posX_ = 0.0f;
    float prevPosX_ = 0.0f;
    float rollDeg_ = 0.0f;
    float prevRollDeg_ = 0.0f;
    float fovDeg_ = kBaseFovDeg;
    float prevFovDeg_ = kBaseFovDeg;

    glm::vec3 camPos_{0.0f, kFollowOffsetY, kFollowOffsetZ};
    glm::vec3 prevCamPos_{0.0f, kFollowOffsetY, kFollowOffsetZ};
    glm::vec3 lookTarget_{0.0f, 0.95f, kLookAheadZ};
    glm::vec3 prevLookTarget_{0.0f, 0.95f, kLookAheadZ};

    bool cinematicMode_ = false;
    bool garageTurntable_ = false;
    CameraMode activeMode_ = CameraMode::Chase;
    float cinematicTimerSec_ = 0.0f;
    float cinematicOrbitPhase_ = 0.0f;
    float targetGarageYawRad_ = kGarageDefaultYawRad;
    float smoothedGarageYawRad_ = kGarageDefaultYawRad;
    float targetGaragePitchDeg_ = kGarageDefaultPitchDeg;
    float smoothedGaragePitchDeg_ = kGarageDefaultPitchDeg;

    float shakeTimer_ = 0.0f;
    float shakeDuration_ = 0.22f;
    float shakeAmplitude_ = 0.0f;
    float shakePhase_ = 0.0f;
};

}  // namespace neon
