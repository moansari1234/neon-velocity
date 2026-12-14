#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 Minimalist In-Game HUD (score, combo multiplier, progress, shield, pause).
class HudScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Playing; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    virtual void setYouTubePipActive(bool active) noexcept = 0;
};

}  // namespace neon
