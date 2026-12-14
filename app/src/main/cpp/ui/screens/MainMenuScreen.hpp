#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 Main Menu (Driver Level, XP bar, Credits, PLAY/GARAGE/MAPS/SETTINGS).
class MainMenuScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::MainMenu; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;
};

}  // namespace neon
