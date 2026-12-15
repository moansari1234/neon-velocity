#pragma once

#include "audio/AudioDecoder.hpp"
#include "audio/AudioEngine.hpp"
#include "audio/BeatMap.hpp"
#include "audio/FFTProcessor.hpp"
#include "audio/OfflineBeatAnalyzer.hpp"
#include "audio/SynthTrackGenerator.hpp"
#include "core/GameState.hpp"
#include "core/InputManager.hpp"
#include "core/Time.hpp"
#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "gameplay/RaceSession.hpp"
#include "gameplay/TrackGenerator.hpp"
#include "gameplay/VehicleController.hpp"
#include "jni/AndroidBridge.hpp"
#include "render/Camera.hpp"
#include "render/ParticleSystem.hpp"
#include "render/Renderer.hpp"
#include "ui/UIManager.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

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

    void startAudioWorker();
    void stopAudioWorker() noexcept;
    void requestTrackAndMode(int32_t index, RaceModeId mode) noexcept;
    void audioWorkerLoop();
    void updateLiveSpectrum(float dtSec) noexcept;
    void restartCurrentRace(bool resetAudioClock) noexcept;
    SectionType sampleSectionAt(double timeSec) noexcept;
    float sampleBeatMapEnergyAt(double timeSec) const noexcept;

    AndroidBridge bridge_;
    Clock clock_;
    InputManager input_;
    VehicleController vehicle_;
    TrackGenerator trackGen_;
    RaceSession raceSession_;
    Camera camera_;
    ParticleSystem particles_;
    Renderer renderer_;
    UIManager uiManager_;

    AudioEngine audioEngine_;
    AudioDecoder audioDecoder_;
    SynthTrackGenerator synthGen_;
    FFTProcessor fftProcessor_;
    OfflineBeatAnalyzer beatAnalyzer_;

    BeatMap activeBeatMap_;
    RaceModeId activeRaceMode_ = RaceModeId::Standard;
    VehicleId activeVehicleId_ = VehicleId::Vector84;
    MapId activeMapId_ = MapId::OutrunSunset;
    PaletteId activePaletteId_ = PaletteId::OutrunClassic;
    std::size_t sectionCursor_ = 0;
    float trailEmitAccumSec_ = 0.0f;
    double postTrackTimerSec_ = 0.0;

    std::mutex pendingMapMutex_;
    BeatMap pendingBeatMap_;
    RaceModeId pendingBeatMapMode_ = RaceModeId::Standard;
    std::atomic<bool> hasPendingBeatMap_{false};

    std::array<float, FFTConstants::kWindowSize> liveFftWindow_{};
    std::array<float, 512> livePopScratch_{};
    SpectrumFrame liveSpectrum_{};
    float liveBassPulse_ = 0.0f;
    float liveSmoothEnergy_ = 0.20f;

    std::mutex workerMutex_;
    std::condition_variable workerCv_;
    std::thread audioWorkerThread_;
    bool workerStop_ = false;
    bool hasPendingTrackRequest_ = false;
    int32_t requestedTrackIdx_ = 0;
    RaceModeId requestedRaceMode_ = RaceModeId::Standard;

    std::atomic<int32_t> activeTrackIdx_{0};
    std::atomic<bool> trackLoading_{true};
    std::atomic<bool> userPaused_{false};
    std::atomic<float> activeTrackBpm_{108.0f};
    std::atomic<std::size_t> activeBeatCount_{0};
    std::atomic<std::size_t> activeObstacleCount_{0};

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
