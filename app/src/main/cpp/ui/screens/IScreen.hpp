#pragma once

#include "audio/FFTProcessor.hpp"
#include "core/GameState.hpp"
#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "gameplay/RaceSession.hpp"
#include "progression/ProgressionSystem.hpp"
#include "progression/SaveManager.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace neon {

/// Shared context passed between Engine, UIManager, and all 9 UI screens in Phase 5.
struct ScreenContext {
    static constexpr std::size_t kMaxInteractiveRects = 16;

    // Viewport & Frame Timing
    ScreenId activeScreen = ScreenId::Title;
    float viewportWidth = 1280.0f;
    float viewportHeight = 720.0f;
    float densityScale = 2.0f;
    float dtSec = 1.0f / 60.0f;
    float elapsedTimeSec = 0.0f;
    FrameTimingStats timingStats{};

    // Persistent Profile & Progression Evaluator (non-owning)
    PlayerProfile* profile = nullptr;
    const ProgressionSystem* progression = nullptr;

    // Title Screen Async Initialization State
    float initProgress01 = 0.0f;
    const char* initStatusText = "Synthesizing Synthwave Audio...";
    bool initComplete = false;

    // Active / Selected Track & Live Spectrum
    int32_t selectedBuiltInTrackIdx = 0;
    bool isBuiltInTrackSelected = true;
    std::string selectedTrackHash = "neon_horizon";
    std::string selectedTrackTitle = "Neon Horizon";
    std::string selectedTrackSubtitle = "108 BPM  |  A Minor";
    float activeTrackBpm = 108.0f;
    double trackPlaybackSec = 0.0;
    double trackDurationSec = 135.0;
    bool audioPlaying = false;
    bool trackLoading = false;
    const SpectrumFrame* liveSpectrum = nullptr;
    float liveBassPulse = 0.0f;

    // YouTube / Device Audio Integration Status (Phase 5 UI + Phase 6 Bridge)
    bool youtubeModeActive = false;
    bool youtubePipActive = false;
    bool audioCaptureActive = false;
    bool youtubeTapBpmFallback = false;
    float manualTapBpm = 120.0f;
    int32_t youtubePlayerState = -2;
    std::string youtubeVideoTitle;
    std::string audioCaptureStatusReason = "Tap-BPM Sync Fallback";
    std::string localAudioStatusText;

    // Preview Loadout & Garage Turntable Orbit
    RaceModeId selectedRaceMode = RaceModeId::Standard;
    VehicleId previewVehicleId = VehicleId::Vector84;
    MapId previewMapId = MapId::OutrunSunset;
    PaletteId previewPaletteId = PaletteId::OutrunClassic;
    float garageOrbitYawRad = 0.65f;
    float garageOrbitPitchDeg = 10.0f;

    // Live Gameplay Snapshot (for HudScreen)
    const RaceScoreState* raceScore = nullptr;
    int32_t currentPlayerLane = 1;

    // Post-Race Summary Snapshot (for ResultsScreen)
    RunSummaryInput lastRunInput{};
    RewardBreakdown lastReward{};
    bool lastRunIsNewBest = false;
    bool lastRunWasDnf = false;

    // Screen Navigation Requests
    ScreenId requestedNextScreen = ScreenId::Title;
    bool hasNavigationRequest = false;
    ScreenId settingsReturnScreen = ScreenId::MainMenu;

    // One-Frame Action Flags (cleared by Engine each frame prior to rendering UI)
    bool saveProfileRequested = false;
    bool resetProfileRequested = false;
    bool applySettingsRequested = false;
    bool previewLoadoutChanged = false;
    bool startRaceRequested = false;
    bool restartRaceRequested = false;
    bool pauseRaceRequested = false;
    bool resumeRaceAfterCountdownRequested = false;
    bool quitToMenuRequested = false;
    bool previewBuiltInTrackRequested = false;
    int32_t previewBuiltInTrackIdx = -1;
    bool selectLocalTrackRequested = false;
    int32_t selectedLocalTrackIdx = -1;
    bool browseLocalMusicRequested = false;
    bool openYouTubeRequested = false;
    bool requestAudioCaptureRequested = false;
    bool stopAudioCaptureRequested = false;
    bool triggerMetronomeClickRequested = false;
    bool triggerTapBpmBeatRequested = false;
    std::string requestedYouTubeUrl;

    // Zero-Allocation Interactive Region Registry (for touch-to-gameplay pass-through)
    std::array<UiRect, kMaxInteractiveRects> interactiveRects{};
    std::size_t interactiveRectCount = 0;

    void requestScreen(ScreenId next) noexcept {
        requestedNextScreen = next;
        hasNavigationRequest = true;
    }

    void clearInteractiveRects() noexcept {
        for (auto& r : interactiveRects) {
            r.active = false;
        }
        interactiveRectCount = 0;
    }

    void addInteractiveRect(float x0, float y0, float x1, float y1) noexcept {
        if (interactiveRectCount >= kMaxInteractiveRects) {
            return;
        }
        interactiveRects[interactiveRectCount++] = UiRect{
            .x0 = x0,
            .y0 = y0,
            .x1 = x1,
            .y1 = y1,
            .active = true,
        };
    }

    void clearFrameActions() noexcept {
        hasNavigationRequest = false;
        saveProfileRequested = false;
        resetProfileRequested = false;
        applySettingsRequested = false;
        previewLoadoutChanged = false;
        startRaceRequested = false;
        restartRaceRequested = false;
        pauseRaceRequested = false;
        resumeRaceAfterCountdownRequested = false;
        quitToMenuRequested = false;
        previewBuiltInTrackRequested = false;
        previewBuiltInTrackIdx = -1;
        selectLocalTrackRequested = false;
        selectedLocalTrackIdx = -1;
        browseLocalMusicRequested = false;
        openYouTubeRequested = false;
        requestAudioCaptureRequested = false;
        stopAudioCaptureRequested = false;
        triggerMetronomeClickRequested = false;
        triggerTapBpmBeatRequested = false;
        requestedYouTubeUrl.clear();
    }
};

/// Base interface implemented by each of the 9 UI screens in Phase 5.
class IScreen {
public:
    virtual ~IScreen() = default;

    virtual ScreenId id() const noexcept = 0;
    virtual void onEnter(ScreenContext& ctx) noexcept = 0;
    virtual void onExit(ScreenContext& ctx) noexcept = 0;
    virtual void render(ScreenContext& ctx) = 0;
};

}  // namespace neon
