#include "core/Engine.hpp"

#include "gameplay/RaceMode.hpp"

#include <android/configuration.h>
#include <android/log.h>
#include <android/native_window.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <algorithm>
#include <cmath>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonEngine";

void handleAppCmdThunk(android_app* app, int32_t cmd) {
    auto* engine = static_cast<Engine*>(app->userData);
    if (engine) {
        engine->onAppCmd(app, cmd);
    }
}

bool motionEventFilter(const GameActivityMotionEvent* event) {
    if (!event) {
        return false;
    }
    const int32_t source = event->source;
    return (source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN ||
           (source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK ||
           (source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD;
}
}  // namespace

Engine::~Engine() {
    uiManager_.shutdown();
    renderer_.shutdown();
    bridge_.shutdown();
}

void Engine::run(android_app* app) {
    if (!app) {
        return;
    }

    app->userData = this;
    app->onAppCmd = handleAppCmdThunk;
    android_app_set_motion_event_filter(app, motionEventFilter);

    bridge_.initialize(app->activity->vm,
                       app->activity->javaGameActivity,
                       app->activity->assetManager,
                       app->activity->internalDataPath);

    vehicle_.reset(1);
    camera_.reset();
    clock_.resetTick();
    fpsWindowStartSec_ = clock_.elapsedSec();

    while (running_) {
        int events = 0;
        android_poll_source* source = nullptr;
        const bool shouldAnimate = hasWindow_ && isResumed_;
        const int timeoutMs = shouldAnimate ? 0 : -1;

        while (ALooper_pollOnce(timeoutMs, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) {
                source->process(app, source);
            }
            if (app->destroyRequested != 0) {
                running_ = false;
                break;
            }
            // If we became active mid-poll, switch subsequent polls to non-blocking.
            if (hasWindow_ && isResumed_) {
                break;
            }
        }

        if (!running_) {
            break;
        }

        if (hasWindow_ && isResumed_ && renderer_.isReady()) {
            tickAndRender(app);
        }
    }

    uiManager_.shutdown();
    renderer_.shutdown();
    bridge_.shutdown();
}

void Engine::onAppCmd(android_app* app, int32_t cmd) {
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app->window != nullptr) {
                hasWindow_ = true;
                updateWindowMetrics(app);
                if (renderer_.init(app->window, bridge_.assetManager())) {
                    uiManager_.init(renderer_.width(), renderer_.height(),
                                    renderer_.densityScale());
                } else {
                    __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Renderer init failed");
                }
                clock_.resetTick();
            }
            break;

        case APP_CMD_TERM_WINDOW:
            hasWindow_ = false;
            uiManager_.shutdown();
            renderer_.shutdown();
            break;

        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONFIG_CHANGED:
            if (hasWindow_ && app->window != nullptr) {
                updateWindowMetrics(app);
                renderer_.resize(ANativeWindow_getWidth(app->window),
                                 ANativeWindow_getHeight(app->window));
                uiManager_.setViewport(renderer_.width(), renderer_.height(),
                                       renderer_.densityScale());
            }
            break;

        case APP_CMD_RESUME:
            isResumed_ = true;
            clock_.resetTick();
            accumulatorSec_ = 0.0;
            break;

        case APP_CMD_PAUSE:
            isResumed_ = false;
            break;

        case APP_CMD_GAINED_FOCUS:
            hasFocus_ = true;
            clock_.resetTick();
            break;

        case APP_CMD_LOST_FOCUS:
            hasFocus_ = false;
            break;

        case APP_CMD_DESTROY:
            running_ = false;
            break;

        default:
            break;
    }
}

void Engine::updateWindowMetrics(android_app* app) {
    if (!app || !app->window) {
        return;
    }
    const int32_t w = ANativeWindow_getWidth(app->window);
    const int32_t h = ANativeWindow_getHeight(app->window);
    float densityScale = 2.0f;
    if (app->config != nullptr) {
        const int32_t densityDpi = AConfiguration_getDensity(app->config);
        if (densityDpi > 0 && densityDpi != ACONFIGURATION_DENSITY_ANY &&
            densityDpi != ACONFIGURATION_DENSITY_NONE) {
            densityScale = static_cast<float>(densityDpi) / 160.0f;
        }
    }
    renderer_.setDensityScale(densityScale);
    input_.setViewport(w, h, densityScale);
}

void Engine::tickAndRender(android_app* app) {
    const double frameStartSec = clock_.elapsedSec();
    const double dtSec = clock_.tick();
    accumulatorSec_ = std::min(accumulatorSec_ + dtSec,
                               static_cast<double>(kFixedDt) * kMaxSubstepsPerFrame);

    // Poll GameActivity input buffers once per rendered frame
    const InputActions actions = input_.poll(app, &uiManager_);
    if (actions.resetPressed) {
        vehicle_.reset(1);
        camera_.reset();
    }
    bool laneChanged = false;
    if (actions.directLane >= 0) {
        laneChanged = vehicle_.setTargetLane(actions.directLane);
    } else if (actions.laneDelta != 0) {
        laneChanged = vehicle_.shiftLane(actions.laneDelta);
    }
    if (laneChanged) {
        bridge_.triggerHapticFeedback(48);
    }

    // Fixed-step 120 Hz physics simulation
    const double simStartSec = clock_.elapsedSec();
    const RaceModeConfig mode = getRaceModeConfig(RaceModeId::Standard);
    int32_t substeps = 0;
    while (accumulatorSec_ >= static_cast<double>(kFixedDt) && substeps < kMaxSubstepsPerFrame) {
        vehicle_.step(kFixedDt, mode.speedMultiplier, 0.20f, 0.0f);
        camera_.step(kFixedDt, vehicle_.positionX(), vehicle_.rollDeg(), 62.0f);
        accumulatorSec_ -= static_cast<double>(kFixedDt);
        ++substeps;
    }
    const float alpha = static_cast<float>(accumulatorSec_ / static_cast<double>(kFixedDt));
    const double simEndSec = clock_.elapsedSec();

    // Render curved glowing road + Vector-84 + ImGui FPS/control overlay
    const double renderStartSec = simEndSec;
    const float elapsedTimeSec = static_cast<float>(frameStartSec);

    renderer_.beginFrame();
    renderer_.renderScene(vehicle_, camera_, alpha, elapsedTimeSec);

    uiManager_.beginFrame(static_cast<float>(dtSec));
    uiManager_.renderPhase1Overlay(timingStats_, vehicle_, input_);
    uiManager_.endFrame();

    renderer_.endFrame();
    const double frameEndSec = clock_.elapsedSec();

    // Update FPS & frame timing stats every 0.25s (zero heap allocation)
    ++fpsFrameCount_;
    const double fpsElapsed = frameEndSec - fpsWindowStartSec_;
    if (fpsElapsed >= 0.25) {
        timingStats_.fps = static_cast<float>(static_cast<double>(fpsFrameCount_) / fpsElapsed);
        timingStats_.frameTimeMs = static_cast<float>((fpsElapsed / fpsFrameCount_) * 1000.0);
        timingStats_.simTimeMs = static_cast<float>((simEndSec - simStartSec) * 1000.0);
        timingStats_.renderTimeMs = static_cast<float>((frameEndSec - renderStartSec) * 1000.0);
        fpsFrameCount_ = 0;
        fpsWindowStartSec_ = frameEndSec;
    }
}

}  // namespace neon

extern "C" void android_main(struct android_app* state) {
    neon::Engine engine;
    engine.run(state);
}
