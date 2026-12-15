#pragma once

#include "ui/screens/IScreen.hpp"

#include <cstdint>

namespace neon {

/// Phase 5 Minimalist In-Game HUD (score, beat-pulsed combo multiplier, progress,
/// mode-aware shield bar, PiP-aware Pause button, DirectDrag lane guide, Tap-BPM).
/// Zero heap allocations allowed inside render().
class HudScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Playing; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    void setYouTubePipActive(bool active) noexcept { youtubePipActive_ = active; }
    bool isYouTubePipActive() const noexcept { return youtubePipActive_; }

private:
    bool youtubePipActive_ = false;
    uint32_t prevCombo_ = 0;
    float comboPulseTimerSec_ = 0.0f;
    bool wasOverdrive_ = false;
    float overdriveBannerTimerSec_ = 0.0f;
    float tapBpmFlashSec_ = 0.0f;
};

}  // namespace neon
