#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5 Post-Race Summary Screen (animated score/rank/credits/XP breakdown).
class ResultsScreen : public IScreen {
public:
    ScreenId id() const noexcept override { return ScreenId::Results; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;
};

}  // namespace neon
