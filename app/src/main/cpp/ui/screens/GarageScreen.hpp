#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Phase 5 3D Interactive Garage (360-deg touch turntable, vehicle unlocks, colors & palettes).
class GarageScreen : public IScreen {
public:
    enum class Tab : uint8_t {
        Vehicles = 0,
        PaintAndNeon
    };

    ScreenId id() const noexcept override { return ScreenId::Garage; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    float orbitYawRad() const noexcept { return orbitYawRad_; }
    Tab activeTab() const noexcept { return activeTab_; }

private:
    void renderVehiclesTab(ScreenContext& ctx, float availW);
    void renderPaintAndNeonTab(ScreenContext& ctx, float availW);

    Tab activeTab_ = Tab::Vehicles;
    float orbitYawRad_ = 0.65f;
    float orbitVelocity_ = 0.0f;
    bool colorsDirty_ = false;
};

}  // namespace neon
