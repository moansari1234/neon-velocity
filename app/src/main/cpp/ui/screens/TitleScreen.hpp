#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 Title / Splash Screen ("TAP ANYWHERE TO DRIVE" + track init progress).
class TitleScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Title; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    virtual void setInitProgress(float progress01, const char* statusText) noexcept = 0;
};

}  // namespace neon
