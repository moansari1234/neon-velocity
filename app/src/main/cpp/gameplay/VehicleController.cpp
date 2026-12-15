#include "gameplay/VehicleController.hpp"

#include <algorithm>
#include <cmath>

namespace neon {

namespace {
constexpr float kTwoPi = 6.28318530718f;
}  // namespace

void VehicleController::reset(int32_t startLane) noexcept {
    targetLane_ = std::clamp(startLane, kMinLane, kMaxLane);
    posX_ = laneToX(targetLane_);
    prevPosX_ = posX_;
    velX_ = 0.0f;
    rollDeg_ = 0.0f;
    prevRollDeg_ = 0.0f;
    pitchDeg_ = 0.0f;
    prevPitchDeg_ = 0.0f;
    overdriveVisual_ = 0.0f;
    forwardSpeed_ = kBaseSpeed;
    distanceTraveled_ = 0.0f;
    prevDistanceTraveled_ = 0.0f;
    wheelSpinRad_ = 0.0f;
}

bool VehicleController::shiftLane(int32_t delta) noexcept {
    const int32_t clamped = std::clamp(targetLane_ + delta, kMinLane, kMaxLane);
    if (clamped == targetLane_) {
        return false;
    }
    targetLane_ = clamped;
    return true;
}

bool VehicleController::setTargetLane(int32_t lane) noexcept {
    const int32_t clamped = std::clamp(lane, kMinLane, kMaxLane);
    if (clamped == targetLane_) {
        return false;
    }
    targetLane_ = clamped;
    return true;
}

float VehicleController::computeEffectiveSpeed(float modeMultiplier,
                                               float smoothEnergy,
                                               float overdriveFactor) noexcept {
    const float clampedEnergy = std::clamp(smoothEnergy, 0.0f, 1.0f);
    const float clampedOverdrive = std::clamp(overdriveFactor, 0.0f, 1.0f);
    return kBaseSpeed * modeMultiplier * (1.0f + 0.45f * clampedEnergy + 0.15f * clampedOverdrive);
}

void VehicleController::step(float dtSec,
                             float modeMultiplier,
                             float smoothEnergy,
                             float overdriveFactor) noexcept {
    if (dtSec <= 0.0f) {
        return;
    }

    prevPosX_ = posX_;
    prevRollDeg_ = rollDeg_;
    prevPitchDeg_ = pitchDeg_;
    prevDistanceTraveled_ = distanceTraveled_;

    const float targetX = laneToX(targetLane_);
    const float displacement = posX_ - targetX;
    const float accelX = -kSpringStiffness * displacement - kSpringDamping * velX_;

    velX_ += accelX * dtSec;
    posX_ += velX_ * dtSec;

    rollDeg_ = std::clamp(-velX_ * kBankVelocityScale, -maxBankDeg_, maxBankDeg_);

    const float clampedOverdrive = std::clamp(overdriveFactor, 0.0f, 1.0f);
    overdriveVisual_ += (clampedOverdrive - overdriveVisual_) * std::min(1.0f, dtSec * 8.0f);
    const float targetPitch = 2.5f * clampedOverdrive;
    const float pitchLerp = std::min(1.0f, dtSec * 10.0f);
    pitchDeg_ += (targetPitch - pitchDeg_) * pitchLerp;

    forwardSpeed_ = computeEffectiveSpeed(modeMultiplier, smoothEnergy, clampedOverdrive);
    const float dz = forwardSpeed_ * dtSec;
    distanceTraveled_ += dz;

    wheelSpinRad_ += dz / kWheelRadius;
    if (wheelSpinRad_ >= kTwoPi) {
        wheelSpinRad_ = std::fmod(wheelSpinRad_, kTwoPi);
    }
}

}  // namespace neon
