#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 Map & Race Mode Selector (5 maps, 4 modes, START RACE).
class MapModeScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::MapMode; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;
};

}  // namespace neon
