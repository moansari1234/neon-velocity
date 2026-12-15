#include "ui/screens/TitleScreen.hpp"

#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace neon {

void TitleScreen::onEnter(ScreenContext& /*ctx*/) noexcept {
    pulsePhase_ = 0.0f;
}

void TitleScreen::onExit(ScreenContext& /*ctx*/) noexcept {
}

void TitleScreen::setInitProgress(float progress01, const char* statusText) noexcept {
    initProgress01_ = std::isfinite(progress01) ? std::clamp(progress01, 0.0f, 1.0f) : 0.0f;
    if (statusText != nullptr && statusText[0] != '\0') {
        std::snprintf(statusText_.data(), statusText_.size(), "%s", statusText);
    }
    hasExplicitProgress_ = true;
}

void TitleScreen::render(ScreenContext& ctx) {
    pulsePhase_ += std::max(0.0f, ctx.dtSec) * 3.2f;

    const float ctxProg = std::isfinite(ctx.initProgress01)
                              ? std::clamp(ctx.initProgress01, 0.0f, 1.0f)
                              : 0.0f;
    const float effectiveProg = hasExplicitProgress_
                                    ? std::max(ctxProg, initProgress01_)
                                    : ctxProg;
    const bool ready = ctx.initComplete || (effectiveProg >= 0.999f);
    const char* defaultStatus = "Synthesizing Synthwave Audio...";
    const char* status =
        (hasExplicitProgress_ && initProgress01_ > ctxProg && statusText_[0] != '\0')
            ? statusText_.data()
            : ((ctx.initStatusText != nullptr && ctx.initStatusText[0] != '\0')
                   ? ctx.initStatusText
                   : (statusText_[0] != '\0' ? statusText_.data() : defaultStatus));

    const float wave = 0.5f + 0.5f * std::sin(pulsePhase_);
    const float bass = std::isfinite(ctx.liveBassPulse)
                           ? std::clamp(ctx.liveBassPulse, 0.0f, 1.0f)
                           : 0.0f;
    const float glow = std::clamp(0.42f + 0.32f * wave + 0.45f * bass, 0.35f, 1.0f);

    const float w = std::max(1.0f, ctx.viewportWidth);
    const float h = std::max(1.0f, ctx.viewportHeight);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool open = UIManager::beginNeonPanel(
        "##TitleFullscreen",
        ImVec2(0.0f, 0.0f),
        ImVec2(w, h),
        ImVec2(0.0f, 0.0f),
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse,
        ctx,
        true);

    if (open) {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const bool tapped = ImGui::InvisibleButton(
            "##TitleTapTarget",
            ImVec2(std::max(1.0f, avail.x), std::max(1.0f, avail.y)));

        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImFont* font = ImGui::GetFont();
        const float baseFontSize = ImGui::GetFontSize();

        // Top-center pulsing Neon Velocity logo over live 3D highway
        const float logoScale = 2.45f + 0.14f * glow;
        const float logoFontSize = baseFontSize * logoScale;
        const char* titleText = "NEON VELOCITY";
        const ImVec2 titleSize = font->CalcTextSizeA(logoFontSize, 4096.0f, 0.0f, titleText);
        const ImVec2 titlePos((w - titleSize.x) * 0.5f, h * 0.14f);

        const auto glowAlpha = static_cast<uint8_t>(std::clamp(glow * 145.0f, 35.0f, 165.0f));
        const ImU32 magGlow = IM_COL32(255, 0, 127, glowAlpha);
        const ImU32 cyanGlow = IM_COL32(0, 240, 255, glowAlpha);

        draw->AddText(font,
                      logoFontSize,
                      ImVec2(titlePos.x - UIManager::dp(ctx, 2.0f), titlePos.y),
                      magGlow,
                      titleText);
        draw->AddText(font,
                      logoFontSize,
                      ImVec2(titlePos.x + UIManager::dp(ctx, 2.0f), titlePos.y),
                      cyanGlow,
                      titleText);
        draw->AddText(font, logoFontSize, titlePos, IM_COL32(246, 252, 255, 255), titleText);

        // Speed accent bars flanking the logo
        const float barY = titlePos.y + titleSize.y + UIManager::dp(ctx, 6.0f);
        const float halfSpan = std::min(w * 0.42f, titleSize.x * 0.56f + UIManager::dp(ctx, 28.0f));
        draw->AddRectFilledMultiColor(
            ImVec2(w * 0.5f - halfSpan, barY),
            ImVec2(w * 0.5f, barY + UIManager::dp(ctx, 3.0f)),
            IM_COL32(255, 0, 127, 30),
            IM_COL32(0, 240, 255, static_cast<int>(180.0f + 70.0f * glow)),
            IM_COL32(0, 240, 255, static_cast<int>(180.0f + 70.0f * glow)),
            IM_COL32(255, 0, 127, 30));
        draw->AddRectFilledMultiColor(
            ImVec2(w * 0.5f, barY),
            ImVec2(w * 0.5f + halfSpan, barY + UIManager::dp(ctx, 3.0f)),
            IM_COL32(0, 240, 255, static_cast<int>(180.0f + 70.0f * glow)),
            IM_COL32(255, 0, 127, 30),
            IM_COL32(255, 0, 127, 30),
            IM_COL32(0, 240, 255, static_cast<int>(180.0f + 70.0f * glow)));

        const char* subText = "SYNTHWAVE RHYTHM RACER";
        const float subFontSize = baseFontSize * 1.12f;
        const ImVec2 subSize = font->CalcTextSizeA(subFontSize, 2048.0f, 0.0f, subText);
        draw->AddText(font,
                      subFontSize,
                      ImVec2((w - subSize.x) * 0.5f, barY + UIManager::dp(ctx, 10.0f)),
                      IM_COL32(0, 240, 255, 235),
                      subText);

        // Lower-center translucent status / call-to-action card
        const float cardW = std::min(UIManager::dp(ctx, 430.0f), w * 0.86f);
        const float cardH = std::max(UIManager::touchMinHeight(ctx) + UIManager::dp(ctx, 30.0f),
                                     UIManager::dp(ctx, 84.0f));
        const ImVec2 cp0((w - cardW) * 0.5f, h * 0.77f - cardH * 0.5f);
        const ImVec2 cp1(cp0.x + cardW, cp0.y + cardH);
        const auto borderAlpha = static_cast<uint8_t>(std::clamp(140.0f + 115.0f * glow, 140.0f, 255.0f));
        const ImU32 cardBorder = ready ? IM_COL32(0, 240, 255, borderAlpha)
                                       : IM_COL32(255, 0, 127, borderAlpha);

        UIManager::drawChamferedRect(draw,
                                   cp0,
                                   cp1,
                                   UIManager::dp(ctx, 11.0f),
                                   IM_COL32(10, 11, 24, 212),
                                   cardBorder,
                                   UIManager::dp(ctx, 1.5f));

        if (!ready) {
            const ImVec2 stSize = font->CalcTextSizeA(baseFontSize, cardW - UIManager::dp(ctx, 24.0f), 0.0f, status);
            draw->AddText(font,
                          baseFontSize,
                          ImVec2(cp0.x + (cardW - stSize.x) * 0.5f, cp0.y + UIManager::dp(ctx, 14.0f)),
                          IM_COL32(230, 240, 255, 245),
                          status);

            const float barW = cardW - UIManager::dp(ctx, 44.0f);
            const float barH = UIManager::dp(ctx, 20.0f);
            const ImVec2 bp0(cp0.x + UIManager::dp(ctx, 22.0f), cp1.y - barH - UIManager::dp(ctx, 14.0f));
            const ImVec2 bp1(bp0.x + barW, bp0.y + barH);
            UIManager::drawChamferedRect(draw,
                                       bp0,
                                       bp1,
                                       UIManager::dp(ctx, 4.0f),
                                       IM_COL32(8, 10, 22, 230),
                                       IM_COL32(0, 240, 255, 165),
                                       1.2f);

            const float fillW = std::max(0.0f, (barW - 4.0f) * effectiveProg);
            if (fillW > 1.5f) {
                draw->AddRectFilledMultiColor(
                    ImVec2(bp0.x + 2.0f, bp0.y + 2.0f),
                    ImVec2(bp0.x + 2.0f + fillW, bp1.y - 2.0f),
                    IM_COL32(255, 0, 127, 235),
                    IM_COL32(0, 240, 255, 245),
                    IM_COL32(0, 240, 255, 245),
                    IM_COL32(255, 0, 127, 235));
            }
            char pctBuf[24];
            std::snprintf(pctBuf, sizeof(pctBuf), "%.0f%%", effectiveProg * 100.0f);
            const ImVec2 pctSize = ImGui::CalcTextSize(pctBuf);
            draw->AddText(ImVec2(bp0.x + (barW - pctSize.x) * 0.5f, bp0.y + (barH - pctSize.y) * 0.5f),
                          IM_COL32(248, 252, 255, 255),
                          pctBuf);
        } else {
            const char* promptText = "TAP ANYWHERE TO DRIVE";
            const float promptSize = baseFontSize * 1.28f;
            const ImVec2 prSize = font->CalcTextSizeA(promptSize, cardW, 0.0f, promptText);
            const auto textAlpha = static_cast<uint8_t>(std::clamp(165.0f + 90.0f * glow, 165.0f, 255.0f));
            draw->AddText(font,
                          promptSize,
                          ImVec2(cp0.x + (cardW - prSize.x) * 0.5f,
                                 cp0.y + (cardH - prSize.y) * 0.36f),
                          IM_COL32(255, 255, 255, textAlpha),
                          promptText);

            const char* hintText = "AUDIO ENGINE READY  |  TOUCH TO ENTER";
            const float hintScale = baseFontSize * 0.88f;
            const ImVec2 hSize = font->CalcTextSizeA(hintScale, cardW, 0.0f, hintText);
            draw->AddText(font,
                          hintScale,
                          ImVec2(cp0.x + (cardW - hSize.x) * 0.5f,
                                 cp1.y - hSize.y - UIManager::dp(ctx, 11.0f)),
                          IM_COL32(0, 240, 255, 215),
                          hintText);

            if (tapped || ImGui::IsMouseClicked(0)) {
                ctx.requestScreen(ScreenId::MainMenu);
            }
        }
    }
    UIManager::endNeonPanel();
    ImGui::PopStyleVar();
}

}  // namespace neon
