#include "ui/screens/SettingsScreen.hpp"

#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace neon {

namespace {

constexpr ImVec4 kCyanVec(0.0f, 0.941f, 1.0f, 1.0f);
constexpr ImVec4 kMagentaVec(1.0f, 0.10f, 0.56f, 1.0f);
constexpr ImVec4 kGoldVec(1.0f, 0.84f, 0.20f, 1.0f);
constexpr ImVec4 kMutedVec(0.70f, 0.78f, 0.92f, 0.92f);
constexpr ImVec4 kDangerVec(1.0f, 0.24f, 0.30f, 1.0f);

constexpr ImU32 kCyanCol = IM_COL32(0, 240, 255, 225);
constexpr ImU32 kMagentaCol = IM_COL32(255, 0, 127, 230);
constexpr ImU32 kDangerCol = IM_COL32(255, 50, 72, 235);
constexpr ImU32 kBackdropCol = IM_COL32(5, 6, 16, 185);

constexpr int kPanelWindowFlags = ImGuiWindowFlags_NoDecoration |
                                  ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoFocusOnAppearing |
                                  ImGuiWindowFlags_NoNav |
                                  ImGuiWindowFlags_NoMove;

int32_t snapLatencyTo5Ms(int32_t ms) noexcept {
    const int32_t clamped = std::clamp(ms, -200, 200);
    const int32_t snapped = static_cast<int32_t>(std::lround(static_cast<float>(clamped) / 5.0f)) * 5;
    return std::clamp(snapped, -200, 200);
}

}  // namespace

void SettingsScreen::onEnter(ScreenContext& ctx) noexcept {
    (void)ctx;
    calibrationOpen_ = false;
    resetConfirmStage_ = 0;
    resetCalibrationState();
}

void SettingsScreen::onExit(ScreenContext& ctx) noexcept {
    (void)ctx;
    calibrationOpen_ = false;
    resetConfirmStage_ = 0;
}

void SettingsScreen::resetCalibrationState() noexcept {
    calibElapsedSec_ = 0.0f;
    calibLastBeatIdx_ = -1;
    calibBeatFlashSec_ = 0.0f;
    calibTapCooldownSec_ = 0.0f;
    calibLastTapFeedbackSec_ = 0.0f;
    calibLastTapErrorMs_ = 0.0f;
    calibLastTapRejected_ = false;
    calibTapErrorsMs_.fill(0.0f);
    calibTapCount_ = 0;
    calibTapWriteIdx_ = 0;
}

void SettingsScreen::recordCalibrationTap() noexcept {
    if (calibTapCooldownSec_ > 0.0f) {
        return;
    }
    calibTapCooldownSec_ = 0.16f;

    const float nearestBeatIdx = std::round(calibElapsedSec_ / kCalibBeatPeriodSec);
    const float nearestBeatSec = nearestBeatIdx * kCalibBeatPeriodSec;
    const float signedErrorMs = (calibElapsedSec_ - nearestBeatSec) * 1000.0f;

    calibLastTapFeedbackSec_ = 0.85f;
    calibLastTapErrorMs_ = signedErrorMs;

    if (!std::isfinite(signedErrorMs) || std::fabs(signedErrorMs) > kCalibOutlierLimitMs) {
        calibLastTapRejected_ = true;
        return;
    }

    calibLastTapRejected_ = false;
    calibTapErrorsMs_[calibTapWriteIdx_] = signedErrorMs;
    calibTapWriteIdx_ = (calibTapWriteIdx_ + 1u) % kMaxCalibTaps;
    if (calibTapCount_ < kMaxCalibTaps) {
        ++calibTapCount_;
    }
}

int32_t SettingsScreen::computeSuggestedLatencyMs() const noexcept {
    if (calibTapCount_ == 0u) {
        return 0;
    }
    float sum = 0.0f;
    for (std::size_t i = 0; i < calibTapCount_; ++i) {
        sum += calibTapErrorsMs_[i];
    }
    const float meanMs = sum / static_cast<float>(calibTapCount_);
    const int32_t rounded = static_cast<int32_t>(std::lround(meanMs / 5.0f)) * 5;
    return std::clamp(rounded, -200, 200);
}

void SettingsScreen::render(ScreenContext& ctx) {
    const float pad = UIManager::dp(ctx, 16.0f);
    const float minBtnH = UIManager::touchMinHeight(ctx);

    UIManager::drawBackHeader(ctx, "SETTINGS", ctx.settingsReturnScreen);

    if (ctx.profile == nullptr) {
        const ImVec2 errSize(std::min(ctx.viewportWidth - pad * 2.0f, UIManager::dp(ctx, 520.0f)),
                             UIManager::dp(ctx, 160.0f));
        if (UIManager::beginNeonPanel("##SettingsNoProfile",
                                      ImVec2(ctx.viewportWidth * 0.5f, ctx.viewportHeight * 0.52f),
                                      errSize,
                                      ImVec2(0.5f, 0.5f),
                                      kPanelWindowFlags,
                                      ctx,
                                      true,
                                      kDangerCol)) {
            UIManager::drawNeonHeading("PROFILE UNAVAILABLE", kDangerVec);
            ImGui::TextWrapped("Save profile is not loaded yet.");
            if (UIManager::neonButton("RETURN", ImVec2(ImGui::GetContentRegionAvail().x, minBtnH), true)) {
                ctx.requestScreen(ctx.settingsReturnScreen);
            }
        }
        UIManager::endNeonPanel();
        return;
    }

    PlayerProfile& profile = *ctx.profile;
    const bool modalActive = calibrationOpen_ || (resetConfirmStage_ > 0);
    const float headerOffset = UIManager::dp(ctx, 88.0f);
    const float panelW = std::min(ctx.viewportWidth - pad * 2.0f, UIManager::dp(ctx, 900.0f));
    const float panelH = std::max(UIManager::dp(ctx, 240.0f), ctx.viewportHeight - headerOffset - pad);

    const int mainFlags = modalActive ? (kPanelWindowFlags | ImGuiWindowFlags_NoInputs) : kPanelWindowFlags;
    if (UIManager::beginNeonPanel("##SettingsPanel",
                                  ImVec2(ctx.viewportWidth * 0.5f, headerOffset),
                                  ImVec2(panelW, panelH),
                                  ImVec2(0.5f, 0.0f),
                                  mainFlags,
                                  ctx,
                                  !modalActive,
                                  kCyanCol)) {
        const float tabSpacing = UIManager::dp(ctx, 8.0f);
        const float availW = ImGui::GetContentRegionAvail().x;
        const float tabW = std::max(UIManager::dp(ctx, 90.0f), (availW - tabSpacing * 3.0f) * 0.25f);

        auto drawTabBtn = [&](const char* label, Tab tab) {
            const bool active = (activeTab_ == tab);
            if (UIManager::neonButton(label, ImVec2(tabW, minBtnH), active, !modalActive)) {
                activeTab_ = tab;
            }
        };

        drawTabBtn("CONTROLS", Tab::Controls);
        ImGui::SameLine(0.0f, tabSpacing);
        drawTabBtn("AUDIO", Tab::Audio);
        ImGui::SameLine(0.0f, tabSpacing);
        drawTabBtn("GRAPHICS", Tab::Graphics);
        ImGui::SameLine(0.0f, tabSpacing);
        drawTabBtn("DATA", Tab::Data);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::BeginChild("##SettingsTabBody", ImVec2(0.0f, 0.0f), false)) {
            switch (activeTab_) {
                case Tab::Controls:
                    renderControlsTab(ctx, profile, minBtnH);
                    break;
                case Tab::Audio:
                    renderAudioTab(ctx, profile, minBtnH);
                    break;
                case Tab::Graphics:
                    renderGraphicsTab(ctx, profile, minBtnH);
                    break;
                case Tab::Data:
                    renderDataTab(ctx, profile, minBtnH);
                    break;
            }
        }
        ImGui::EndChild();
    }
    UIManager::endNeonPanel();

    if (calibrationOpen_) {
        renderCalibrationModal(ctx, profile, minBtnH);
    } else if (resetConfirmStage_ > 0) {
        renderResetConfirmModal(ctx, minBtnH);
    }
}

void SettingsScreen::renderControlsTab(ScreenContext& ctx,
                                       PlayerProfile& profile,
                                       float minBtnH) noexcept {
    UIManager::drawNeonHeading("LANE CONTROL SCHEME", kCyanVec);
    ImGui::TextColored(kMutedVec, "Choose how you steer across the 3 neon lanes during races.");
    ImGui::Spacing();

    const float gap = UIManager::dp(ctx, 10.0f);
    const float availW = ImGui::GetContentRegionAvail().x;
    const float btnW = std::max(UIManager::dp(ctx, 120.0f), (availW - gap * 2.0f) / 3.0f);

    auto schemeBtn = [&](const char* label, ControlScheme scheme) {
        const bool selected = (profile.settings.controlScheme == scheme);
        if (UIManager::neonButton(label, ImVec2(btnW, minBtnH * 1.12f), selected)) {
            if (!selected) {
                profile.settings.controlScheme = scheme;
                ctx.applySettingsRequested = true;
                ctx.saveProfileRequested = true;
            }
        }
    };

    schemeBtn("SWIPE", ControlScheme::Swipe);
    ImGui::SameLine(0.0f, gap);
    schemeBtn("SPLIT-TAP", ControlScheme::SplitTap);
    ImGui::SameLine(0.0f, gap);
    schemeBtn("DIRECT DRAG-BAR", ControlScheme::DirectDrag);

    ImGui::Spacing();
    const char* schemeDesc =
        "Swipe (Default): Drag horizontally > 36 dp within 220 ms for instant lane shifts.";
    if (profile.settings.controlScheme == ControlScheme::SplitTap) {
        schemeDesc =
            "Split-Tap: Tap the left half of the screen to shift left, right half to shift right.";
    } else if (profile.settings.controlScheme == ControlScheme::DirectDrag) {
        schemeDesc =
            "Direct Drag-Bar: Slide your thumb across the bottom 3-lane bar for 1:1 lane tracking.";
    }
    ImGui::TextWrapped("%s", schemeDesc);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    UIManager::drawNeonHeading("SWIPE SENSITIVITY", kMagentaVec);
    profile.settings.swipeSensitivity = std::clamp(profile.settings.swipeSensitivity, 0.50f, 2.00f);

    const float stepBtnW = UIManager::dp(ctx, 76.0f);
    if (UIManager::neonButton("-0.10##SensDec", ImVec2(stepBtnW, minBtnH), false)) {
        profile.settings.swipeSensitivity =
            std::clamp(profile.settings.swipeSensitivity - 0.10f, 0.50f, 2.00f);
        ctx.applySettingsRequested = true;
        ctx.saveProfileRequested = true;
    }
    ImGui::SameLine(0.0f, gap);

    const float sliderW = std::max(UIManager::dp(ctx, 140.0f),
                                   ImGui::GetContentRegionAvail().x - stepBtnW - gap);
    ImGui::PushItemWidth(sliderW);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(UIManager::dp(ctx, 8.0f),
                                                           UIManager::dp(ctx, 14.0f)));
    if (ImGui::SliderFloat("##SwipeSensitivity",
                           &profile.settings.swipeSensitivity,
                           0.50f,
                           2.00f,
                           "%.2fx",
                           ImGuiSliderFlags_AlwaysClamp)) {
        profile.settings.swipeSensitivity = std::clamp(profile.settings.swipeSensitivity, 0.50f, 2.00f);
        ctx.applySettingsRequested = true;
        ctx.saveProfileRequested = true;
    }
    ImGui::PopStyleVar();
    ImGui::PopItemWidth();

    ImGui::SameLine(0.0f, gap);
    if (UIManager::neonButton("+0.10##SensInc", ImVec2(stepBtnW, minBtnH), false)) {
        profile.settings.swipeSensitivity =
            std::clamp(profile.settings.swipeSensitivity + 0.10f, 0.50f, 2.00f);
        ctx.applySettingsRequested = true;
        ctx.saveProfileRequested = true;
    }

    ImGui::TextColored(kMutedVec,
                       "Higher sensitivity lowers the swipe distance threshold (0.50x - 2.00x).");
}

void SettingsScreen::renderAudioTab(ScreenContext& ctx,
                                    PlayerProfile& profile,
                                    float minBtnH) noexcept {
    UIManager::drawNeonHeading("AUDIO MIXER", kCyanVec);
    profile.settings.masterVol = std::clamp(profile.settings.masterVol, 0.0f, 1.0f);
    profile.settings.sfxVol = std::clamp(profile.settings.sfxVol, 0.0f, 1.0f);
    profile.settings.latencyMs = snapLatencyTo5Ms(profile.settings.latencyMs);

    const float gap = UIManager::dp(ctx, 8.0f);
    const float labelW = UIManager::dp(ctx, 162.0f);
    const float stepBtnW = UIManager::dp(ctx, 68.0f);

    auto volumeRow = [&](const char* title, const char* idPrefix, float& val01) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kMutedVec, "%s", title);
        ImGui::SameLine(labelW);

        char decId[32];
        char incId[32];
        char sliderId[32];
        std::snprintf(decId, sizeof(decId), "-5%%##%sDec", idPrefix);
        std::snprintf(incId, sizeof(incId), "+5%%##%sInc", idPrefix);
        std::snprintf(sliderId, sizeof(sliderId), "##%sSlider", idPrefix);

        if (UIManager::neonButton(decId, ImVec2(stepBtnW, minBtnH), false)) {
            val01 = std::clamp(val01 - 0.05f, 0.0f, 1.0f);
            ctx.applySettingsRequested = true;
            ctx.saveProfileRequested = true;
        }
        ImGui::SameLine(0.0f, gap);

        float pct = val01 * 100.0f;
        const float sliderW = std::max(UIManager::dp(ctx, 120.0f),
                                       ImGui::GetContentRegionAvail().x - stepBtnW - gap);
        ImGui::PushItemWidth(sliderW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                            ImVec2(UIManager::dp(ctx, 8.0f), UIManager::dp(ctx, 14.0f)));
        if (ImGui::SliderFloat(sliderId, &pct, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
            val01 = std::clamp(pct * 0.01f, 0.0f, 1.0f);
            ctx.applySettingsRequested = true;
            ctx.saveProfileRequested = true;
        }
        ImGui::PopStyleVar();
        ImGui::PopItemWidth();

        ImGui::SameLine(0.0f, gap);
        if (UIManager::neonButton(incId, ImVec2(stepBtnW, minBtnH), false)) {
            val01 = std::clamp(val01 + 0.05f, 0.0f, 1.0f);
            ctx.applySettingsRequested = true;
            ctx.saveProfileRequested = true;
        }
    };

    volumeRow("MASTER VOLUME", "Master", profile.settings.masterVol);
    ImGui::Spacing();
    volumeRow("SFX VOLUME", "Sfx", profile.settings.sfxVol);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    UIManager::drawNeonHeading("AUDIO LATENCY OFFSET", kMagentaVec);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kMutedVec, "OFFSET (5ms STEP)");
    ImGui::SameLine(labelW);

    if (UIManager::neonButton("-5ms##LatDec", ImVec2(stepBtnW, minBtnH), false)) {
        profile.settings.latencyMs = snapLatencyTo5Ms(profile.settings.latencyMs - 5);
        ctx.applySettingsRequested = true;
        ctx.saveProfileRequested = true;
    }
    ImGui::SameLine(0.0f, gap);

    int lat = profile.settings.latencyMs;
    const float latSliderW = std::max(UIManager::dp(ctx, 120.0f),
                                      ImGui::GetContentRegionAvail().x - stepBtnW * 2.0f - gap * 2.0f);
    ImGui::PushItemWidth(latSliderW);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(UIManager::dp(ctx, 8.0f), UIManager::dp(ctx, 14.0f)));
    if (ImGui::SliderInt("##LatencyOffset", &lat, -200, 200, "%+d ms", ImGuiSliderFlags_AlwaysClamp)) {
        profile.settings.latencyMs = snapLatencyTo5Ms(lat);
        ctx.applySettingsRequested = true;
        ctx.saveProfileRequested = true;
    }
    ImGui::PopStyleVar();
    ImGui::PopItemWidth();

    ImGui::SameLine(0.0f, gap);
    if (UIManager::neonButton("+5ms##LatInc", ImVec2(stepBtnW, minBtnH), false)) {
        profile.settings.latencyMs = snapLatencyTo5Ms(profile.settings.latencyMs + 5);
        ctx.applySettingsRequested = true;
        ctx.saveProfileRequested = true;
    }
    ImGui::SameLine(0.0f, gap);
    if (UIManager::neonButton("0ms##LatZero", ImVec2(stepBtnW, minBtnH), false)) {
        if (profile.settings.latencyMs != 0) {
            profile.settings.latencyMs = 0;
            ctx.applySettingsRequested = true;
            ctx.saveProfileRequested = true;
        }
    }

    ImGui::Spacing();
    if (UIManager::neonButton("LAUNCH 120 BPM CALIBRATION MINIGAME",
                              ImVec2(ImGui::GetContentRegionAvail().x, minBtnH * 1.15f),
                              true)) {
        calibrationOpen_ = true;
        resetCalibrationState();
    }
    ImGui::TextColored(kMutedVec,
                       "Recommended for Bluetooth audio: tap along to the 120 BPM metronome to measure delay.");
}

void SettingsScreen::renderGraphicsTab(ScreenContext& ctx,
                                       PlayerProfile& profile,
                                       float minBtnH) noexcept {
    UIManager::drawNeonHeading("GRAPHICS PRESET", kCyanVec);
    ImGui::TextColored(kMutedVec, "Adjust shader bloom passes, particle caps, and post-processing load.");
    ImGui::Spacing();

    const float gap = UIManager::dp(ctx, 10.0f);
    const float availW = ImGui::GetContentRegionAvail().x;
    const float tierW = std::max(UIManager::dp(ctx, 120.0f), (availW - gap * 2.0f) / 3.0f);

    auto tierBtn = [&](const char* label, GraphicsTier tier) {
        const bool selected = (profile.settings.graphicsTier == tier);
        if (UIManager::neonButton(label, ImVec2(tierW, minBtnH * 1.15f), selected)) {
            if (!selected) {
                profile.settings.graphicsTier = tier;
                ctx.applySettingsRequested = true;
                ctx.saveProfileRequested = true;
            }
        }
    };

    tierBtn("LOW", GraphicsTier::Low);
    ImGui::SameLine(0.0f, gap);
    tierBtn("MEDIUM", GraphicsTier::Medium);
    ImGui::SameLine(0.0f, gap);
    tierBtn("HIGH", GraphicsTier::High);

    ImGui::Spacing();
    if (profile.settings.graphicsTier == GraphicsTier::Low) {
        ImGui::TextColored(kGoldVec, "LOW: 1 quarter-res Bloom pass | 50%% particle cap (256) | 60 FPS battery saver");
    } else if (profile.settings.graphicsTier == GraphicsTier::Medium) {
        ImGui::TextColored(kCyanVec, "MEDIUM: 2 Bloom passes | 75%% particle cap (384) | Balanced 60 FPS");
    } else {
        ImGui::TextColored(kMagentaVec,
                           "HIGH: 3-pass MRT HDR Bloom + Chromatic Aberration | 512 particles | Target 60-120 FPS");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    UIManager::drawNeonHeading("TELEMETRY OVERLAY", kMagentaVec);
    char fpsBtnLabel[64];
    std::snprintf(fpsBtnLabel,
                  sizeof(fpsBtnLabel),
                  "FPS & FRAME TIME COUNTER: %s",
                  profile.settings.showFps ? "ON" : "OFF");
    if (UIManager::neonButton(fpsBtnLabel,
                              ImVec2(ImGui::GetContentRegionAvail().x, minBtnH * 1.1f),
                              profile.settings.showFps)) {
        profile.settings.showFps = !profile.settings.showFps;
        ctx.applySettingsRequested = true;
        ctx.saveProfileRequested = true;
    }
    ImGui::TextColored(kMutedVec, "Shows compact live FPS and frame time telemetry on the HUD.");
}

void SettingsScreen::renderDataTab(ScreenContext& ctx,
                                   const PlayerProfile& profile,
                                   float minBtnH) noexcept {
    (void)ctx;
    UIManager::drawNeonHeading("PROFILE DATA & STORAGE", kCyanVec);

    char summaryLine1[128];
    char summaryLine2[128];
    std::snprintf(summaryLine1,
                  sizeof(summaryLine1),
                  "Driver Level: %u   |   Beat Credits: %llu   |   Total XP: %llu",
                  static_cast<unsigned int>(profile.level),
                  static_cast<unsigned long long>(profile.credits),
                  static_cast<unsigned long long>(profile.xp));
    std::snprintf(summaryLine2,
                  sizeof(summaryLine2),
                  "Unlocked Vehicles: %zu/4   |   Maps: %zu/5   |   Palettes: %zu/6   |   High Scores: %zu",
                  profile.unlockedVehicles.size(),
                  profile.unlockedMaps.size(),
                  profile.unlockedPalettes.size(),
                  profile.highScores.size());

    ImGui::TextColored(kGoldVec, "%s", summaryLine1);
    ImGui::TextColored(kMutedVec, "%s", summaryLine2);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    UIManager::drawNeonHeading("DANGER ZONE", kDangerVec);
    ImGui::TextWrapped(
        "Resetting your save profile permanently erases all Beat Credits, Driver XP, unlocked cars/maps/palettes, high scores, and custom settings.");
    ImGui::Spacing();

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.06f, 0.14f, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.12f, 0.24f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 0.22f, 0.32f, 1.0f));
    if (UIManager::neonButton("RESET SAVE PROFILE",
                              ImVec2(ImGui::GetContentRegionAvail().x, minBtnH * 1.15f),
                              true)) {
        resetConfirmStage_ = 1;
    }
    ImGui::PopStyleColor(3);
}

void SettingsScreen::renderCalibrationModal(ScreenContext& ctx,
                                            PlayerProfile& profile,
                                            float minBtnH) noexcept {
    ImDrawList* bgDraw = ImGui::GetBackgroundDrawList();
    bgDraw->AddRectFilled(ImVec2(0.0f, 0.0f),
                          ImVec2(ctx.viewportWidth, ctx.viewportHeight),
                          kBackdropCol);

    const float dt = std::max(0.0f, ctx.dtSec);
    calibElapsedSec_ += dt;
    calibBeatFlashSec_ = std::max(0.0f, calibBeatFlashSec_ - dt);
    calibTapCooldownSec_ = std::max(0.0f, calibTapCooldownSec_ - dt);
    calibLastTapFeedbackSec_ = std::max(0.0f, calibLastTapFeedbackSec_ - dt);

    const int32_t currentBeatIdx = static_cast<int32_t>(std::floor(calibElapsedSec_ / kCalibBeatPeriodSec));
    if (currentBeatIdx > calibLastBeatIdx_) {
        calibLastBeatIdx_ = currentBeatIdx;
        calibBeatFlashSec_ = 0.18f;
        ctx.triggerMetronomeClickRequested = true;
    }

    const float pad = UIManager::dp(ctx, 18.0f);
    const float modalW = std::min(ctx.viewportWidth - pad * 2.0f, UIManager::dp(ctx, 760.0f));
    const float modalH = std::min(ctx.viewportHeight - pad * 2.0f, UIManager::dp(ctx, 480.0f));

    if (UIManager::beginNeonPanel("##AudioCalibModal",
                                  ImVec2(ctx.viewportWidth * 0.5f, ctx.viewportHeight * 0.5f),
                                  ImVec2(modalW, modalH),
                                  ImVec2(0.5f, 0.5f),
                                  kPanelWindowFlags,
                                  ctx,
                                  true,
                                  kMagentaCol)) {
        UIManager::drawNeonHeading("AUDIO LATENCY CALIBRATION (120 BPM)", kCyanVec);

        const float footerH = minBtnH + UIManager::dp(ctx, 14.0f);
        if (ImGui::BeginChild("##CalibScrollBody", ImVec2(0.0f, -footerH), false)) {
            ImGui::TextColored(kMutedVec,
                               "Listen to the metronome click and tap the button below on every beat (up to 8 taps).");
            ImGui::Spacing();

            // Visual 120 BPM timing track with sliding neon Beat Orbs
            const float trackW = ImGui::GetContentRegionAvail().x;
            const float trackH = std::clamp(modalH * 0.19f, UIManager::dp(ctx, 54.0f), UIManager::dp(ctx, 84.0f));
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 p1(p0.x + trackW, p0.y + trackH);
            ImGui::Dummy(ImVec2(trackW, trackH));

            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float chamfer = UIManager::dp(ctx, 10.0f);
            const float flashNorm = std::clamp(calibBeatFlashSec_ / 0.18f, 0.0f, 1.0f);
            const ImU32 trackBorder = flashNorm > 0.1f ? kMagentaCol : kCyanCol;
            UIManager::drawChamferedRect(draw, p0, p1, chamfer, IM_COL32(8, 10, 26, 235), trackBorder, 1.8f);

            const float centerX = p0.x + trackW * 0.5f;
            const float centerY = p0.y + trackH * 0.5f;
            const float halfSpan = trackW * 0.44f;

            // Subtle horizontal lane line & center target gate line
            draw->AddLine(ImVec2(p0.x + UIManager::dp(ctx, 16.0f), centerY),
                          ImVec2(p1.x - UIManager::dp(ctx, 16.0f), centerY),
                          IM_COL32(0, 240, 255, 65),
                          2.0f);

            const float lineGlowW = UIManager::dp(ctx, 4.0f + 6.0f * flashNorm);
            draw->AddRectFilled(ImVec2(centerX - lineGlowW * 0.5f, p0.y + UIManager::dp(ctx, 8.0f)),
                                ImVec2(centerX + lineGlowW * 0.5f, p1.y - UIManager::dp(ctx, 8.0f)),
                                IM_COL32(255, 0, 127, static_cast<int>(110 + 135 * flashNorm)),
                                3.0f);
            draw->AddLine(ImVec2(centerX, p0.y + UIManager::dp(ctx, 6.0f)),
                          ImVec2(centerX, p1.y - UIManager::dp(ctx, 6.0f)),
                          IM_COL32(255, 255, 255, 240),
                          2.0f);

            // Draw incoming & recently passed Beat Orbs gliding cleanly into the target line
            constexpr float kLeadSec = 0.90f;
            constexpr float kTrailSec = 0.22f;
            const int32_t minBeat = std::max(0, currentBeatIdx - 1);
            const int32_t maxBeat = currentBeatIdx + 3;
            for (int32_t b = minBeat; b <= maxBeat; ++b) {
                const float beatTimeSec = static_cast<float>(b) * kCalibBeatPeriodSec;
                const float timeToBeat = beatTimeSec - calibElapsedSec_;
                if (timeToBeat < -kTrailSec || timeToBeat > kLeadSec) {
                    continue;
                }
                const float orbX = centerX - (timeToBeat / kLeadSec) * halfSpan;
                float alpha = 1.0f;
                if (timeToBeat < 0.0f) {
                    alpha = 1.0f - (-timeToBeat / kTrailSec);
                } else if (timeToBeat > kLeadSec * 0.80f) {
                    alpha = (kLeadSec - timeToBeat) / (kLeadSec * 0.20f);
                }
                alpha = std::clamp(alpha, 0.0f, 1.0f);
                const float proximity = 1.0f - std::clamp(std::fabs(timeToBeat) / 0.12f, 0.0f, 1.0f);
                const float radius = UIManager::dp(ctx, 12.0f + 5.0f * proximity);
                const int aOuter = static_cast<int>(alpha * 110.0f);
                const int aInner = static_cast<int>(alpha * 245.0f);
                draw->AddCircleFilled(ImVec2(orbX, centerY), radius * 1.45f, IM_COL32(0, 240, 255, aOuter));
                draw->AddCircleFilled(ImVec2(orbX, centerY), radius, IM_COL32(0, 240, 255, aInner));
                draw->AddCircleFilled(ImVec2(orbX, centerY), radius * 0.45f, IM_COL32(255, 255, 255, aInner));
            }

            // Show recent tap marker flash relative to target line
            if (calibLastTapFeedbackSec_ > 0.0f) {
                const float tapAlpha = std::clamp(calibLastTapFeedbackSec_ / 0.85f, 0.0f, 1.0f);
                const float errNorm = std::clamp(calibLastTapErrorMs_ / 250.0f, -1.0f, 1.0f);
                const float markerX = centerX + errNorm * halfSpan * 0.65f;
                const ImU32 markerCol = calibLastTapRejected_
                                            ? IM_COL32(255, 60, 80, static_cast<int>(tapAlpha * 230.0f))
                                            : IM_COL32(255, 213, 0, static_cast<int>(tapAlpha * 240.0f));
                draw->AddLine(ImVec2(markerX, p0.y + UIManager::dp(ctx, 12.0f)),
                              ImVec2(markerX, p1.y - UIManager::dp(ctx, 12.0f)),
                              markerCol,
                              3.0f);
            }

            ImGui::Spacing();

            // Large >= 48dp TAP ON BEAT button triggering immediately on touch-down (IsItemActivated)
            const float tapBtnH = std::clamp(modalH * 0.14f, minBtnH, UIManager::dp(ctx, 64.0f));
            const ImVec2 tapP0 = ImGui::GetCursorScreenPos();
            const float tapW = ImGui::GetContentRegionAvail().x;
            const ImVec2 tapP1(tapP0.x + tapW, tapP0.y + tapBtnH);
            ImGui::InvisibleButton("##TapOnBeatBtn", ImVec2(tapW, tapBtnH));
            if (ImGui::IsItemActivated()) {
                recordCalibrationTap();
            }
            const bool tapHeld = ImGui::IsItemActive();
            const ImU32 tapFill = tapHeld ? IM_COL32(255, 0, 127, 210) : IM_COL32(34, 14, 62, 235);
            const ImU32 tapBorder = tapHeld ? IM_COL32(255, 255, 255, 255) : kMagentaCol;
            UIManager::drawChamferedRect(draw, tapP0, tapP1, UIManager::dp(ctx, 12.0f), tapFill, tapBorder, 2.2f);
            ImFont* font = ImGui::GetFont();
            const float tapFontSize = ImGui::GetFontSize() * 1.25f;
            const char* tapTitle = "TAP ON BEAT";
            const ImVec2 txtSz = font->CalcTextSizeA(tapFontSize, 10000.0f, 0.0f, tapTitle);
            draw->AddText(font,
                          tapFontSize,
                          ImVec2(tapP0.x + (tapW - txtSz.x) * 0.5f, tapP0.y + (tapBtnH - txtSz.y) * 0.5f),
                          IM_COL32(255, 255, 255, 255),
                          tapTitle);

            ImGui::Spacing();

            // Live Tap Feedback & History
            if (calibLastTapFeedbackSec_ > 0.0f) {
                char lastMsg[64];
                if (calibLastTapRejected_) {
                    std::snprintf(lastMsg,
                                  sizeof(lastMsg),
                                  "Outlier rejected (%+.0f ms > 250 ms)",
                                  calibLastTapErrorMs_);
                    ImGui::TextColored(kDangerVec, "%s", lastMsg);
                } else {
                    std::snprintf(lastMsg, sizeof(lastMsg), "Last Tap Error: %+.0f ms", calibLastTapErrorMs_);
                    ImGui::TextColored(kGoldVec, "%s", lastMsg);
                }
            } else {
                ImGui::TextColored(kMutedVec, "Waiting for taps on the 120 BPM beat...");
            }

            const int32_t suggestedMs = computeSuggestedLatencyMs();
            char statsBuf[128];
            std::snprintf(statsBuf,
                          sizeof(statsBuf),
                          "Valid Taps: %zu / %zu   |   Computed Offset (5ms snap): %+d ms   |   Saved: %+d ms",
                          calibTapCount_,
                          kMaxCalibTaps,
                          static_cast<int>(suggestedMs),
                          static_cast<int>(profile.settings.latencyMs));
            ImGui::TextColored(kCyanVec, "%s", statsBuf);

            // Live tap history chips
            char historyBuf[192];
            int written = std::snprintf(historyBuf, sizeof(historyBuf), "History: ");
            if (calibTapCount_ == 0u) {
                std::snprintf(historyBuf + std::max(0, written),
                              sizeof(historyBuf) - static_cast<std::size_t>(std::max(0, written)),
                              "--");
            } else {
                for (std::size_t i = 0; i < calibTapCount_ && written >= 0 &&
                                        static_cast<std::size_t>(written) < sizeof(historyBuf);
                     ++i) {
                    const int n = std::snprintf(
                        historyBuf + written,
                        sizeof(historyBuf) - static_cast<std::size_t>(written),
                        "%s%+.0fms",
                        (i > 0u) ? "  |  " : "",
                        calibTapErrorsMs_[i]);
                    if (n < 0) {
                        break;
                    }
                    written += n;
                }
            }
            ImGui::TextWrapped("%s", historyBuf);
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::Spacing();

        const int32_t suggestedMs = computeSuggestedLatencyMs();
        const float gap = UIManager::dp(ctx, 10.0f);
        const float btnW = std::max(UIManager::dp(ctx, 110.0f),
                                    (ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f);

        if (UIManager::neonButton("APPLY OFFSET",
                                  ImVec2(btnW, minBtnH),
                                  true,
                                  calibTapCount_ > 0u)) {
            profile.settings.latencyMs = suggestedMs;
            ctx.applySettingsRequested = true;
            ctx.saveProfileRequested = true;
            calibrationOpen_ = false;
        }
        ImGui::SameLine(0.0f, gap);
        if (UIManager::neonButton("RESET TAPS", ImVec2(btnW, minBtnH), false)) {
            resetCalibrationState();
        }
        ImGui::SameLine(0.0f, gap);
        if (UIManager::neonButton("CLOSE", ImVec2(btnW, minBtnH), false)) {
            calibrationOpen_ = false;
        }
    }
    UIManager::endNeonPanel();
}

void SettingsScreen::renderResetConfirmModal(ScreenContext& ctx, float minBtnH) noexcept {
    ImDrawList* bgDraw = ImGui::GetBackgroundDrawList();
    bgDraw->AddRectFilled(ImVec2(0.0f, 0.0f),
                          ImVec2(ctx.viewportWidth, ctx.viewportHeight),
                          kBackdropCol);

    const float pad = UIManager::dp(ctx, 20.0f);
    const float modalW = std::min(ctx.viewportWidth - pad * 2.0f, UIManager::dp(ctx, 560.0f));
    const float modalH = std::min(ctx.viewportHeight - pad * 2.0f, UIManager::dp(ctx, 260.0f));

    if (UIManager::beginNeonPanel("##ResetConfirmModal",
                                  ImVec2(ctx.viewportWidth * 0.5f, ctx.viewportHeight * 0.5f),
                                  ImVec2(modalW, modalH),
                                  ImVec2(0.5f, 0.5f),
                                  kPanelWindowFlags,
                                  ctx,
                                  true,
                                  kDangerCol)) {
        const float gap = UIManager::dp(ctx, 12.0f);
        const float btnW = std::max(UIManager::dp(ctx, 130.0f),
                                    (ImGui::GetContentRegionAvail().x - gap) * 0.5f);

        if (resetConfirmStage_ == 1) {
            UIManager::drawNeonHeading("CONFIRM RESET?", kGoldVec);
            ImGui::TextWrapped(
                "Are you sure you want to reset your entire NEON VELOCITY profile, credits, level, and high scores?");
            ImGui::Spacing();
            ImGui::Spacing();

            if (UIManager::neonButton("CONFIRM RESET", ImVec2(btnW, minBtnH * 1.1f), true)) {
                resetConfirmStage_ = 2;
            }
            ImGui::SameLine(0.0f, gap);
            if (UIManager::neonButton("CANCEL", ImVec2(btnW, minBtnH * 1.1f), false)) {
                resetConfirmStage_ = 0;
            }
        } else {
            UIManager::drawNeonHeading("FINAL WARNING", kDangerVec);
            ImGui::TextWrapped(
                "This action cannot be undone. All Beat Credits, unlocks, and track records will be wiped.");
            ImGui::Spacing();
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.06f, 0.14f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.92f, 0.14f, 0.24f, 1.0f));
            if (UIManager::neonButton("PERMANENTLY RESET PROFILE", ImVec2(btnW, minBtnH * 1.15f), true)) {
                ctx.resetProfileRequested = true;
                resetConfirmStage_ = 0;
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine(0.0f, gap);
            if (UIManager::neonButton("CANCEL", ImVec2(btnW, minBtnH * 1.15f), false)) {
                resetConfirmStage_ = 0;
            }
        }
    }
    UIManager::endNeonPanel();
}

}  // namespace neon
