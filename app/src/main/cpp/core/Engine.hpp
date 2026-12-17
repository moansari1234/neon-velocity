#pragma once

#include "audio/AudioDecoder.hpp"
#include "audio/AudioEngine.hpp"
#include "audio/BeatMap.hpp"
#include "audio/FFTProcessor.hpp"
#include "audio/LiveBeatPredictor.hpp"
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
#include "progression/ProgressionSystem.hpp"
#include "progression/SaveManager.hpp"
#include "render/Camera.hpp"
#include "render/ParticleSystem.hpp"
#include "render/Renderer.hpp"
#include "ui/UIManager.hpp"
#include "ui/screens/IScreen.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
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
    void pauseActiveRaceForInterruption(bool pauseMenuAudioToo) noexcept;
    void syncForegroundAudioState() noexcept;
    bool ensureAudioFocusForOboe() noexcept;
    void saveProfileIfInitialized() noexcept;
    void requestTrackAndMode(int32_t index, RaceModeId mode, bool startRaceOnReady = false) noexcept;
    void requestLocalTrackAndMode(const std::string& filePath,
                                  const std::string& displayName,
                                  const std::string& knownHash,
                                  RaceModeId mode,
                                  bool startRaceOnReady = false);
    void startYouTubeLiveRace(RaceModeId mode) noexcept;
    void pollBridgeEvents();
    void audioWorkerLoop();
    void updateLiveSpectrum(float dtSec) noexcept;
    void restartCurrentRace(bool resetAudioClock) noexcept;
    void enterMenuCruise() noexcept;
    void applySettingsFromProfile() noexcept;
    void syncLoadoutFromProfile() noexcept;
    void syncCustomVehicleColorsToRenderer() noexcept;
    void handleScreenActions(const SynthTrackDescriptor& currDesc) noexcept;
    void finalizeCompletedOrFailedRace() noexcept;
    SectionType sampleSectionAt(double timeSec) noexcept;
    float sampleBeatMapEnergyAt(double timeSec) const noexcept;

    LiveBeatPredictor liveBeatPredictor_;
    AndroidBridge bridge_;
    Clock clock_;
    InputManager input_;
    VehicleController vehicle_;
    TrackGenerator trackGen_;
    RaceSession raceSession_;
    RaceSession menuIdleSession_;
    Camera camera_;
    ParticleSystem particles_;
    Renderer renderer_;
    UIManager uiManager_;

    ProgressionSystem progression_;
    SaveManager saveManager_;
    PlayerProfile profile_{};
    ScreenContext screenCtx_{};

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
    std::string activeTrackHash_ = "neon_horizon";
    std::string activeLocalPath_;
    bool activeTrackIsBuiltIn_ = true;
    bool activeRaceRecorded_ = false;
    bool isYoutubeRace_ = false;
    bool youtubePlaybackStarted_ = false;
    bool youtubeDucked_ = false;
    int32_t youtubeState_ = -2;
    double youtubeSyncTimeSec_ = 0.0;
    double youtubeDurationSec_ = 0.0;
    double youtubeFallbackClockSec_ = 0.0;
    std::string youtubeVideoTitle_;
    std::size_t sectionCursor_ = 0;
    float trailEmitAccumSec_ = 0.0f;
    double postTrackTimerSec_ = 0.0;

    std::mutex pendingMapMutex_;
    BeatMap pendingBeatMap_;
    RaceModeId pendingBeatMapMode_ = RaceModeId::Standard;
    bool pendingStartRaceOnLoad_ = false;
    bool pendingIsBuiltIn_ = true;
    bool pendingLoadFailed_ = false;
    std::string pendingLocalPath_;
    std::string pendingLocalError_;
    std::atomic<bool> hasPendingBeatMap_{false};

    std::array<float, FFTConstants::kWindowSize> liveFftWindow_{};
    std::array<float, 512> livePopScratch_{};
    std::array<BeatEvent, 32> liveBeatScratch_{};
    std::array<ObstacleEvent, 32> liveObsScratch_{};
    SpectrumFrame liveSpectrum_{};
    float liveBassPulse_ = 0.0f;
    float liveSmoothEnergy_ = 0.20f;

    enum class WorkerRequestKind : uint8_t {
        None = 0,
        BuiltIn,
        LocalFile
    };

    std::mutex workerMutex_;
    std::condition_variable workerCv_;
    std::thread audioWorkerThread_;
    bool workerStop_ = false;
    bool hasPendingTrackRequest_ = false;
    WorkerRequestKind requestedKind_ = WorkerRequestKind::None;
    int32_t requestedTrackIdx_ = 0;
    RaceModeId requestedRaceMode_ = RaceModeId::Standard;
    bool requestedStartRaceOnReady_ = false;
    std::string requestedLocalPath_;
    std::string requestedLocalDisplayName_;
    std::string requestedLocalHash_;

    std::atomic<int32_t> activeTrackIdx_{0};
    std::atomic<int32_t> cachedBuiltInCount_{0};
    std::atomic<bool> preCacheDone_{false};
    std::atomic<bool> allowAudioAutoPlay_{false};
    std::atomic<bool> trackLoading_{true};
    std::atomic<bool> userPaused_{false};
    std::atomic<float> activeTrackBpm_{108.0f};
    std::atomic<std::size_t> activeBeatCount_{0};
    std::atomic<std::size_t> activeObstacleCount_{0};

    bool hasWindow_ = false;
    bool hasFocus_ = false;
    bool isResumed_ = false;
    bool hasAudioFocus_ = false;
    bool pausedByAudioInterruption_ = false;
    bool running_ = true;

    double accumulatorSec_ = 0.0;
    double fpsWindowStartSec_ = 0.0;
    uint32_t fpsFrameCount_ = 0;
    FrameTimingStats timingStats_{};
};

}  // namespace neon
