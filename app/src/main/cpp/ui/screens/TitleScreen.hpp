#pragma once

#include "ui/screens/IScreen.hpp"

#include <array>

namespace neon {

/// Phase 5 Title / Splash Screen ("TAP ANYWHERE TO DRIVE" + async track init progress bar).
class TitleScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Title; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    void setInitProgress(float progress01, const char* statusText) noexcept;

private:
    float initProgress01_ = 0.0f;
    std::array<char, 96> statusText_{};
    bool hasExplicitProgress_ = false;
    float pulsePhase_ = 0.0f;
};

}  // namespace neon
