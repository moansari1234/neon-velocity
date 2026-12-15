#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Phase 5 Post-Race Summary Screen: animated 1.4s count-up (tap-to-skip),
/// glowing Letter Rank badge (S+..D / DNF / NEW BEST!), itemized Beat Credits & XP,
/// animated Driver Level XP bar, Level-Up celebration banner, and action buttons.
class ResultsScreen : public IScreen {
public:
    static constexpr float kCountUpDurationSec = 1.40f;

    ScreenId id() const noexcept override { return ScreenId::Results; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

private:
    float animElapsedSec_ = 0.0f;
    bool skipRequested_ = false;
};

}  // namespace neon
