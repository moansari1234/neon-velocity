#pragma once

#include <cstdint>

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

/// Graphics quality preset controlling bloom/MSAA/particle caps in later phases.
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

}  // namespace neon
