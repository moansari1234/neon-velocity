#include "ui/screens/HudScreen.hpp"

#include "core/InputManager.hpp"
#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace neon {

namespace {

constexpr int kHudWindowFlags = ImGuiWindowFlags_NoDecoration |
                                ImGuiWindowFlags_NoSavedSettings |
                                ImGuiWindowFlags_NoFocusOnAppearing |
                                ImGuiWindowFlags_NoNav |
                                ImGuiWindowFlags_NoMove;

constexpr int kPassiveHudFlags = kHudWindowFlags | ImGuiWindowFlags_NoInputs;

constexpr ImU32 kCyanCol = IM_COL32(0, 240, 255, 220);
constexpr ImU32 kMagentaCol = IM_COL32(255, 0, 127, 230);
constexpr ImU32 kGoldCol = IM_COL32(255, 213, 0, 235);

void formatUintCommas(uint64_t value, char* outBuf, std::size_t cap) noexcept {
    if (outBuf == nullptr || cap == 0u) {
        return;
    }
    char raw[32];
    const int len = std::snprintf(raw, sizeof(raw), "%llu", static_cast<unsigned long long>(value));
    if (len <= 0) {
        outBuf[0] = '0';
        if (cap > 1u) {
            outBuf[1] = '\0';
        }
        return;
    }

    char rev[44];
    std::size_t revLen = 0u;
    int digits = 0;
    for (int i = len - 1; i >= 0 && revLen + 1u < sizeof(rev); --i) {
        if (digits > 0 && (digits % 3) == 0) {
            rev[revLen++] = ',';
        }
        rev[revLen++] = raw[i];
        ++digits;
    }

    const std::size_t outLen = std::min(revLen, cap - 1u);
    for (std::size_t i = 0; i < outLen; ++i) {
        outBuf[i] = rev[revLen - 1u - i];
    }
    outBuf[outLen] = '\0';
}

ImVec4 prismaticColorVec(float timeSec, float alpha = 1.0f) noexcept {
    const float r = 0.55f + 0.45f * std::sin(timeSec * 5.2f);
    const float g = 0.55f + 0.45f * std::sin(timeSec * 5.2f + 2.094f);
    const float b = 0.55f + 0.45f * std::sin(timeSec * 5.2f + 4.188f);
    return ImVec4(r, g, b, alpha);
}

ImU32 prismaticColorU32(float timeSec, int alpha = 235) noexcept {
    const ImVec4 c = prismaticColorVec(timeSec, 1.0f);
    return IM_COL32(static_cast<int>(c.x * 255.0f),
                    static_cast<int>(c.y * 255.0f),
                    static_cast<int>(c.z * 255.0f),
                    alpha);
}

}  // namespace

void HudScreen::onEnter(ScreenContext& ctx) noexcept {
    (void)ctx;
    prevCombo_ = 0;
    comboPulseTimerSec_ = 0.0f;
    wasOverdrive_ = false;
    overdriveBannerTimerSec_ = 0.0f;
    tapBpmFlashSec_ = 0.0f;
}

void HudScreen::onExit(ScreenContext& ctx) noexcept {
    (void)ctx;
}

void HudScreen::render(ScreenContext& ctx) {
    const float dt = std::max(0.0f, ctx.dtSec);
    comboPulseTimerSec_ = std::max(0.0f, comboPulseTimerSec_ - dt);
    overdriveBannerTimerSec_ = std::max(0.0f, overdriveBannerTimerSec_ - dt);
    tapBpmFlashSec_ = std::max(0.0f, tapBpmFlashSec_ - dt);

    const RaceScoreState fallbackScore{};
    const RaceScoreState& s = (ctx.raceScore != nullptr) ? *ctx.raceScore : fallbackScore;
    const RaceModeConfig modeCfg = getRaceModeConfig(ctx.selectedRaceMode);

    if (s.combo > prevCombo_) {
        comboPulseTimerSec_ = 0.22f;
    }
    prevCombo_ = s.combo;

    if (s.isOverdrive && !wasOverdrive_) {
        overdriveBannerTimerSec_ = 1.25f;
    }
    wasOverdrive_ = s.isOverdrive;

    const float pad = UIManager::dp(ctx, 14.0f);
    const float minBtnH = UIManager::touchMinHeight(ctx);
    const float bassPulse = std::clamp(ctx.liveBassPulse, 0.0f, 1.0f);
    const float comboPulse = std::clamp(comboPulseTimerSec_ / 0.22f, 0.0f, 1.0f);
    const bool pipActive = youtubePipActive_ || ctx.youtubePipActive;

    // -------------------------------------------------------------------------
    // 1. Top-Left: Score + Animated Combo Multiplier Badge (non-interactive)
    //    Hidden in Cinematic minimal-HUD mode.
    // -------------------------------------------------------------------------
    if (!modeCfg.isMinimalHud) {
        const float badgeW = std::min(UIManager::dp(ctx, 272.0f), ctx.viewportWidth * 0.27f);
        const float badgeH = std::max(UIManager::dp(ctx, 102.0f), 84.0f);
        const ImU32 scoreBorder = s.isOverdrive ? prismaticColorU32(ctx.elapsedTimeSec, 240) : kCyanCol;

        if (UIManager::beginNeonPanel("##HudScorePanel",
                                      ImVec2(pad, pad),
                                      ImVec2(badgeW, badgeH),
                                      ImVec2(0.0f, 0.0f),
                                      kPassiveHudFlags,
                                      ctx,
                                      false,
                                      scoreBorder)) {
            char scoreDigits[32];
            formatUintCommas(s.score, scoreDigits, sizeof(scoreDigits));

            ImGui::TextColored(ImVec4(0.68f, 0.80f, 0.96f, 0.90f), "SCORE");
            ImGui::SameLine();
            char multBuf[32];
            if (s.isOverdrive) {
                std::snprintf(multBuf, sizeof(multBuf), "x%u  OVERDRIVE", static_cast<unsigned int>(s.multiplier));
            } else {
                std::snprintf(multBuf, sizeof(multBuf), "x%u", static_cast<unsigned int>(s.multiplier));
            }

            // Beat-pulsed multiplier badge drawn right-aligned in the top-left panel
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 winPos = ImGui::GetWindowPos();
            const float pulseScale = 1.0f + 0.14f * bassPulse + 0.22f * comboPulse;
            const float chipW = UIManager::dp(ctx, s.isOverdrive ? 116.0f : 56.0f) * pulseScale;
            const float chipH = UIManager::dp(ctx, 26.0f) * (1.0f + 0.10f * comboPulse);
            const ImVec2 chipP1(winPos.x + badgeW - UIManager::dp(ctx, 10.0f),
                                winPos.y + UIManager::dp(ctx, 8.0f) + chipH);
            const ImVec2 chipP0(chipP1.x - chipW, winPos.y + UIManager::dp(ctx, 8.0f));
            const ImU32 chipFill = s.isOverdrive ? IM_COL32(75, 48, 8, 220) : IM_COL32(55, 8, 42, 215);
            const ImU32 chipBorder = s.isOverdrive ? kGoldCol : kMagentaCol;
            UIManager::drawChamferedRect(draw, chipP0, chipP1, UIManager::dp(ctx, 6.0f), chipFill, chipBorder, 1.4f);

            ImFont* font = ImGui::GetFont();
            const float badgeFontSz = ImGui::GetFontSize() * (s.isOverdrive ? 0.92f : 1.05f);
            const ImVec2 txtSz = font->CalcTextSizeA(badgeFontSz, 1000.0f, 0.0f, multBuf);
            draw->AddText(font,
                          badgeFontSz,
                          ImVec2(chipP0.x + (chipW - txtSz.x) * 0.5f,
                                 chipP0.y + (chipH - txtSz.y) * 0.5f),
                          s.isOverdrive ? IM_COL32(255, 225, 70, 255) : IM_COL32(255, 110, 200, 255),
                          multBuf);

            // Large Score Value + Streak line
            char scoreLine[48];
            std::snprintf(scoreLine, sizeof(scoreLine), "%s", scoreDigits);
            ImGui::SetWindowFontScale(1.38f);
            ImGui::TextColored(s.isOverdrive ? prismaticColorVec(ctx.elapsedTimeSec) : ImVec4(0.0f, 0.941f, 1.0f, 1.0f),
                               "%s",
                               scoreLine);
            ImGui::SetWindowFontScale(1.0f);

            char streakBuf[48];
            std::snprintf(streakBuf, sizeof(streakBuf), "STREAK: %u", static_cast<unsigned int>(s.combo));
            ImGui::TextColored(s.isOverdrive ? ImVec4(1.0f, 0.86f, 0.25f, 1.0f) : ImVec4(0.86f, 0.92f, 1.0f, 0.92f),
                               "%s",
                               streakBuf);
        }
        UIManager::endNeonPanel();
    }

    // -------------------------------------------------------------------------
    // 2. Top-Center: Slim Song Progress + Mode-Aware Shield Bar + Track Title
    //    (non-interactive pass-through)
    // -------------------------------------------------------------------------
    {
        const float centerW = std::min(UIManager::dp(ctx, modeCfg.isMinimalHud ? 300.0f : 390.0f),
                                       ctx.viewportWidth * (pipActive ? 0.34f : 0.40f));
        const float centerH = std::max(UIManager::dp(ctx, modeCfg.isMinimalHud ? 62.0f : 92.0f),
                                       modeCfg.isMinimalHud ? 58.0f : 80.0f);
        const float centerX = pipActive ? (ctx.viewportWidth * 0.44f) : (ctx.viewportWidth * 0.5f);

        if (UIManager::beginNeonPanel("##HudTopCenter",
                                      ImVec2(centerX, pad),
                                      ImVec2(centerW, centerH),
                                      ImVec2(0.5f, 0.0f),
                                      kPassiveHudFlags,
                                      ctx,
                                      false,
                                      kCyanCol)) {
            const double curSec = (ctx.raceScore != nullptr) ? s.elapsedSec : ctx.trackPlaybackSec;
            const double totSec = (s.trackDurationSec > 0.0) ? s.trackDurationSec : ctx.trackDurationSec;
            const float progress01 = (totSec > 0.0)
                                         ? std::clamp(static_cast<float>(curSec / totSec), 0.0f, 1.0f)
                                         : 0.0f;

            const int curSecI = std::max(0, static_cast<int>(curSec));
            const int totSecI = std::max(0, static_cast<int>(totSec));
            const char* rawTitle = ctx.selectedTrackTitle.empty() ? "Neon Velocity" : ctx.selectedTrackTitle.c_str();
            char titleLine[96];
            if (ctx.trackLoading) {
                std::snprintf(titleLine, sizeof(titleLine), "LOADING  %.30s...", rawTitle);
            } else {
                std::snprintf(titleLine,
                              sizeof(titleLine),
                              "%.28s   %d:%02d / %d:%02d",
                              rawTitle,
                              curSecI / 60,
                              curSecI % 60,
                              totSecI / 60,
                              totSecI % 60);
            }
            ImGui::TextColored(ImVec4(0.92f, 0.96f, 1.0f, 0.96f), "%s", titleLine);

            const float barW = ImGui::GetContentRegionAvail().x;
            UIManager::drawNeonProgressBar(progress01,
                                           ImVec2(barW, UIManager::dp(ctx, 7.0f)),
                                           IM_COL32(0, 240, 255, 240),
                                           IM_COL32(255, 0, 127, 240),
                                           nullptr);

            if (!modeCfg.isMinimalHud) {
                if (modeCfg.id == RaceModeId::Standard) {
                    char shieldTxt[48];
                    const float sh = std::clamp(s.shieldEnergy, 0.0f, 1.0f);
                    std::snprintf(shieldTxt, sizeof(shieldTxt), "SHIELD  %.0f%%", sh * 100.0f);
                    const ImU32 colL = (sh > 0.30f) ? IM_COL32(25, 235, 160, 235) : IM_COL32(255, 45, 55, 245);
                    const ImU32 colR = (sh > 0.30f) ? IM_COL32(0, 210, 255, 235) : IM_COL32(255, 140, 40, 245);
                    UIManager::drawNeonProgressBar(sh,
                                                   ImVec2(barW, UIManager::dp(ctx, 16.0f)),
                                                   colL,
                                                   colR,
                                                   shieldTxt);
                } else if (modeCfg.id == RaceModeId::Hardcore) {
                    char hcTxt[64];
                    float fill = 1.0f;
                    ImU32 colL = IM_COL32(255, 165, 20, 245);
                    ImU32 colR = IM_COL32(255, 220, 60, 245);
                    if (s.shieldEnergy >= 0.5f) {
                        std::snprintf(hcTxt, sizeof(hcTxt), "1-HIT SHIELD READY");
                    } else {
                        const uint32_t target =
                            (s.hardcoreRechargeTarget > 0u) ? s.hardcoreRechargeTarget : 40u;
                        fill = std::clamp(static_cast<float>(s.hardcoreCleanBeats) / static_cast<float>(target),
                                          0.0f,
                                          1.0f);
                        std::snprintf(hcTxt,
                                      sizeof(hcTxt),
                                      "SHIELD DOWN  %u / %u BEATS",
                                      static_cast<unsigned int>(s.hardcoreCleanBeats),
                                      static_cast<unsigned int>(target));
                        colL = IM_COL32(220, 32, 48, 240);
                        colR = IM_COL32(255, 110, 32, 240);
                    }
                    UIManager::drawNeonProgressBar(fill,
                                                   ImVec2(barW, UIManager::dp(ctx, 16.0f)),
                                                   colL,
                                                   colR,
                                                   hcTxt);
                } else if (modeCfg.id == RaceModeId::Zen) {
                    UIManager::drawNeonProgressBar(1.0f,
                                                   ImVec2(barW, UIManager::dp(ctx, 16.0f)),
                                                   IM_COL32(30, 200, 190, 185),
                                                   IM_COL32(80, 240, 210, 185),
                                                   "ZEN  |  NO FAIL");
                }
            } else {
                ImGui::TextColored(ImVec4(0.84f, 0.72f, 1.0f, 0.90f), "CINEMATIC  |  AUTO-PILOT");
            }
        }
        UIManager::endNeonPanel();
    }

    // -------------------------------------------------------------------------
    // 3. Top-Right: Interactive Pause Button (>= 48dp touch target)
    //    Cleanly shifts left when YouTube 200dp PiP overlay is active!
    // -------------------------------------------------------------------------
    const ImVec2 winPad = ImGui::GetStyle().WindowPadding;
    const float pauseW = UIManager::dp(ctx, 64.0f);
    const float pauseH = std::max(minBtnH, UIManager::dp(ctx, 52.0f));
    const float pauseX = pipActive ? std::max(pauseW + pad, ctx.viewportWidth - pad - UIManager::dp(ctx, 216.0f))
                                   : (ctx.viewportWidth - pad);
    const float pauseWinH = pauseH + winPad.y * 2.0f + 2.0f;
    {
        const float winW = pauseW + winPad.x * 2.0f + 2.0f;
        if (UIManager::beginNeonPanel("##HudPauseBtnWin",
                                      ImVec2(pauseX, pad),
                                      ImVec2(winW, pauseWinH),
                                      ImVec2(1.0f, 0.0f),
                                      kHudWindowFlags,
                                      ctx,
                                      true,
                                      kMagentaCol)) {
            if (UIManager::neonButton("||##PauseHud", ImVec2(pauseW, pauseH), false)) {
                ctx.pauseRaceRequested = true;
                ctx.requestScreen(ScreenId::Paused);
            }
        }
        UIManager::endNeonPanel();

        // Keep outer margin around top-right Pause button clean from Split-Tap / Swipe bleed
        const float guardPad = UIManager::dp(ctx, 8.0f);
        ctx.addInteractiveRect(std::max(0.0f, pauseX - winW - guardPad),
                               0.0f,
                               pipActive ? std::min(ctx.viewportWidth, pauseX + guardPad)
                                         : ctx.viewportWidth,
                               pad + pauseWinH + guardPad);
    }

    // -------------------------------------------------------------------------
    // 4. Optional Compact FPS Counter (non-interactive, aligned below Pause button)
    // -------------------------------------------------------------------------
    if (ctx.profile != nullptr && ctx.profile->settings.showFps) {
        const float fpsW = std::max(UIManager::dp(ctx, 160.0f), 148.0f);
        const float fpsH = std::max(UIManager::dp(ctx, 42.0f), 38.0f);
        const float fpsY = pad + pauseWinH + UIManager::dp(ctx, 8.0f);
        if (UIManager::beginNeonPanel("##HudFpsReadout",
                                      ImVec2(pauseX, fpsY),
                                      ImVec2(fpsW, fpsH),
                                      ImVec2(1.0f, 0.0f),
                                      kPassiveHudFlags,
                                      ctx,
                                      false,
                                      IM_COL32(0, 240, 255, 130))) {
            char fpsBuf[48];
            std::snprintf(fpsBuf,
                          sizeof(fpsBuf),
                          "%.0f FPS  %.1f ms",
                          ctx.timingStats.fps,
                          ctx.timingStats.frameTimeMs);
            ImGui::TextColored(ImVec4(0.60f, 0.96f, 0.88f, 0.92f), "%s", fpsBuf);
        }
        UIManager::endNeonPanel();
    }

    // -------------------------------------------------------------------------
    // 5. Center-Lower Transient Hit Feedback (non-interactive, fades cleanly)
    // -------------------------------------------------------------------------
    if (!modeCfg.isMinimalHud && !s.isFailed && !s.isFinished) {
        const bool showOverdriveBanner = (overdriveBannerTimerSec_ > 0.0f);
        const bool showJudgment = (s.judgmentTimerSec > 0.0f && s.latestJudgment != HitJudgment::None);
        if (showOverdriveBanner || showJudgment) {
            const char* label = "";
            ImU32 textCol = IM_COL32(0, 255, 235, 255);
            float alpha = 1.0f;
            float scale = 1.0f;

            if (showOverdriveBanner) {
                label = "OVERDRIVE!";
                alpha = std::clamp(overdriveBannerTimerSec_ * 1.4f, 0.0f, 1.0f);
                textCol = prismaticColorU32(ctx.elapsedTimeSec, static_cast<int>(alpha * 255.0f));
                scale = 1.32f;
            } else {
                alpha = std::clamp(s.judgmentTimerSec / 0.30f, 0.0f, 1.0f);
                const int a = static_cast<int>(alpha * 255.0f);
                if (s.latestJudgment == HitJudgment::Perfect) {
                    label = s.isOverdrive ? "OVERDRIVE!" : "PERFECT";
                    textCol = s.isOverdrive ? IM_COL32(255, 225, 65, a) : IM_COL32(0, 250, 240, a);
                    scale = 1.15f;
                } else if (s.latestJudgment == HitJudgment::Good) {
                    label = "GOOD";
                    textCol = IM_COL32(255, 210, 55, a);
                    scale = 1.05f;
                } else {
                    label = "MISS";
                    textCol = IM_COL32(255, 65, 90, a);
                    scale = 0.96f;
                }
            }

            ImDrawList* fgDraw = ImGui::GetForegroundDrawList();
            ImFont* font = ImGui::GetFont();
            const float fontSize = ImGui::GetFontSize() * 1.75f * scale;
            const ImVec2 txtSz = font->CalcTextSizeA(fontSize, 1000.0f, 0.0f, label);
            const float cx = ctx.viewportWidth * 0.5f;
            const float cy = ctx.viewportHeight * 0.63f - (1.0f - alpha) * UIManager::dp(ctx, 14.0f);

            const int shadowA = static_cast<int>(alpha * 180.0f);
            fgDraw->AddText(font,
                            fontSize,
                            ImVec2(cx - txtSz.x * 0.5f + 2.0f, cy - txtSz.y * 0.5f + 2.0f),
                            IM_COL32(8, 10, 24, shadowA),
                            label);
            fgDraw->AddText(font,
                            fontSize,
                            ImVec2(cx - txtSz.x * 0.5f, cy - txtSz.y * 0.5f),
                            textCol,
                            label);
        }
    }

    // -------------------------------------------------------------------------
    // 6. Bottom Optional: DirectDrag 3-Lane Guide Bar (non-interactive pass-through)
    // -------------------------------------------------------------------------
    const ControlScheme scheme =
        (ctx.profile != nullptr) ? ctx.profile->settings.controlScheme : ControlScheme::Swipe;
    if (scheme == ControlScheme::DirectDrag && !modeCfg.isAutopilot) {
        float barX0 = 0.0f;
        float barX1 = 0.0f;
        float dragTopY = 0.0f;
        InputManager::computeDirectDragBarBounds(
            static_cast<int32_t>(ctx.viewportWidth),
            static_cast<int32_t>(ctx.viewportHeight),
            ctx.densityScale,
            barX0,
            barX1,
            dragTopY);
        const float barW = barX1 - barX0;
        const float barH = UIManager::dp(ctx, 50.0f);
        if (UIManager::beginNeonPanel("##HudDirectDragGuide",
                                      ImVec2((barX0 + barX1) * 0.5f, ctx.viewportHeight - pad),
                                      ImVec2(barW, barH),
                                      ImVec2(0.5f, 1.0f),
                                      kPassiveHudFlags,
                                      ctx,
                                      false,
                                      IM_COL32(0, 240, 255, 140))) {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 winPos = ImGui::GetWindowPos();
            const float third = barW / 3.0f;
            const int32_t lane = std::clamp(ctx.currentPlayerLane, 0, 2);
            const char* laneTags[3] = {"LEFT", "CENTER", "RIGHT"};
            ImFont* font = ImGui::GetFont();
            const float tagFontSize = ImGui::GetFontSize() * 0.90f;

            for (int32_t i = 0; i < 3; ++i) {
                const float xA = winPos.x + static_cast<float>(i) * third + UIManager::dp(ctx, 5.0f);
                const float xB = winPos.x + static_cast<float>(i + 1) * third - UIManager::dp(ctx, 5.0f);
                const float yA = winPos.y + UIManager::dp(ctx, 6.0f);
                const float yB = winPos.y + barH - UIManager::dp(ctx, 6.0f);
                const bool active = (i == lane);
                const ImU32 fill = active ? IM_COL32(255, 0, 127, 135) : IM_COL32(0, 240, 255, 28);
                const ImU32 border = active ? kMagentaCol : IM_COL32(0, 240, 255, 120);
                UIManager::drawChamferedRect(draw,
                                             ImVec2(xA, yA),
                                             ImVec2(xB, yB),
                                             UIManager::dp(ctx, 6.0f),
                                             fill,
                                             border,
                                             active ? 2.0f : 1.2f);
                const ImVec2 sz = font->CalcTextSizeA(tagFontSize, 1000.0f, 0.0f, laneTags[i]);
                draw->AddText(font,
                              tagFontSize,
                              ImVec2((xA + xB - sz.x) * 0.5f, (yA + yB - sz.y) * 0.5f),
                              active ? IM_COL32(255, 255, 255, 245) : IM_COL32(180, 225, 245, 165),
                              laneTags[i]);
            }
        }
        UIManager::endNeonPanel();
    }

    // -------------------------------------------------------------------------
    // 7. Bottom-Left Optional: Interactive TAP BPM Button (YouTube fallback mode)
    // -------------------------------------------------------------------------
    if (ctx.youtubeTapBpmFallback) {
        const float tapW = UIManager::dp(ctx, 172.0f);
        const float tapH = std::max(minBtnH, UIManager::dp(ctx, 54.0f));
        const float winW = tapW + winPad.x * 2.0f + 2.0f;
        const float winH = tapH + winPad.y * 2.0f + 2.0f;
        const ImU32 tapBorder = (tapBpmFlashSec_ > 0.0f) ? kGoldCol : kMagentaCol;

        if (UIManager::beginNeonPanel("##HudTapBpmPanel",
                                      ImVec2(pad, ctx.viewportHeight - pad),
                                      ImVec2(winW, winH),
                                      ImVec2(0.0f, 1.0f),
                                      kHudWindowFlags,
                                      ctx,
                                      true,
                                      tapBorder)) {
            char tapLabel[48];
            std::snprintf(tapLabel, sizeof(tapLabel), "TAP BPM (%.0f)##HudTapBpm", ctx.manualTapBpm);
            const ImVec2 btnPos = ImGui::GetCursorScreenPos();
            const ImVec2 btnAvail = ImGui::GetContentRegionAvail();
            ImGui::InvisibleButton(tapLabel, ImVec2(btnAvail.x, tapH));
            if (ImGui::IsItemActivated()) {
                ctx.triggerTapBpmBeatRequested = true;
                tapBpmFlashSec_ = 0.16f;
            }
            const bool held = ImGui::IsItemActive();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 btnP1(btnPos.x + btnAvail.x, btnPos.y + tapH);
            const ImU32 fill = (held || tapBpmFlashSec_ > 0.0f)
                                   ? IM_COL32(255, 0, 127, 215)
                                   : IM_COL32(36, 12, 58, 225);
            UIManager::drawChamferedRect(draw,
                                         btnPos,
                                         btnP1,
                                         UIManager::dp(ctx, 8.0f),
                                         fill,
                                         held ? IM_COL32(255, 255, 255, 255) : kMagentaCol,
                                         1.8f);
            char visibleTxt[40];
            std::snprintf(visibleTxt, sizeof(visibleTxt), "TAP BPM  %.0f", ctx.manualTapBpm);
            ImFont* font = ImGui::GetFont();
            const ImVec2 sz = font->CalcTextSizeA(ImGui::GetFontSize(), 1000.0f, 0.0f, visibleTxt);
            draw->AddText(font,
                          ImGui::GetFontSize(),
                          ImVec2(btnPos.x + (btnAvail.x - sz.x) * 0.5f,
                                 btnPos.y + (tapH - sz.y) * 0.5f),
                          IM_COL32(255, 255, 255, 255),
                          visibleTxt);
        }
        UIManager::endNeonPanel();
    }
}

}  // namespace neon
