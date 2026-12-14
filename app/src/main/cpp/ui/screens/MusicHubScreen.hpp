#pragma once

#include "ui/screens/IScreen.hpp"

namespace neon {

/// Stub interface for Phase 5/6 Music Hub (Built-In, Device Music SAF, YouTube Mode tabs).
class MusicHubScreen : public IScreen {
public:
    enum class Tab : uint8_t {
        BuiltIn = 0,
        DeviceMusic,
        YouTubeMode
    };

    ScreenId id() const noexcept override { return ScreenId::MusicHub; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    virtual Tab activeTab() const noexcept = 0;
};

}  // namespace neon
