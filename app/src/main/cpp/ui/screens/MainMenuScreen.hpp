#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Phase 5 Main Menu (Driver Level, XP bar, Beat Credits, PLAY/GARAGE/MAPS/SETTINGS, Loadout summary).
class MainMenuScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::MainMenu; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;
};

}  // namespace neon
