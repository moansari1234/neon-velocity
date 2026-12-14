#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 Settings Screen (Controls, Audio, Latency Calibration, Graphics, Reset).
class SettingsScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Settings; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;
};

}  // namespace neon
