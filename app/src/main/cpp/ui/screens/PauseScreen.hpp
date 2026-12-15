#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Phase 5 Pause Overlay: dimmed glass backdrop, 3-2-1 visual countdown resume,
/// quick +/-5ms latency calibration tweak, full settings link, restart, and quit.
class PauseScreen : public IScreen {
public:
    static constexpr float kDigitDurationSec = 0.80f;
    static constexpr float kCountdownTotalSec = kDigitDurationSec * 3.0f;  // 2.4s (3-2-1)

    ScreenId id() const noexcept override { return ScreenId::Paused; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    bool isCountingDown() const noexcept { return countingDown_; }

private:
    void renderPauseMenu(ScreenContext& ctx) noexcept;
    void renderCountdownOverlay(ScreenContext& ctx) noexcept;

    bool countingDown_ = false;
    float countdownRemainingSec_ = 0.0f;
};

}  // namespace neon
