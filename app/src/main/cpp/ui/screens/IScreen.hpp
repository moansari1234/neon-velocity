#pragma once

#include "core/GameState.hpp"

namespace neon {

/// Shared non-owning context passed to UI screen renderers in Phase 5.
struct ScreenContext {
    ScreenId activeScreen = ScreenId::Title;
    float viewportWidth = 1280.0f;
    float viewportHeight = 720.0f;
    float densityScale = 2.0f;
    ScreenId requestedNextScreen = ScreenId::Title;
    bool hasNavigationRequest = false;
};

/// Base interface implemented by each of the 9 UI screens in Phase 5.
class IScreen {
public:
    virtual ~IScreen() = default;

    virtual ScreenId id() const noexcept = 0;
    virtual void onEnter(ScreenContext& ctx) noexcept = 0;
    virtual void onExit(ScreenContext& ctx) noexcept = 0;
    virtual void render(ScreenContext& ctx) = 0;
};

}  // namespace neon
