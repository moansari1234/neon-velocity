#include "ui/screens/MainMenuScreen.hpp"

#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "progression/ProgressionSystem.hpp"
#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace neon {

namespace {

bool drawMenuCard(const char* id,
                  const char* title,
                  const char* subtitle,
                  const ImVec2& size,
                  bool primary,
                  float chamferPx) noexcept {
    const bool clicked = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();

    ImU32 fillCol = IM_COL32(16, 20, 46, 224);
    ImU32 borderCol = IM_COL32(0, 240, 255, 205);
    ImU32 accentBar = IM_COL32(0, 240, 255, 230);
    ImU32 subCol = IM_COL32(165, 215, 240, 230);

    if (primary) {
        fillCol = held ? IM_COL32(0, 130, 165, 240)
                       : (hovered ? IM_COL32(124, 16, 102, 238) : IM_COL32(72, 12, 82, 228));
        borderCol = held ? IM_COL32(0, 248, 255, 255) : IM_COL32(255, 0, 127, 245);
        accentBar = IM_COL32(0, 240, 255, 250);
        subCol = IM_COL32(255, 195, 230, 240);
    } else if (held) {
        fillCol = IM_COL32(84, 16, 78, 238);
        borderCol = IM_COL32(255, 0, 127, 255);
        accentBar = IM_COL32(255, 0, 127, 250);
    } else if (hovered) {
        fillCol = IM_COL32(30, 38, 84, 234);
        borderCol = IM_COL32(0, 252, 255, 255);
    }

    UIManager::drawChamferedRect(draw, p0, p1, chamferPx, fillCol, borderCol, held ? 2.2f : 1.7f);

    // Left neon accent stripe
    draw->AddRectFilled(
        ImVec2(p0.x + chamferPx * 0.55f, p0.y + 8.0f),
        ImVec2(p0.x + chamferPx * 0.55f + 4.0f, p1.y - 8.0f),
        accentBar,
        1.5f);

    ImFont* font = ImGui::GetFont();
    const float baseSize = ImGui::GetFontSize();
    const float titleSizePx = baseSize * 1.32f;
    const float subSizePx = baseSize * 0.88f;

    const ImVec2 tSize = font->CalcTextSizeA(titleSizePx, size.x - 24.0f, 0.0f, title);
    const ImVec2 sSize = font->CalcTextSizeA(subSizePx, size.x - 24.0f, 0.0f, subtitle);
    const float totalTextH = tSize.y + sSize.y + 4.0f;
    const float startY = p0.y + (size.y - totalTextH) * 0.5f;
    const float textX = p0.x + chamferPx * 0.55f + 16.0f;

    draw->AddText(font, titleSizePx, ImVec2(textX + 1.0f, startY + 1.0f), IM_COL32(4, 6, 14, 190), title);
    draw->AddText(font, titleSizePx, ImVec2(textX, startY), IM_COL32(246, 252, 255, 255), title);
    draw->AddText(font, subSizePx, ImVec2(textX, startY + tSize.y + 4.0f), subCol, subtitle);

    return clicked;
}

}  // namespace

void MainMenuScreen::onEnter(ScreenContext& ctx) noexcept {
    if (ctx.profile != nullptr) {
        if (const auto v = Catalog::findVehicleByStringId(ctx.profile->equipped.vehicleId)) {
            ctx.previewVehicleId = *v;
        }
        if (const auto m = Catalog::findMapByStringId(ctx.profile->equipped.mapId)) {
            ctx.previewMapId = *m;
        }
        if (const auto p = Catalog::findPaletteByStringId(ctx.profile->equipped.paletteId)) {
            ctx.previewPaletteId = *p;
        }
        ctx.previewLoadoutChanged = true;
    }
}

void MainMenuScreen::onExit(ScreenContext& /*ctx*/) noexcept {
}

void MainMenuScreen::render(ScreenContext& ctx) {
    const float w = std::max(1.0f, ctx.viewportWidth);
    const float h = std::max(1.0f, ctx.viewportHeight);
    const float margin = UIManager::dp(ctx, 14.0f);

    const uint32_t level = (ctx.profile != nullptr) ? std::max<uint32_t>(1u, ctx.profile->level) : 1u;
    const uint64_t xp = (ctx.profile != nullptr) ? ctx.profile->xp : 0ull;
    const uint64_t credits = (ctx.profile != nullptr) ? ctx.profile->credits : 0ull;
    const uint64_t xpReq = std::max<uint64_t>(1ull, ProgressionSystem::xpRequiredForLevel(level));
    const float xpFrac = std::clamp(static_cast<float>(xp) / static_cast<float>(xpReq), 0.0f, 1.0f);
    const char* milestone = ProgressionSystem::milestoneTitleForLevel(level);

    // 1. Top Status Bar: Driver Level + Milestone Title Badge, Glowing XP Bar, Beat Credits
    const float topBarH = std::max(UIManager::touchMinHeight(ctx) + UIManager::dp(ctx, 14.0f),
                                   UIManager::dp(ctx, 64.0f));
    const float barW = std::max(UIManager::dp(ctx, 280.0f), w - margin * 2.0f);

    if (UIManager::beginNeonPanel("##MainMenuTopBar",
                                  ImVec2(margin, margin),
                                  ImVec2(barW, topBarH),
                                  ImVec2(0.0f, 0.0f),
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
                                  ctx,
                                  true,
                                  IM_COL32(0, 240, 255, 220))) {
        char levelBuf[64];
        std::snprintf(levelBuf, sizeof(levelBuf), "LV %u  |  %s", level, milestone ? milestone : "Rookie");
        const float badgeY = UIManager::dp(ctx, 8.0f);
        ImGui::SetCursorPos(ImVec2(UIManager::dp(ctx, 14.0f), badgeY));
        ImGui::TextColored(ImVec4(0.0f, 0.941f, 1.0f, 1.0f), "%s", levelBuf);

        // Glowing XP bar directly underneath level badge on left-center
        const float xpBarW = std::clamp(barW * 0.36f, UIManager::dp(ctx, 140.0f), UIManager::dp(ctx, 320.0f));
        const float xpBarH = UIManager::dp(ctx, 18.0f);
        char xpTxt[64];
        std::snprintf(xpTxt, sizeof(xpTxt), "XP %llu / %llu",
                      static_cast<unsigned long long>(xp),
                      static_cast<unsigned long long>(xpReq));
        ImGui::SetCursorPos(ImVec2(UIManager::dp(ctx, 14.0f), badgeY + ImGui::GetTextLineHeight() + UIManager::dp(ctx, 5.0f)));
        UIManager::drawNeonProgressBar(
            xpFrac,
            ImVec2(xpBarW, xpBarH),
            IM_COL32(255, 0, 127, 235),
            IM_COL32(0, 240, 255, 245),
            xpTxt);

        // Center title branding
        const char* brand = "NEON VELOCITY";
        const ImVec2 brandSize = ImGui::CalcTextSize(brand);
        ImGui::SetCursorPos(ImVec2((barW - brandSize.x) * 0.52f, (topBarH - brandSize.y) * 0.5f));
        ImGui::TextColored(ImVec4(0.96f, 0.98f, 1.0f, 0.95f), "%s", brand);

        // Right Beat Credits readout
        char credBuf[48];
        std::snprintf(credBuf, sizeof(credBuf), "%llu BEAT CREDITS", static_cast<unsigned long long>(credits));
        const ImVec2 credSize = ImGui::CalcTextSize(credBuf);
        ImGui::SetCursorPos(ImVec2(barW - credSize.x - UIManager::dp(ctx, 18.0f),
                                   (topBarH - credSize.y) * 0.5f));
        ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.16f, 1.0f), "%s", credBuf);
    }
    UIManager::endNeonPanel();

    // 2. Bottom Equipped Loadout & Track Summary Chip
    const float chipH = std::max(UIManager::dp(ctx, 42.0f), ImGui::GetTextLineHeight() + UIManager::dp(ctx, 20.0f));
    const float chipY = h - margin - chipH;
    if (UIManager::beginNeonPanel("##MainMenuLoadoutChip",
                                  ImVec2(margin, chipY),
                                  ImVec2(barW, chipH),
                                  ImVec2(0.0f, 0.0f),
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
                                  ctx,
                                  false,
                                  IM_COL32(255, 0, 127, 175))) {
        const VehicleSpec& vSpec = Catalog::vehicle(ctx.previewVehicleId);
        const MapSpec& mSpec = Catalog::map(ctx.previewMapId);
        const PaletteSpec& pSpec = Catalog::palette(ctx.previewPaletteId);
        const RaceModeConfig modeCfg = getRaceModeConfig(ctx.selectedRaceMode);

        char summary[224];
        std::snprintf(summary,
                      sizeof(summary),
                      "LOADOUT: %s  |  %s  |  %s  |  MODE: %s  |  TRACK: %s (%.0f BPM)",
                      vSpec.displayName,
                      mSpec.displayName,
                      pSpec.displayName,
                      modeCfg.name,
                      ctx.selectedTrackTitle.empty() ? "Neon Horizon" : ctx.selectedTrackTitle.c_str(),
                      ctx.activeTrackBpm);
        const ImVec2 textSize = ImGui::CalcTextSize(summary);
        ImGui::SetCursorPos(ImVec2(UIManager::dp(ctx, 14.0f), (chipH - textSize.y) * 0.5f));
        ImGui::TextColored(ImVec4(0.82f, 0.94f, 1.0f, 0.96f), "%s", summary);
    }
    UIManager::endNeonPanel();

    // 3. 2x2 Neon Menu Cards (centered cleanly over the live 3D background)
    const float midTop = margin + topBarH + UIManager::dp(ctx, 12.0f);
    const float midBot = chipY - UIManager::dp(ctx, 12.0f);
    const float midAvailH = std::max(UIManager::touchMinHeight(ctx) * 2.1f, midBot - midTop);

    const float gap = UIManager::dp(ctx, 14.0f);
    const float cardW = std::clamp(UIManager::dp(ctx, 250.0f),
                                   UIManager::dp(ctx, 170.0f),
                                   (barW - gap * 3.0f) * 0.46f);
    const float cardH = std::clamp(midAvailH * 0.44f,
                                   UIManager::touchMinHeight(ctx),
                                   UIManager::dp(ctx, 92.0f));
    const float gridW = cardW * 2.0f + gap + UIManager::dp(ctx, 24.0f);
    const float gridH = cardH * 2.0f + gap + UIManager::dp(ctx, 24.0f);
    const float gridCenterY = midTop + midAvailH * 0.5f;
    const float chamferPx = UIManager::dp(ctx, 10.0f);

    if (UIManager::beginNeonPanel("##MainMenuCards",
                                  ImVec2(w * 0.5f, gridCenterY),
                                  ImVec2(gridW, gridH),
                                  ImVec2(0.5f, 0.5f),
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
                                  ctx,
                                  true,
                                  IM_COL32(0, 240, 255, 195))) {
        const float padX = UIManager::dp(ctx, 12.0f);
        const float padY = UIManager::dp(ctx, 12.0f);

        ImGui::SetCursorPos(ImVec2(padX, padY));
        if (drawMenuCard("##CardPlay",
                         "PLAY",
                         "Music Hub  |  Built-In, Local & YouTube",
                         ImVec2(cardW, cardH),
                         true,
                         chamferPx)) {
            ctx.requestScreen(ScreenId::MusicHub);
        }

        ImGui::SetCursorPos(ImVec2(padX + cardW + gap, padY));
        if (drawMenuCard("##CardGarage",
                         "GARAGE",
                         "3D Turntable  |  Cars, Paint & Palettes",
                         ImVec2(cardW, cardH),
                         false,
                         chamferPx)) {
            ctx.requestScreen(ScreenId::Garage);
        }

        ImGui::SetCursorPos(ImVec2(padX, padY + cardH + gap));
        if (drawMenuCard("##CardMapMode",
                         "MAPS & MODES",
                         "5 Synth Worlds  |  4 Race Modes",
                         ImVec2(cardW, cardH),
                         false,
                         chamferPx)) {
            ctx.requestScreen(ScreenId::MapMode);
        }

        ImGui::SetCursorPos(ImVec2(padX + cardW + gap, padY + cardH + gap));
        if (drawMenuCard("##CardSettings",
                         "SETTINGS",
                         "Controls, Latency, Audio & Graphics",
                         ImVec2(cardW, cardH),
                         false,
                         chamferPx)) {
            ctx.settingsReturnScreen = ScreenId::MainMenu;
            ctx.requestScreen(ScreenId::Settings);
        }
    }
    UIManager::endNeonPanel();
}

}  // namespace neon
