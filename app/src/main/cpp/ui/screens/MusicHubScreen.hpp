#pragma once

#include "audio/SynthTrackGenerator.hpp"
#include "ui/screens/IScreen.hpp"

#include <array>
#include <string>

namespace neon {

/// Phase 5/6 Music Hub (Built-In Synthwave, Device Music SAF, YouTube Mode tabs).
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

    Tab activeTab() const noexcept { return activeTab_; }
    void setActiveTab(Tab tab) noexcept { activeTab_ = tab; }

private:
    void ensureCachedTrackKeys() noexcept;
    void renderBuiltInTab(ScreenContext& ctx, float availW, float availH);
    void renderDeviceMusicTab(ScreenContext& ctx, float availW, float availH);
    void renderYouTubeTab(ScreenContext& ctx, float availW, float availH);

    Tab activeTab_ = Tab::BuiltIn;
    std::array<char, 512> ytUrlBuffer_{};
    std::array<std::string, SynthTrackGenerator::kTrackCount> builtInIdKeys_{};
};

}  // namespace neon
