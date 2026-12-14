#include "core/InputManager.hpp"

#include "ui/UIManager.hpp"

#include <android/input.h>
#include <android/keycodes.h>
#include <game-activity/GameActivityEvents.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <algorithm>
#include <cmath>

namespace neon {

namespace {
constexpr float kJoystickThreshold = 0.55f;
}  // namespace

void InputManager::setViewport(int32_t widthPx, int32_t heightPx, float densityScale) noexcept {
    viewportWidth_ = std::max(1, widthPx);
    viewportHeight_ = std::max(1, heightPx);
    densityScale_ = std::max(0.75f, densityScale);
}

void InputManager::setSwipeSensitivity(float multiplier) noexcept {
    swipeSensitivity_ = std::clamp(multiplier, 0.5f, 2.0f);
}

InputActions InputManager::poll(android_app* app, UIManager* uiManager) noexcept {
    InputActions actions;
    if (!app) {
        return actions;
    }

    android_input_buffer* inputBuffer = android_app_swap_input_buffers(app);
    if (!inputBuffer) {
        return actions;
    }

    if (inputBuffer->motionEventsCount > 0) {
        for (uint64_t i = 0; i < inputBuffer->motionEventsCount; ++i) {
            const GameActivityMotionEvent& ev = inputBuffer->motionEvents[i];
            const int32_t action = ev.action & AMOTION_EVENT_ACTION_MASK;
            const int32_t pointerIndex =
                (ev.action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;

            // Handle gamepad left stick / D-pad hat axis if source is joystick
            if ((ev.source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK &&
                ev.pointerCount > 0) {
                const float axisX =
                    GameActivityPointerAxes_getAxisValue(&ev.pointers[0], AMOTION_EVENT_AXIS_X);
                const float hatX =
                    GameActivityPointerAxes_getAxisValue(&ev.pointers[0], AMOTION_EVENT_AXIS_HAT_X);
                const float combinedX = (std::fabs(hatX) > std::fabs(axisX)) ? hatX : axisX;
                int32_t stickDir = 0;
                if (combinedX < -kJoystickThreshold) {
                    stickDir = -1;
                } else if (combinedX > kJoystickThreshold) {
                    stickDir = +1;
                }
                if (stickDir != 0 && stickDir != prevStickDir_) {
                    actions.laneDelta += stickDir;
                }
                prevStickDir_ = stickDir;
                continue;
            }

            if (ev.pointerCount <= 0) {
                continue;
            }

            const int32_t idx =
                std::clamp(pointerIndex, 0, static_cast<int32_t>(ev.pointerCount) - 1);

            if (action == AMOTION_EVENT_ACTION_DOWN ||
                action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                const auto& ptr = ev.pointers[idx];
                const float x = GameActivityPointerAxes_getX(&ptr);
                const float y = GameActivityPointerAxes_getY(&ptr);
                if (uiManager) {
                    uiManager->feedTouchEvent(x, y, true);
                }
                if (action == AMOTION_EVENT_ACTION_DOWN) {
                    handleTouchDown(ptr.id, x, y, ev.eventTime, uiManager, actions);
                }
            } else if (action == AMOTION_EVENT_ACTION_MOVE) {
                for (uint32_t p = 0; p < ev.pointerCount; ++p) {
                    const auto& ptr = ev.pointers[p];
                    const float x = GameActivityPointerAxes_getX(&ptr);
                    const float y = GameActivityPointerAxes_getY(&ptr);
                    if (ptr.id == activePointerId_ || p == 0) {
                        if (uiManager) {
                            uiManager->feedTouchEvent(x, y, true);
                        }
                        handleTouchMove(ptr.id, x, y, ev.eventTime, actions);
                    }
                }
            } else if (action == AMOTION_EVENT_ACTION_UP ||
                       action == AMOTION_EVENT_ACTION_POINTER_UP ||
                       action == AMOTION_EVENT_ACTION_CANCEL) {
                const auto& ptr = ev.pointers[idx];
                const float x = GameActivityPointerAxes_getX(&ptr);
                const float y = GameActivityPointerAxes_getY(&ptr);
                if (ptr.id == activePointerId_ || ev.pointerCount == 1) {
                    if (uiManager) {
                        uiManager->feedTouchEvent(x, y, false);
                    }
                    handleTouchUp(ptr.id, x, y, actions);
                }
            }
        }
        android_app_clear_motion_events(inputBuffer);
    }

    if (inputBuffer->keyEventsCount > 0) {
        for (uint64_t i = 0; i < inputBuffer->keyEventsCount; ++i) {
            const GameActivityKeyEvent& key = inputBuffer->keyEvents[i];
            if (key.action == AKEY_EVENT_ACTION_DOWN && key.repeatCount == 0) {
                switch (key.keyCode) {
                    case AKEYCODE_A:
                    case AKEYCODE_DPAD_LEFT:
                        actions.laneDelta -= 1;
                        break;
                    case AKEYCODE_D:
                    case AKEYCODE_DPAD_RIGHT:
                        actions.laneDelta += 1;
                        break;
                    case AKEYCODE_R:
                        actions.resetPressed = true;
                        break;
                    case AKEYCODE_ESCAPE:
                    case AKEYCODE_BACK:
                        actions.pausePressed = true;
                        break;
                    default:
                        break;
                }
            }
        }
        android_app_clear_key_events(inputBuffer);
    }

    actions.laneDelta = std::clamp(actions.laneDelta, -1, 1);
    return actions;
}

void InputManager::handleTouchDown(int32_t pointerId,
                                   float x,
                                   float y,
                                   int64_t eventTimeNs,
                                   const UIManager* uiManager,
                                   InputActions& outActions) noexcept {
    hasActiveTouch_ = true;
    activePointerId_ = pointerId;
    touchStartX_ = x;
    touchStartY_ = y;
    touchStartTimeNs_ = eventTimeNs;
    swipeTriggered_ = false;
    touchCapturedByUi_ = (uiManager != nullptr) && uiManager->isPointInsideUi(x, y);

    if (touchCapturedByUi_) {
        return;
    }

    outActions.tapAnywherePressed = true;

    if (scheme_ == ControlScheme::SplitTap) {
        const float midX = static_cast<float>(viewportWidth_) * 0.5f;
        outActions.laneDelta += (x < midX) ? -1 : +1;
    } else if (scheme_ == ControlScheme::DirectDrag) {
        const float dragTopY = static_cast<float>(viewportHeight_) * 0.70f;
        if (y >= dragTopY) {
            const float normX = std::clamp(x / static_cast<float>(viewportWidth_), 0.0f, 0.9999f);
            outActions.directLane = static_cast<int32_t>(normX * 3.0f);
        }
    }
}

void InputManager::handleTouchMove(int32_t pointerId,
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
        if (dtNs > kMaxSwipeDurationNs) {
            // Re-anchor gesture window so a slow drag followed by a quick flick still works.
            touchStartX_ = x;
            touchStartY_ = y;
            touchStartTimeNs_ = eventTimeNs;
            return;
        }

        const float thresholdPx = (kDefaultSwipeThresholdDp / swipeSensitivity_) * densityScale_;
        const float dx = x - touchStartX_;
        if (std::fabs(dx) >= thresholdPx) {
            outActions.laneDelta += (dx < 0.0f) ? -1 : +1;
            swipeTriggered_ = true;
        }
    } else if (scheme_ == ControlScheme::DirectDrag) {
        const float dragTopY = static_cast<float>(viewportHeight_) * 0.65f;
        if (y >= dragTopY) {
            const float normX = std::clamp(x / static_cast<float>(viewportWidth_), 0.0f, 0.9999f);
            outActions.directLane = static_cast<int32_t>(normX * 3.0f);
        }
    }
}

void InputManager::handleTouchUp(int32_t pointerId,
                                 float /*x*/,
                                 float /*y*/,
                                 InputActions& /*outActions*/) noexcept {
    if (hasActiveTouch_ && pointerId == activePointerId_) {
        hasActiveTouch_ = false;
        touchCapturedByUi_ = false;
        swipeTriggered_ = false;
        activePointerId_ = -1;
    }
}

}  // namespace neon
