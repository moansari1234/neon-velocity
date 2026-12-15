#include "ui/screens/PauseScreen.hpp"

#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace neon {

namespace {

constexpr int kModalFlags = ImGuiWindowFlags_NoDecoration |
                            ImGuiWindowFlags_NoSavedSettings |
                            ImGuiWindowFlags_NoFocusOnAppearing |
                            ImGuiWindowFlags_NoNav |
                            ImGuiWindowFlags_NoMove;

constexpr ImU32 kBackdropCol = IM_COL32(5, 6, 16, 178);
constexpr ImU32 kCyanCol = IM_COL32(0, 240, 255, 225);
constexpr ImU32 kMagentaCol = IM_COL32(255, 0, 127, 230);

constexpr ImVec4 kCyanVec(0.0f, 0.941f, 1.0f, 1.0f);
constexpr ImVec4 kMutedVec(0.74f, 0.82f, 0.96f, 0.92f);
constexpr ImVec4 kGoldVec(1.0f, 0.86f, 0.24f, 1.0f);

}  // namespace

void PauseScreen::onEnter(ScreenContext& ctx) noexcept {
    (void)ctx;
    countingDown_ = false;
    countdownRemainingSec_ = 0.0f;
}

void PauseScreen::onExit(ScreenContext& ctx) noexcept {
    (void)ctx;
    countingDown_ = false;
    countdownRemainingSec_ = 0.0f;
}

void PauseScreen::render(ScreenContext& ctx) {
    ImDrawList* bgDraw = ImGui::GetBackgroundDrawList();
    bgDraw->AddRectFilled(ImVec2(0.0f, 0.0f),
                          ImVec2(ctx.viewportWidth, ctx.viewportHeight),
                          kBackdropCol);

    if (countingDown_) {
        const float dt = std::max(0.0f, ctx.dtSec);
        countdownRemainingSec_ -= dt;
        if (countdownRemainingSec_ <= 0.0f) {
            countingDown_ = false;
            countdownRemainingSec_ = 0.0f;
            ctx.resumeRaceAfterCountdownRequested = true;
            ctx.requestScreen(ScreenId::Playing);
            return;
        }
        renderCountdownOverlay(ctx);
        return;
    }

    renderPauseMenu(ctx);
}

void PauseScreen::renderPauseMenu(ScreenContext& ctx) noexcept {
    const float pad = UIManager::dp(ctx, 18.0f);
    const float minBtnH = UIManager::touchMinHeight(ctx);
    const float modalW = std::min(ctx.viewportWidth - pad * 2.0f, UIManager::dp(ctx, 540.0f));
    const float modalH = std::min(ctx.viewportHeight - pad * 2.0f, UIManager::dp(ctx, 415.0f));

    if (UIManager::beginNeonPanel("##PauseModal",
                                  ImVec2(ctx.viewportWidth * 0.5f, ctx.viewportHeight * 0.5f),
                                  ImVec2(modalW, modalH),
                                  ImVec2(0.5f, 0.5f),
                                  kModalFlags,
                                  ctx,
                                  true,
                                  kCyanCol)) {
        if (ImGui::BeginChild("##PauseBody", ImVec2(0.0f, 0.0f), false)) {
            UIManager::drawNeonHeading("RACE PAUSED", kCyanVec);

            const RaceModeConfig modeCfg = getRaceModeConfig(ctx.selectedRaceMode);
            const char* title = ctx.selectedTrackTitle.empty() ? "Neon Velocity" : ctx.selectedTrackTitle.c_str();
            char subLine[128];
            std::snprintf(subLine, sizeof(subLine), "%.42s  |  %s Mode", title, modeCfg.name);
            ImGui::TextColored(kMutedVec, "%s", subLine);
            ImGui::Spacing();

            if (UIManager::neonButton("RESUME", ImVec2(ImGui::GetContentRegionAvail().x, minBtnH * 1.08f), true)) {
                countingDown_ = true;
                countdownRemainingSec_ = kCountdownTotalSec;
            }

            ImGui::Spacing();
            const float gap = UIManager::dp(ctx, 10.0f);
            const float halfW = std::max(UIManager::dp(ctx, 100.0f),
                                         (ImGui::GetContentRegionAvail().x - gap) * 0.5f);
            if (UIManager::neonButton("RESTART", ImVec2(halfW, minBtnH), false)) {
                ctx.restartRaceRequested = true;
                ctx.requestScreen(ScreenId::Playing);
            }
            ImGui::SameLine(0.0f, gap);
            if (UIManager::neonButton("FULL SETTINGS", ImVec2(halfW, minBtnH), false)) {
                ctx.settingsReturnScreen = ScreenId::Paused;
                ctx.requestScreen(ScreenId::Settings);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // Quick Audio Latency Calibration tweak (-5 ms / +5 ms)
            ImGui::TextColored(kGoldVec, "QUICK AUDIO CALIBRATION");
            const int32_t currentLatMs =
                (ctx.profile != nullptr) ? std::clamp(ctx.profile->settings.latencyMs, -200, 200) : 0;

            const float stepW = UIManager::dp(ctx, 96.0f);
            const float readoutW = std::max(UIManager::dp(ctx, 100.0f),
                                            ImGui::GetContentRegionAvail().x - stepW * 2.0f - gap * 2.0f);

            if (UIManager::neonButton("-5 ms##PauseLatDec", ImVec2(stepW, minBtnH), false, ctx.profile != nullptr)) {
                if (ctx.profile != nullptr) {
                    ctx.profile->settings.latencyMs = std::clamp(ctx.profile->settings.latencyMs - 5, -200, 200);
                    ctx.applySettingsRequested = true;
                    ctx.saveProfileRequested = true;
                }
            }
            ImGui::SameLine(0.0f, gap);

            // Centered live ms readout box
            const ImVec2 boxP0 = ImGui::GetCursorScreenPos();
            const ImVec2 boxP1(boxP0.x + readoutW, boxP0.y + minBtnH);
            ImGui::Dummy(ImVec2(readoutW, minBtnH));
            ImDrawList* draw = ImGui::GetWindowDrawList();
            UIManager::drawChamferedRect(draw,
                                         boxP0,
                                         boxP1,
                                         UIManager::dp(ctx, 6.0f),
                                         IM_COL32(10, 12, 30, 220),
                                         kCyanCol,
                                         1.2f);
            char latBuf[32];
            std::snprintf(latBuf, sizeof(latBuf), "%+d ms", static_cast<int>(currentLatMs));
            ImFont* font = ImGui::GetFont();
            const ImVec2 txtSz = font->CalcTextSizeA(ImGui::GetFontSize() * 1.08f, 1000.0f, 0.0f, latBuf);
            draw->AddText(font,
                          ImGui::GetFontSize() * 1.08f,
                          ImVec2(boxP0.x + (readoutW - txtSz.x) * 0.5f,
                                 boxP0.y + (minBtnH - txtSz.y) * 0.5f),
                          IM_COL32(0, 240, 255, 255),
                          latBuf);

            ImGui::SameLine(0.0f, gap);
            if (UIManager::neonButton("+5 ms##PauseLatInc", ImVec2(stepW, minBtnH), false, ctx.profile != nullptr)) {
                if (ctx.profile != nullptr) {
                    ctx.profile->settings.latencyMs = std::clamp(ctx.profile->settings.latencyMs + 5, -200, 200);
                    ctx.applySettingsRequested = true;
                    ctx.saveProfileRequested = true;
                }
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (UIManager::neonButton("QUIT TO MENU", ImVec2(ImGui::GetContentRegionAvail().x, minBtnH), false)) {
                ctx.quitToMenuRequested = true;
                ctx.requestScreen(ScreenId::MainMenu);
            }
        }
        ImGui::EndChild();
    }
    UIManager::endNeonPanel();
}

void PauseScreen::renderCountdownOverlay(ScreenContext& ctx) noexcept {
    // Capture touches cleanly over the screen while counting down
    if (UIManager::beginNeonPanel("##PauseCountdownOverlay",
                                  ImVec2(ctx.viewportWidth * 0.5f, ctx.viewportHeight * 0.5f),
                                  ImVec2(UIManager::dp(ctx, 260.0f), UIManager::dp(ctx, 260.0f)),
                                  ImVec2(0.5f, 0.5f),
                                  kModalFlags | ImGuiWindowFlags_NoBackground,
                                  ctx,
                                  true,
                                  IM_COL32(0, 0, 0, 0))) {
        const int32_t digit = std::clamp(
            static_cast<int32_t>(std::ceil(countdownRemainingSec_ / kDigitDurationSec)),
            1,
            3);
        const float elapsedInBeat =
            std::fmod(std::max(0.0f, kCountdownTotalSec - countdownRemainingSec_), kDigitDurationSec);
        const float beatProgress = std::clamp(elapsedInBeat / kDigitDurationSec, 0.0f, 1.0f);
        const float pulse = 1.0f - beatProgress;

        const float cx = ctx.viewportWidth * 0.5f;
        const float cy = ctx.viewportHeight * 0.5f;
        const float baseRadius = UIManager::dp(ctx, 74.0f);
        const float ringRadius = baseRadius + UIManager::dp(ctx, 34.0f) * beatProgress;

        ImDrawList* fgDraw = ImGui::GetForegroundDrawList();
        const int ringAlpha = static_cast<int>(pulse * 220.0f);
        const ImU32 ringCol = (digit == 1)
                                  ? IM_COL32(255, 0, 127, ringAlpha)
                                  : IM_COL32(0, 240, 255, ringAlpha);
        fgDraw->AddCircle(ImVec2(cx, cy), ringRadius, ringCol, 36, UIManager::dp(ctx, 4.0f));
        fgDraw->AddCircleFilled(ImVec2(cx, cy),
                                baseRadius * (0.90f + 0.14f * pulse),
                                IM_COL32(10, 12, 28, 210),
                                36);
        fgDraw->AddCircle(ImVec2(cx, cy),
                          baseRadius * (0.90f + 0.14f * pulse),
                          (digit == 1) ? kMagentaCol : kCyanCol,
                          36,
                          UIManager::dp(ctx, 2.5f));

        char digitStr[8];
        std::snprintf(digitStr, sizeof(digitStr), "%d", static_cast<int>(digit));

        ImFont* font = ImGui::GetFont();
        const float digitFontSize = ImGui::GetFontSize() * (3.8f + 1.2f * pulse);
        const ImVec2 digitSz = font->CalcTextSizeA(digitFontSize, 1000.0f, 0.0f, digitStr);
        fgDraw->AddText(font,
                        digitFontSize,
                        ImVec2(cx - digitSz.x * 0.5f, cy - digitSz.y * 0.5f),
                        (digit == 1) ? IM_COL32(255, 220, 90, 255) : IM_COL32(255, 255, 255, 255),
                        digitStr);

        const char* readyLabel = "GET READY";
        const float subFontSize = ImGui::GetFontSize() * 1.15f;
        const ImVec2 subSz = font->CalcTextSizeA(subFontSize, 1000.0f, 0.0f, readyLabel);
        fgDraw->AddText(font,
                        subFontSize,
                        ImVec2(cx - subSz.x * 0.5f, cy + baseRadius + UIManager::dp(ctx, 22.0f)),
                        IM_COL32(0, 240, 255, 235),
                        readyLabel);
    }
    UIManager::endNeonPanel();
}

}  // namespace neon
