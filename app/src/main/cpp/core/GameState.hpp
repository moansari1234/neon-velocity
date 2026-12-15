#pragma once

#include <cstdint>
#include <string>

namespace neon {

/// High-level screen/state identifier matching the 9-screen UI architecture.
enum class ScreenId : uint8_t {
    Title = 0,
    MainMenu,
    MusicHub,
    Garage,
    MapMode,
    Settings,
    Playing,
    Paused,
    Results
};

/// Selectable touch control scheme for 3-lane switching.
enum class ControlScheme : uint8_t {
    Swipe = 0,
    SplitTap,
    DirectDrag
};

/// Graphics quality preset controlling bloom, MSAA, and particle density.
enum class GraphicsTier : uint8_t {
    Low = 0,
    Medium,
    High
};

/// Per-frame timing snapshot displayed in the debug/HUD FPS overlay.
struct FrameTimingStats {
    float fps = 0.0f;
    float frameTimeMs = 0.0f;
    float simTimeMs = 0.0f;
    float renderTimeMs = 0.0f;
};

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

/// Metadata for a recently imported local audio track persisted in PlayerProfile.
struct RecentLocalTrack {
    std::string filePath;
    std::string displayName;
    std::string idHash;
    float bpm = 120.0f;
    double durationSec = 0.0;
};

}  // namespace neon
