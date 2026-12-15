#pragma once

#include <cstdint>

namespace neon {

/// 3-lane spring-damper vehicle controller with banking, overdrive pitch, and wheel spin.
/// Pure C++20 with zero platform dependencies (runs identically on Android and desktop tests).
class VehicleController {
public:
    static constexpr int32_t kNumLanes = 3;
    static constexpr int32_t kMinLane = 0;
    static constexpr int32_t kMaxLane = 2;
    static constexpr float kLaneSpacing = 3.2f;       // Lanes at -3.2, 0.0, +3.2
    static constexpr float kSpringStiffness = 260.0f;
    static constexpr float kSpringDamping = 28.0f;
    static constexpr float kBaseSpeed = 48.0f;        // u/s
    static constexpr float kWheelRadius = 0.36f;
    static constexpr float kDefaultMaxBankDeg = 18.0f;
    static constexpr float kHoverbikeMaxBankDeg = 28.0f;
    static constexpr float kBankVelocityScale = 1.6f;

    VehicleController() noexcept = default;

    void reset(int32_t startLane = 1) noexcept;

    /// Shifts target lane by delta (-1 left, +1 right), clamped to [0, 2].
    /// Returns true if target lane actually changed.
    bool shiftLane(int32_t delta) noexcept;

    /// Directly snaps target lane (used by Direct 3-Lane Drag Bar), clamped to [0, 2].
    /// Returns true if target lane actually changed.
    bool setTargetLane(int32_t lane) noexcept;

    /// Configures max banking angle (18 deg for cars, 28 deg for Pulse-X hoverbike).
    void setHoverbikeMode(bool isHoverbike) noexcept {
        maxBankDeg_ = isHoverbike ? kHoverbikeMaxBankDeg : kDefaultMaxBankDeg;
    }

    /// Computes instantaneous world forward speed per HANDOFF.md Section 5.1:
    /// v(t) = v_base * M_mode * (1.0 + 0.45 * E_smooth(t) + 0.15 * overdrive)
    static float computeEffectiveSpeed(float modeMultiplier,
                                       float smoothEnergy,
                                       float overdriveFactor) noexcept;

    /// Advances spring lane physics, banking roll, pitch, wheel spin, and forward scroll.
    void step(float dtSec,
              float modeMultiplier,
              float smoothEnergy,
              float overdriveFactor) noexcept;

    static constexpr float laneToX(int32_t lane) noexcept {
        return static_cast<float>(lane - 1) * kLaneSpacing;
    }

    int32_t targetLane() const noexcept { return targetLane_; }
    float positionX() const noexcept { return posX_; }
    float prevPositionX() const noexcept { return prevPosX_; }
    float velocityX() const noexcept { return velX_; }
    float rollDeg() const noexcept { return rollDeg_; }
    float prevRollDeg() const noexcept { return prevRollDeg_; }
    float pitchDeg() const noexcept { return pitchDeg_; }
    float prevPitchDeg() const noexcept { return prevPitchDeg_; }
    float overdriveVisual() const noexcept { return overdriveVisual_; }
    float forwardSpeed() const noexcept { return forwardSpeed_; }
    float distanceTraveled() const noexcept { return distanceTraveled_; }
    float prevDistanceTraveled() const noexcept { return prevDistanceTraveled_; }
    float wheelSpinRad() const noexcept { return wheelSpinRad_; }

private:
    int32_t targetLane_ = 1;
    float posX_ = 0.0f;
    float prevPosX_ = 0.0f;
    float velX_ = 0.0f;
    float rollDeg_ = 0.0f;
    float prevRollDeg_ = 0.0f;
    float pitchDeg_ = 0.0f;
    float prevPitchDeg_ = 0.0f;
    float overdriveVisual_ = 0.0f;
    float forwardSpeed_ = kBaseSpeed;
    float distanceTraveled_ = 0.0f;
    float prevDistanceTraveled_ = 0.0f;
    float wheelSpinRad_ = 0.0f;
    float maxBankDeg_ = kDefaultMaxBankDeg;
};

}  // namespace neon
