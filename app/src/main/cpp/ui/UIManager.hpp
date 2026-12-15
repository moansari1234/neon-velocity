#pragma once

#include "audio/FFTProcessor.hpp"
#include "audio/SynthTrackGenerator.hpp"
#include "core/GameState.hpp"
#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "gameplay/RaceSession.hpp"
#include "ui/screens/GarageScreen.hpp"
#include "ui/screens/HudScreen.hpp"
#include "ui/screens/IScreen.hpp"
#include "ui/screens/MainMenuScreen.hpp"
#include "ui/screens/MapModeScreen.hpp"
#include "ui/screens/MusicHubScreen.hpp"
#include "ui/screens/PauseScreen.hpp"
#include "ui/screens/ResultsScreen.hpp"
#include "ui/screens/SettingsScreen.hpp"
#include "ui/screens/TitleScreen.hpp"

#include <imgui.h>

#include <array>
#include <cstdint>

namespace neon {

class InputManager;
class VehicleController;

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

/// Dear ImGui synthwave overlay & 9-screen router (OpenGL ES 3.0 backend).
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
    void renderScreen(ScreenContext& ctx) noexcept;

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

    TitleScreen& titleScreen() noexcept { return titleScreen_; }
    const TitleScreen& titleScreen() const noexcept { return titleScreen_; }
    MusicHubScreen& musicHubScreen() noexcept { return musicHubScreen_; }
    const MusicHubScreen& musicHubScreen() const noexcept { return musicHubScreen_; }
    GarageScreen& garageScreen() noexcept { return garageScreen_; }
    const GarageScreen& garageScreen() const noexcept { return garageScreen_; }
    HudScreen& hudScreen() noexcept { return hudScreen_; }
    const HudScreen& hudScreen() const noexcept { return hudScreen_; }
    PauseScreen& pauseScreen() noexcept { return pauseScreen_; }
    const PauseScreen& pauseScreen() const noexcept { return pauseScreen_; }

    // -----------------------------------------------------------------------
    // Shared Synthwave Theme & Touch Layout Helpers (used by all 9 screens)
    // -----------------------------------------------------------------------
    static float uiScale(const ScreenContext& ctx) noexcept;
    static float dp(const ScreenContext& ctx, float dpVal) noexcept;
    static float touchMinHeight(const ScreenContext& ctx) noexcept;  // >= 48dp
    static void recordWindowInteractive(ScreenContext& ctx) noexcept;
    static void drawChamferedRect(ImDrawList* draw,
                                  const ImVec2& p0,
                                  const ImVec2& p1,
                                  float chamfer,
                                  ImU32 fillCol,
                                  ImU32 borderCol,
                                  float thickness = 1.5f) noexcept;
    static bool beginNeonPanel(const char* windowId,
                               const ImVec2& pos,
                               const ImVec2& size,
                               const ImVec2& pivot,
                               int windowFlags,
                               ScreenContext& ctx,
                               bool interactive = true,
                               ImU32 borderCol = IM_COL32(0, 240, 255, 210)) noexcept;
    static void endNeonPanel() noexcept;
    static void drawNeonHeading(const char* text,
                                const ImVec4& color = ImVec4(0.0f, 0.941f, 1.0f, 1.0f)) noexcept;
    static bool neonButton(const char* label,
                           const ImVec2& size,
                           bool primary = false,
                           bool enabled = true) noexcept;
    static void drawNeonProgressBar(float fraction01,
                                    const ImVec2& size,
                                    ImU32 colLeft,
                                    ImU32 colRight,
                                    const char* overlayText = nullptr) noexcept;
    static void drawBackHeader(ScreenContext& ctx,
                               const char* title,
                               ScreenId backTarget) noexcept;

private:
    void applySynthwaveTheme(float densityScale) noexcept;
    void recordCurrentWindowRect(std::size_t slot) noexcept;
    IScreen* screenForId(ScreenId id) noexcept;

    bool initialized_ = false;
    int32_t widthPx_ = 1280;
    int32_t heightPx_ = 720;
    float densityScale_ = 2.0f;
    std::array<UiRect, ScreenContext::kMaxInteractiveRects> interactiveRects_{};

    ScreenId activeScreenId_ = ScreenId::Title;
    bool hasEnteredInitialScreen_ = false;

    TitleScreen titleScreen_{};
    MainMenuScreen mainMenuScreen_{};
    MusicHubScreen musicHubScreen_{};
    GarageScreen garageScreen_{};
    MapModeScreen mapModeScreen_{};
    SettingsScreen settingsScreen_{};
    HudScreen hudScreen_{};
    PauseScreen pauseScreen_{};
    ResultsScreen resultsScreen_{};
};

}  // namespace neon
