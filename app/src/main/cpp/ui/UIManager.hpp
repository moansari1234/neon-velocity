#pragma once

#include "audio/FFTProcessor.hpp"
#include "audio/SynthTrackGenerator.hpp"
#include "core/GameState.hpp"
#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "gameplay/RaceSession.hpp"

#include <array>
#include <cstdint>

namespace neon {

class InputManager;
class VehicleController;

/// Screen-space rectangle used for fast zero-alloc UI touch hit-testing.
struct UiRect {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    bool active = false;

    bool contains(float x, float y) const noexcept {
        return active && x >= x0 && x <= x1 && y >= y0 && y <= y1;
    }
};

/// Read-only Phase 2 audio telemetry snapshot rendered in the compact debug strip.
struct AudioOverlayState {
    const char* trackTitle = "Loading...";
    const char* musicalKey = "";
    float detectedBpm = 108.0f;
    double playbackTimeSec = 0.0;
    double durationSec = 0.0;
    std::size_t beatCount = 0;
    std::size_t obstacleCount = 0;
    bool isPlaying = false;
    bool isLoading = true;
    const SpectrumFrame* spectrum = nullptr;
};

/// One-frame UI actions emitted by the Phase 2 audio overlay.
struct AudioOverlayActions {
    int32_t trackStepDelta = 0;  // -1 prev, +1 next
    bool togglePlayPause = false;
    bool seekRequested = false;
    double seekTargetSec = 0.0;
    bool triggerOrbSfx = false;
    bool triggerCrashSfx = false;
};

/// Live Phase 3 gameplay HUD state.
struct RaceHudState {
    const RaceScoreState* score = nullptr;
    RaceModeId mode = RaceModeId::Standard;
    const char* trackTitle = "";
    bool isLoading = true;
};

/// One-frame actions emitted by Phase 3 Race HUD.
struct RaceHudActions {
    bool modeChangeRequested = false;
    RaceModeId requestedMode = RaceModeId::Standard;
    bool restartRequested = false;
    bool nextTrackRequested = false;
};

/// Live Phase 4 Vehicle / Map / Palette roster selector state.
struct RosterOverlayState {
    VehicleId vehicleId = VehicleId::Vector84;
    MapId mapId = MapId::OutrunSunset;
    PaletteId paletteId = PaletteId::OutrunClassic;
};

/// One-frame actions emitted by Phase 4 Roster switcher.
struct RosterOverlayActions {
    int32_t vehicleDelta = 0;
    int32_t mapDelta = 0;
    int32_t paletteDelta = 0;
};

/// Dear ImGui synthwave overlay & screen router (OpenGL ES 3.0 backend).
class UIManager {
public:
    UIManager() noexcept = default;
    ~UIManager();

    UIManager(const UIManager&) = delete;
    UIManager& operator=(const UIManager&) = delete;

    bool init(int32_t widthPx, int32_t heightPx, float densityScale);
    void setViewport(int32_t widthPx, int32_t heightPx, float densityScale) noexcept;
    void shutdown() noexcept;

    void feedTouchEvent(float x, float y, bool down) noexcept;
    bool isPointInsideUi(float x, float y) const noexcept;

    void beginFrame(float dtSec) noexcept;
    void renderPhase1Overlay(const FrameTimingStats& stats,
                             VehicleController& vehicle,
                             InputManager& input,
                             const char* vehicleName = "VECTOR-84") noexcept;
    void renderPhase2AudioOverlay(const AudioOverlayState& audioState,
                                  AudioOverlayActions& outActions) noexcept;
    void renderPhase3RaceHud(const RaceHudState& hudState,
                             RaceHudActions& outActions) noexcept;
    void renderPhase4RosterOverlay(const RosterOverlayState& rosterState,
                                   RosterOverlayActions& outActions) noexcept;
    void endFrame() noexcept;

    bool isInitialized() const noexcept { return initialized_; }

private:
    void applySynthwaveTheme(float densityScale) noexcept;
    void recordCurrentWindowRect(std::size_t slot) noexcept;

    bool initialized_ = false;
    int32_t widthPx_ = 1280;
    int32_t heightPx_ = 720;
    float densityScale_ = 2.0f;
    std::array<UiRect, 6> interactiveRects_{};
};

}  // namespace neon
