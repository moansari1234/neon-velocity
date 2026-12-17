#include "core/InputManager.hpp"

#include "ui/UIManager.hpp"

#include <android/input.h>
#include <android/keycodes.h>
#include <game-activity/GameActivityEvents.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <algorithm>
#include <cmath>

namespace neon {

InputActions InputManager::poll(android_app* app, UIManager* uiManager) noexcept {
    InputActions actions;
    if (!app) {
        return actions;
    }

    if (!axesEnabled_) {
        // GameActivity enables only AXIS_X and AXIS_Y by default; enable HAT_X for gamepad D-pads.
        GameActivityPointerAxes_enableAxis(AMOTION_EVENT_AXIS_HAT_X);
        axesEnabled_ = true;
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

            const bool isTouchSource =
                (ev.source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN;
            const bool isJoystickOrGamepad =
                (ev.source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK ||
                ((ev.source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD && !isTouchSource);

            // Handle gamepad left stick / D-pad hat axis if source is joystick/gamepad
            if (isJoystickOrGamepad) {
                if (ev.pointerCount > 0) {
                    const float axisX = GameActivityPointerAxes_getAxisValue(
                        &ev.pointers[0], AMOTION_EVENT_AXIS_X);
                    const float hatX = GameActivityPointerAxes_getAxisValue(
                        &ev.pointers[0], AMOTION_EVENT_AXIS_HAT_X);
                    handleJoystickAxes(axisX, hatX, actions);
                }
                continue;
            }

            if (!isTouchSource || ev.pointerCount <= 0) {
                continue;
            }

            const int32_t idx =
                std::clamp(pointerIndex, 0, static_cast<int32_t>(ev.pointerCount) - 1);

            if (action == AMOTION_EVENT_ACTION_DOWN ||
                action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                const auto& ptr = ev.pointers[idx];
                const float x = GameActivityPointerAxes_getX(&ptr);
                const float y = GameActivityPointerAxes_getY(&ptr);
                const bool capturedByUi = (uiManager != nullptr) && uiManager->isPointInsideUi(x, y);

                if (uiManager && (imGuiPointerId_ == -1 || action == AMOTION_EVENT_ACTION_DOWN)) {
                    imGuiPointerId_ = ptr.id;
                    uiManager->feedTouchEvent(x, y, true);
                }

                if (action == AMOTION_EVENT_ACTION_DOWN) {
                    handleTouchDown(ptr.id, x, y, ev.eventTime, capturedByUi, actions);
                } else {
                    handleSecondaryTouchDown(ptr.id, x, y, ev.eventTime, capturedByUi, actions);
                }
            } else if (action == AMOTION_EVENT_ACTION_MOVE) {
                for (uint32_t p = 0; p < ev.pointerCount; ++p) {
                    const auto& ptr = ev.pointers[p];
                    const float x = GameActivityPointerAxes_getX(&ptr);
                    const float y = GameActivityPointerAxes_getY(&ptr);
                    if (uiManager && ptr.id == imGuiPointerId_) {
                        uiManager->feedTouchEvent(x, y, true);
                    }
                    if (hasActiveTouch_ && ptr.id == activePointerId_) {
                        handleTouchMove(ptr.id, x, y, ev.eventTime, actions);
                    }
                }
            } else if (action == AMOTION_EVENT_ACTION_CANCEL) {
                const auto& ptr = ev.pointers[idx];
                const float x = GameActivityPointerAxes_getX(&ptr);
                const float y = GameActivityPointerAxes_getY(&ptr);
                if (uiManager) {
                    uiManager->feedTouchEvent(x, y, false);
                }
                imGuiPointerId_ = -1;
                handleTouchCancel();
            } else if (action == AMOTION_EVENT_ACTION_UP ||
                       action == AMOTION_EVENT_ACTION_POINTER_UP) {
                const auto& ptr = ev.pointers[idx];
                const float x = GameActivityPointerAxes_getX(&ptr);
                const float y = GameActivityPointerAxes_getY(&ptr);
                const bool isLastUp = (action == AMOTION_EVENT_ACTION_UP);
                if (ptr.id == imGuiPointerId_ || isLastUp) {
                    if (uiManager) {
                        uiManager->feedTouchEvent(x, y, false);
                    }
                    imGuiPointerId_ = -1;
                }
                handleTouchUp(ptr.id, isLastUp);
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
                    case AKEYCODE_BUTTON_START:
                    case AKEYCODE_BUTTON_SELECT:
                    case AKEYCODE_MENU:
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

}  // namespace neon
