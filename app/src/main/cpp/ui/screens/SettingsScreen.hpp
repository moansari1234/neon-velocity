#pragma once

#include "ui/screens/IScreen.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace neon {

/// Phase 5 Settings Screen: Controls, Audio + Interactive Latency Calibration Minigame,
/// Graphics Tiers, and Double-Confirmed Profile Reset.
class SettingsScreen : public IScreen {
public:
    enum class Tab : uint8_t {
        Controls = 0,
        Audio,
        Graphics,
        Data
    };

    static constexpr std::size_t kMaxCalibTaps = 8;
    static constexpr float kCalibBeatPeriodSec = 0.500f;  // 120 BPM
    static constexpr float kCalibOutlierLimitMs = 250.0f;

    ScreenId id() const noexcept override { return ScreenId::Settings; }
    void onEnter(ScreenContext& ctx) noexcept override;
    void onExit(ScreenContext& ctx) noexcept override;
    void render(ScreenContext& ctx) override;

    Tab activeTab() const noexcept { return activeTab_; }
    bool isCalibrationOpen() const noexcept { return calibrationOpen_; }

private:
    void renderControlsTab(ScreenContext& ctx, PlayerProfile& profile, float minBtnH) noexcept;
    void renderAudioTab(ScreenContext& ctx, PlayerProfile& profile, float minBtnH) noexcept;
    void renderGraphicsTab(ScreenContext& ctx, PlayerProfile& profile, float minBtnH) noexcept;
    void renderDataTab(ScreenContext& ctx, const PlayerProfile& profile, float minBtnH) noexcept;
    void renderCalibrationModal(ScreenContext& ctx, PlayerProfile& profile, float minBtnH) noexcept;
    void renderResetConfirmModal(ScreenContext& ctx, float minBtnH) noexcept;

    void resetCalibrationState() noexcept;
    void recordCalibrationTap() noexcept;
    int32_t computeSuggestedLatencyMs() const noexcept;

    Tab activeTab_ = Tab::Controls;

    // Interactive 120 BPM Audio Latency Calibration Minigame state
    bool calibrationOpen_ = false;
    float calibElapsedSec_ = 0.0f;
    int32_t calibLastBeatIdx_ = -1;
    float calibBeatFlashSec_ = 0.0f;
    float calibTapCooldownSec_ = 0.0f;
    float calibLastTapFeedbackSec_ = 0.0f;
    float calibLastTapErrorMs_ = 0.0f;
    bool calibLastTapRejected_ = false;
    std::array<float, kMaxCalibTaps> calibTapErrorsMs_{};
    std::size_t calibTapCount_ = 0;
    std::size_t calibTapWriteIdx_ = 0;

    // Double-confirmation reset modal stage: 0 = closed, 1 = "Confirm Reset?", 2 = "PERMANENTLY RESET PROFILE"
    int32_t resetConfirmStage_ = 0;
};

}  // namespace neon
