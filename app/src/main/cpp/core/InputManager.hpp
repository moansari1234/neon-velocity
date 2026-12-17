#pragma once

#include "core/GameState.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

struct android_app;

namespace neon {

class UIManager;

/// Per-frame normalized input actions generated from touch, key, and gamepad events.
struct InputActions {
    int32_t laneDelta = 0;         // -1 left, +1 right, 0 none
    int32_t directLane = -1;       // 0..2 for DirectDrag mode, -1 otherwise
    bool pausePressed = false;
    bool resetPressed = false;
    bool tapAnywherePressed = false;
};

/// Processes AGDK GameActivity input buffers (touch, keyboard, gamepad) and
/// forwards touch pointer state to Dear ImGui without interfering with gameplay gestures.
class InputManager {
public:
    static constexpr float kDefaultSwipeThresholdDp = 36.0f;
    static constexpr int64_t kMaxSwipeDurationNs = 220'000'000LL;  // 220 ms
    static constexpr float kDirectDragRegionStartFrac = 0.70f;       // Bottom 30% of screen
    static constexpr float kJoystickTriggerThreshold = 0.55f;
    static constexpr float kJoystickReleaseThreshold = 0.30f;

    InputManager() noexcept = default;

    void setViewport(int32_t widthPx, int32_t heightPx, float densityScale) noexcept {
        viewportWidth_ = std::max(1, widthPx);
        viewportHeight_ = std::max(1, heightPx);
        densityScale_ = std::clamp(densityScale, 0.75f, 4.0f);
    }

    void setControlScheme(ControlScheme scheme) noexcept { scheme_ = scheme; }
    ControlScheme controlScheme() const noexcept { return scheme_; }

    void setSwipeSensitivity(float multiplier) noexcept {
        swipeSensitivity_ = std::clamp(multiplier, 0.5f, 2.0f);
    }
    float swipeSensitivity() const noexcept { return swipeSensitivity_; }

    /// Computes screen-space Direct 3-Lane Drag Bar bounds shared between InputManager and HudScreen.
    static void computeDirectDragBarBounds(int32_t viewportWidth,
                                           int32_t viewportHeight,
                                           float densityScale,
                                           float& outBarX0,
                                           float& outBarX1,
                                           float& outDragTopY) noexcept {
        const float w = static_cast<float>(std::max(1, viewportWidth));
        const float h = static_cast<float>(std::max(1, viewportHeight));
        const float clampedDensity = std::clamp(densityScale, 0.75f, 4.0f);
        const float barW = std::min(640.0f * clampedDensity, w * 0.62f);
        outBarX0 = (w - barW) * 0.5f;
        outBarX1 = outBarX0 + barW;
        outDragTopY = h * kDirectDragRegionStartFrac;
    }

    /// Maps screen X coordinate against the DirectDrag bar bounds to Lane 0/1/2 with optional hysteresis.
    static int32_t mapDirectDragXToLane(float x,
                                        float barX0,
                                        float barX1,
                                        int32_t prevLane = -1,
                                        float hysteresisPx = 0.0f) noexcept {
        const float barW = std::max(1.0f, barX1 - barX0);
        const float div1 = barX0 + barW * (1.0f / 3.0f);
        const float div2 = barX0 + barW * (2.0f / 3.0f);
        const float h = std::clamp(hysteresisPx, 0.0f, barW * 0.08f);

        if (prevLane < 0 || prevLane > 2 || h <= 0.0f) {
            if (x < div1) {
                return 0;
            }
            if (x < div2) {
                return 1;
            }
            return 2;
        }

        if (prevLane == 0) {
            if (x >= div2 + h) {
                return 2;
            }
            if (x >= div1 + h) {
                return 1;
            }
            return 0;
        }
        if (prevLane == 1) {
            if (x <= div1 - h) {
                return 0;
            }
            if (x >= div2 + h) {
                return 2;
            }
            return 1;
        }
        // prevLane == 2
        if (x <= div1 - h) {
            return 0;
        }
        if (x <= div2 - h) {
            return 1;
        }
        return 2;
    }

    /// Polls GameActivity input buffers and returns consolidated InputActions for this frame.
    InputActions poll(android_app* app, UIManager* uiManager) noexcept;

    /// Pure platform-independent gesture/gamepad state handlers (also testable on desktop).
    void handleTouchDown(int32_t pointerId,
                         float x,
                         float y,
                         int64_t eventTimeNs,
                         bool capturedByUi,
                         InputActions& outActions) noexcept {
        hasActiveTouch_ = true;
        activePointerId_ = pointerId;
        touchStartX_ = x;
        touchStartY_ = y;
        touchStartTimeNs_ = eventTimeNs;
        swipeTriggered_ = false;
        directDragEngaged_ = false;
        lastDirectLane_ = -1;
        touchCapturedByUi_ = capturedByUi;

        if (touchCapturedByUi_) {
            return;
        }

        outActions.tapAnywherePressed = true;

        if (scheme_ == ControlScheme::SplitTap) {
            const float midX = static_cast<float>(viewportWidth_) * 0.5f;
            outActions.laneDelta += (x < midX) ? -1 : +1;
        } else if (scheme_ == ControlScheme::DirectDrag) {
            float barX0 = 0.0f;
            float barX1 = 0.0f;
            float dragTopY = 0.0f;
            computeDirectDragBarBounds(
                viewportWidth_, viewportHeight_, densityScale_, barX0, barX1, dragTopY);
            if (y >= dragTopY) {
                directDragEngaged_ = true;
                const int32_t lane = mapDirectDragXToLane(x, barX0, barX1, -1, 0.0f);
                lastDirectLane_ = lane;
                outActions.directLane = lane;
            }
        }
    }

    /// Handles secondary pointer down for multi-touch Split-Tap or uncaptured Swipe/Drag.
    void handleSecondaryTouchDown(int32_t pointerId,
                                  float x,
                                  float y,
                                  int64_t eventTimeNs,
                                  bool capturedByUi,
                                  InputActions& outActions) noexcept {
        if (capturedByUi) {
            return;
        }
        if (!hasActiveTouch_) {
            handleTouchDown(pointerId, x, y, eventTimeNs, false, outActions);
            return;
        }
        // In Split-Tap mode, alternating thumb taps frequently overlap before the first lifts.
        if (scheme_ == ControlScheme::SplitTap) {
            const float midX = static_cast<float>(viewportWidth_) * 0.5f;
            outActions.laneDelta += (x < midX) ? -1 : +1;
        }
    }

    void handleTouchMove(int32_t pointerId,
                         float x,
                         float y,
                         int64_t eventTimeNs,
                         InputActions& outActions) noexcept {
        if (!hasActiveTouch_ || pointerId != activePointerId_ || touchCapturedByUi_) {
            return;
        }

        if (scheme_ == ControlScheme::Swipe) {
            if (swipeTriggered_) {
                return;
            }
            const int64_t dtNs = eventTimeNs - touchStartTimeNs_;
            if (dtNs < 0 || dtNs > kMaxSwipeDurationNs) {
                // Re-anchor gesture window so a slow drag followed by a quick flick still works.
                touchStartX_ = x;
                touchStartY_ = y;
                touchStartTimeNs_ = eventTimeNs;
                return;
            }

            const float thresholdPx = (kDefaultSwipeThresholdDp / swipeSensitivity_) * densityScale_;
            const float dx = x - touchStartX_;
            if (std::fabs(dx) > thresholdPx) {
                outActions.laneDelta += (dx < 0.0f) ? -1 : +1;
                swipeTriggered_ = true;
            }
        } else if (scheme_ == ControlScheme::DirectDrag) {
            float barX0 = 0.0f;
            float barX1 = 0.0f;
            float dragTopY = 0.0f;
            computeDirectDragBarBounds(
                viewportWidth_, viewportHeight_, densityScale_, barX0, barX1, dragTopY);
            if (directDragEngaged_ || y >= dragTopY) {
                directDragEngaged_ = true;
                const float hystPx = 3.0f * densityScale_;
                const int32_t lane =
                    mapDirectDragXToLane(x, barX0, barX1, lastDirectLane_, hystPx);
                lastDirectLane_ = lane;
                outActions.directLane = lane;
            }
        }
    }

    void handleTouchUp(int32_t pointerId, bool isLastPointerUp = false) noexcept {
        if (isLastPointerUp || (hasActiveTouch_ && pointerId == activePointerId_)) {
            resetTouchState();
        }
    }

    void handleTouchCancel() noexcept {
        resetTouchState();
    }

    /// Processes gamepad Left Stick X and Hat X axes with Schmitt-trigger deadzone edge triggering.
    void handleJoystickAxes(float axisX, float hatX, InputActions& outActions) noexcept {
        const float combinedX = (std::fabs(hatX) > std::fabs(axisX)) ? hatX : axisX;
        if (prevStickDir_ == 0) {
            if (combinedX < -kJoystickTriggerThreshold) {
                prevStickDir_ = -1;
                outActions.laneDelta -= 1;
            } else if (combinedX > kJoystickTriggerThreshold) {
                prevStickDir_ = +1;
                outActions.laneDelta += 1;
            }
        } else if (prevStickDir_ < 0) {
            if (combinedX > kJoystickTriggerThreshold) {
                prevStickDir_ = +1;
                outActions.laneDelta += 1;
            } else if (combinedX >= -kJoystickReleaseThreshold) {
                prevStickDir_ = 0;
            }
        } else {
            if (combinedX < -kJoystickTriggerThreshold) {
                prevStickDir_ = -1;
                outActions.laneDelta -= 1;
            } else if (combinedX <= kJoystickReleaseThreshold) {
                prevStickDir_ = 0;
            }
        }
    }

    void resetTouchState() noexcept {
        hasActiveTouch_ = false;
        touchCapturedByUi_ = false;
        swipeTriggered_ = false;
        directDragEngaged_ = false;
        lastDirectLane_ = -1;
        activePointerId_ = -1;
    }

    /// Full reset of touch, ImGui pointer, and joystick edge state (e.g., pause or focus loss).
    void reset() noexcept {
        resetTouchState();
        imGuiPointerId_ = -1;
        prevStickDir_ = 0;
    }

    bool hasActiveTouch() const noexcept { return hasActiveTouch_; }
    bool isTouchCapturedByUi() const noexcept { return touchCapturedByUi_; }
    int32_t activePointerId() const noexcept { return activePointerId_; }
    int32_t prevStickDir() const noexcept { return prevStickDir_; }

private:
    ControlScheme scheme_ = ControlScheme::Swipe;
    int32_t viewportWidth_ = 1280;
    int32_t viewportHeight_ = 720;
    float densityScale_ = 2.0f;
    float swipeSensitivity_ = 1.0f;

    // Active primary touch gesture tracking
    bool hasActiveTouch_ = false;
    bool touchCapturedByUi_ = false;
    bool swipeTriggered_ = false;
    bool directDragEngaged_ = false;
    int32_t lastDirectLane_ = -1;
    int32_t activePointerId_ = -1;
    int32_t imGuiPointerId_ = -1;
    float touchStartX_ = 0.0f;
    float touchStartY_ = 0.0f;
    int64_t touchStartTimeNs_ = 0;

    // Gamepad analog stick deadzone edge trigger
    int32_t prevStickDir_ = 0;
    bool axesEnabled_ = false;
};

}  // namespace neon
