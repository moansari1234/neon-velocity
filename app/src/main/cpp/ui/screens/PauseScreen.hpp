#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 Pause Overlay (3-2-1 resume countdown, restart, calibration, quit).
class PauseScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Paused; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    virtual bool isCountingDown() const noexcept = 0;
};

}  // namespace neon
