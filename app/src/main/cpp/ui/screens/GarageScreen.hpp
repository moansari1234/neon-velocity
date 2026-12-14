#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 3D Interactive Garage (360-deg touch turntable, vehicle unlocks, colors).
class GarageScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Garage; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    virtual float orbitYawRad() const noexcept = 0;
};

}  // namespace neon
