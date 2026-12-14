#pragma once

#include "core/GameState.hpp"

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

    InputManager() noexcept = default;

    void setViewport(int32_t widthPx, int32_t heightPx, float densityScale) noexcept;
    void setControlScheme(ControlScheme scheme) noexcept { scheme_ = scheme; }
    ControlScheme controlScheme() const noexcept { return scheme_; }

    void setSwipeSensitivity(float multiplier) noexcept;
    float swipeSensitivity() const noexcept { return swipeSensitivity_; }

    /// Polls GameActivity input buffers and returns consolidated InputActions for this frame.
    InputActions poll(android_app* app, UIManager* uiManager) noexcept;

private:
    void handleTouchDown(int32_t pointerId,
                         float x,
                         float y,
                         int64_t eventTimeNs,
                         const UIManager* uiManager,
                         InputActions& outActions) noexcept;
    void handleTouchMove(int32_t pointerId,
                         float x,
                         float y,
                         int64_t eventTimeNs,
                         InputActions& outActions) noexcept;
    void handleTouchUp(int32_t pointerId,
                       float x,
                       float y,
                       InputActions& outActions) noexcept;

    ControlScheme scheme_ = ControlScheme::Swipe;
    int32_t viewportWidth_ = 1280;
    int32_t viewportHeight_ = 720;
    float densityScale_ = 2.0f;
    float swipeSensitivity_ = 1.0f;

    // Active primary touch gesture tracking
    bool hasActiveTouch_ = false;
    bool touchCapturedByUi_ = false;
    bool swipeTriggered_ = false;
    int32_t activePointerId_ = -1;
    float touchStartX_ = 0.0f;
    float touchStartY_ = 0.0f;
    int64_t touchStartTimeNs_ = 0;

    // Gamepad analog stick deadzone edge trigger
    int32_t prevStickDir_ = 0;
};

}  // namespace neon
