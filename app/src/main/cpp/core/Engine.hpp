#pragma once

#include "core/GameState.hpp"
#include "core/InputManager.hpp"
#include "core/Time.hpp"
#include "gameplay/VehicleController.hpp"
#include "jni/AndroidBridge.hpp"
#include "render/Camera.hpp"
#include "render/Renderer.hpp"
#include "ui/UIManager.hpp"

#include <cstdint>

struct android_app;

namespace neon {

/// Top-level native engine running fixed-step 120 Hz simulation and interpolated
/// OpenGL ES 3.0 rendering inside AGDK GameActivity's android_main loop.
class Engine {
public:
    static constexpr float kFixedDt = 1.0f / 120.0f;
    static constexpr int32_t kMaxSubstepsPerFrame = 4;

    Engine() noexcept = default;
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    /// Runs the blocking GameActivity event and render loop until destroyRequested.
    void run(android_app* app);

    /// Handles android_app lifecycle commands (surface init/term, focus, pause/resume).
    void onAppCmd(android_app* app, int32_t cmd);

private:
    void tickAndRender(android_app* app);
    void updateWindowMetrics(android_app* app);

    AndroidBridge bridge_;
    Clock clock_;
    InputManager input_;
    VehicleController vehicle_;
    Camera camera_;
    Renderer renderer_;
    UIManager uiManager_;

    bool hasWindow_ = false;
    bool hasFocus_ = false;
    bool isResumed_ = false;
    bool running_ = true;

    double accumulatorSec_ = 0.0;
    double fpsWindowStartSec_ = 0.0;
    uint32_t fpsFrameCount_ = 0;
    FrameTimingStats timingStats_{};
};

}  // namespace neon
