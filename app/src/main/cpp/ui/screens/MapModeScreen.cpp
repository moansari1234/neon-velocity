#include "ui/screens/MapModeScreen.hpp"

#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "progression/ProgressionSystem.hpp"
#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace neon {

namespace {

const char* modeRuleSummary(RaceModeId mode) noexcept {
    switch (mode) {
        case RaceModeId::Standard:
            return "100% Shield (-25% hit, +2% orb)";
        case RaceModeId::Zen:
            return "No Obstacles  |  No Fail";
        case RaceModeId::Hardcore:
            return "1-Hit Shield (40 clean beats)";
        case RaceModeId::Cinematic:
            return "Auto-Pilot  |  Dynamic Cams";
    }
    return "";
}

}  // namespace

void MapModeScreen::onEnter(ScreenContext& ctx) noexcept {
    if (ctx.profile != nullptr) {
        if (const auto m = Catalog::findMapByStringId(ctx.profile->equipped.mapId)) {
            ctx.previewMapId = *m;
        }
        ctx.previewLoadoutChanged = true;
    }
}

void MapModeScreen::onExit(ScreenContext& ctx) noexcept {
    if (ctx.requestedNextScreen != ScreenId::Playing && ctx.profile != nullptr) {
        if (const auto m = Catalog::findMapByStringId(ctx.profile->equipped.mapId)) {
            ctx.previewMapId = *m;
            ctx.previewLoadoutChanged = true;
        }
    }
}

void MapModeScreen::render(ScreenContext& ctx) {
    UIManager::drawBackHeader(ctx, "MAPS & RACE MODES", ScreenId::MainMenu);

    const float w = std::max(1.0f, ctx.viewportWidth);
    const float h = std::max(1.0f, ctx.viewportHeight);
    const float margin = UIManager::dp(ctx, 14.0f);
    const float bodyTop = UIManager::dp(ctx, 88.0f);
    const float bodyW = std::max(UIManager::dp(ctx, 320.0f), w - margin * 2.0f);
    const float bodyH = std::max(UIManager::dp(ctx, 220.0f), h - bodyTop - margin);
    const float btnH = UIManager::touchMinHeight(ctx);

    if (UIManager::beginNeonPanel("##MapModePanel",
                                  ImVec2(margin, bodyTop),
                                  ImVec2(bodyW, bodyH),
                                  ImVec2(0.0f, 0.0f),
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
                                  ctx,
                                  true,
                                  IM_COL32(0, 240, 255, 205))) {
        const float innerW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
        const float innerH = std::max(120.0f, ImGui::GetContentRegionAvail().y);
        const float startBtnH = std::max(btnH, UIManager::dp(ctx, 50.0f));
        const float footerReserve = startBtnH + UIManager::dp(ctx, 8.0f);
        const float scrollAreaH = std::max(UIManager::dp(ctx, 100.0f), innerH - footerReserve);

        if (ImGui::BeginChild("##MapModeScrollArea", ImVec2(innerW, scrollAreaH), false)) {
            const float availW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
            const float mapStripH = std::max(UIManager::dp(ctx, 126.0f), scrollAreaH * 0.54f);

            // 1. Horizontal Swipeable/Scrollable Map Preview Cards
            UIManager::drawNeonHeading("SELECT WORLD (TAP TO PREVIEW LIVE IN 3D)");

            if (ImGui::BeginChild("##MapCardsScroll",
                                  ImVec2(availW, mapStripH),
                                  false,
                                  ImGuiWindowFlags_HorizontalScrollbar)) {
                if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                    ImGui::IsMouseDragging(0, 6.0f)) {
                    ImGui::SetScrollX(ImGui::GetScrollX() - ImGui::GetIO().MouseDelta.x);
                }

                const auto& maps = Catalog::maps();
                const float cardW = std::clamp(UIManager::dp(ctx, 232.0f),
                                               UIManager::dp(ctx, 188.0f),
                                               UIManager::dp(ctx, 280.0f));
                const float scrollbarH = ImGui::GetStyle().ScrollbarSize;
                const float cardH = std::max(UIManager::dp(ctx, 104.0f),
                                             mapStripH - scrollbarH - UIManager::dp(ctx, 6.0f));
                const float cardGap = UIManager::dp(ctx, 12.0f);
                const float chamfer = UIManager::dp(ctx, 9.0f);
                ImDrawList* draw = ImGui::GetWindowDrawList();

                for (std::size_t i = 0; i < maps.size(); ++i) {
                    const MapSpec& spec = maps[i];
                    const bool unlocked = (ctx.profile != nullptr)
                                              ? ProgressionSystem::isMapUnlocked(*ctx.profile, spec.id)
                                              : (spec.unlockCost == 0u);
                    const bool equipped =
                        (ctx.profile != nullptr) && (ctx.profile->equipped.mapId == spec.stringId);
                    const bool previewing = (ctx.previewMapId == spec.id);

                    ImGui::PushID(static_cast<int>(i));
                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                    const ImVec2 p1(p0.x + cardW, p0.y + cardH);

                    const ImU32 fillCol = previewing ? IM_COL32(34, 18, 66, 230) : IM_COL32(14, 16, 36, 215);
                    const ImU32 borderCol = previewing ? IM_COL32(255, 0, 127, 245)
                                                       : (unlocked ? IM_COL32(0, 240, 255, 175)
                                                                   : IM_COL32(140, 150, 180, 140));
                    UIManager::drawChamferedRect(
                        draw, p0, p1, chamfer, fillCol, borderCol, previewing ? 2.0f : 1.3f);

                    const float hitH = unlocked
                                           ? cardH
                                           : std::max(UIManager::dp(ctx, 42.0f),
                                                      cardH - btnH - UIManager::dp(ctx, 12.0f));
                    if (ImGui::InvisibleButton("##SelectMapCard", ImVec2(cardW, hitH))) {
                        ctx.previewMapId = spec.id;
                        ctx.previewLoadoutChanged = true;
                    }

                    const float padX = UIManager::dp(ctx, 12.0f);
                    draw->AddText(ImVec2(p0.x + padX, p0.y + UIManager::dp(ctx, 8.0f)),
                                  previewing ? IM_COL32(255, 220, 245, 255) : IM_COL32(242, 248, 255, 255),
                                  spec.displayName);

                    ImGui::SetCursorScreenPos(
                        ImVec2(p0.x + padX, p0.y + UIManager::dp(ctx, 10.0f) + ImGui::GetTextLineHeight()));
                    ImGui::PushTextWrapPos(p1.x - padX);
                    ImGui::TextColored(ImVec4(0.74f, 0.86f, 0.96f, 0.90f), "%s", spec.description);
                    ImGui::PopTextWrapPos();

                    if (!unlocked) {
                        const float unlockBtnY = p1.y - btnH - UIManager::dp(ctx, 8.0f);
                        char unlockLbl[48];
                        std::snprintf(unlockLbl, sizeof(unlockLbl), "UNLOCK %u CR", spec.unlockCost);
                        const bool canAfford =
                            (ctx.profile != nullptr) && (ctx.profile->credits >= spec.unlockCost);
                        ImGui::SetCursorScreenPos(ImVec2(p0.x + padX, unlockBtnY));
                        if (UIManager::neonButton(unlockLbl,
                                                  ImVec2(cardW - padX * 2.0f, btnH),
                                                  true,
                                                  canAfford)) {
                            if (ProgressionSystem::unlockMap(*ctx.profile, spec.id)) {
                                ProgressionSystem::equipMap(*ctx.profile, spec.id);
                                ctx.previewMapId = spec.id;
                                ctx.previewLoadoutChanged = true;
                                ctx.saveProfileRequested = true;
                            }
                        }
                    } else {
                        const char* badge = equipped ? (previewing ? "EQUIPPED  |  ACTIVE" : "EQUIPPED")
                                                     : (previewing ? "SELECTED FOR RACE" : "UNLOCKED");
                        const ImU32 badgeCol = previewing ? IM_COL32(0, 240, 255, 245)
                                                          : IM_COL32(120, 255, 185, 225);
                        draw->AddText(
                            ImVec2(p0.x + padX, p1.y - ImGui::GetTextLineHeight() - UIManager::dp(ctx, 8.0f)),
                            badgeCol,
                            badge);
                    }

                    ImGui::SetCursorScreenPos(ImVec2(p1.x, p0.y));
                    ImGui::Dummy(ImVec2(cardGap, cardH));
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();

            ImGui::Spacing();

            // 2. 4-Way Race Mode Toggle Pills
            UIManager::drawNeonHeading("RACE MODE");

            const float modeGap = UIManager::dp(ctx, 10.0f);
            const float modeW = (availW - modeGap * 3.0f) / 4.0f;
            const float modeH = std::max(btnH + UIManager::dp(ctx, 14.0f), UIManager::dp(ctx, 64.0f));
            const float modeChamfer = UIManager::dp(ctx, 8.0f);
            const ImVec2 modeStart = ImGui::GetCursorScreenPos();
            ImDrawList* draw = ImGui::GetWindowDrawList();

            for (std::size_t m = 0; m < kRaceModeCount; ++m) {
                const RaceModeConfig cfg = getRaceModeConfig(raceModeFromIndex(m));
                const bool selected = (ctx.selectedRaceMode == cfg.id);

                ImGui::PushID(static_cast<int>(m));
                const ImVec2 mp0(modeStart.x + static_cast<float>(m) * (modeW + modeGap), modeStart.y);
                const ImVec2 mp1(mp0.x + modeW, mp0.y + modeH);
                ImGui::SetCursorScreenPos(mp0);

                if (ImGui::InvisibleButton("##ModePill", ImVec2(modeW, modeH))) {
                    ctx.selectedRaceMode = cfg.id;
                }

                const bool hovered = ImGui::IsItemHovered();
                const ImU32 fillCol = selected
                                          ? IM_COL32(66, 12, 74, 232)
                                          : (hovered ? IM_COL32(28, 34, 72, 225) : IM_COL32(14, 16, 36, 215));
                const ImU32 borderCol = selected ? IM_COL32(255, 0, 127, 245) : IM_COL32(0, 240, 255, 165);
                UIManager::drawChamferedRect(
                    draw, mp0, mp1, modeChamfer, fillCol, borderCol, selected ? 2.0f : 1.3f);

                const float px = mp0.x + UIManager::dp(ctx, 10.0f);
                draw->AddText(ImVec2(px, mp0.y + UIManager::dp(ctx, 7.0f)),
                              selected ? IM_COL32(255, 225, 245, 255) : IM_COL32(240, 248, 255, 255),
                              cfg.name);

                char multBuf[64];
                std::snprintf(multBuf,
                              sizeof(multBuf),
                              "%.2fx SPD  |  %.2fx CR/XP",
                              cfg.speedMultiplier,
                              cfg.creditMultiplier);
                draw->AddText(ImVec2(px, mp0.y + UIManager::dp(ctx, 9.0f) + ImGui::GetTextLineHeight()),
                              IM_COL32(0, 240, 255, 235),
                              multBuf);

                draw->AddText(ImVec2(px, mp0.y + UIManager::dp(ctx, 11.0f) + ImGui::GetTextLineHeight() * 2.0f),
                              IM_COL32(190, 208, 232, 220),
                              modeRuleSummary(cfg.id));

                ImGui::PopID();
            }

            ImGui::SetCursorScreenPos(ImVec2(modeStart.x, modeStart.y + modeH));
            ImGui::Dummy(ImVec2(availW, UIManager::dp(ctx, 4.0f)));
        }
        ImGui::EndChild();

        // 3. Pinned Bottom Action Bar (Track Pill + Change Track + Glowing START RACE)
        const bool previewUnlocked =
            (ctx.profile != nullptr)
                ? ProgressionSystem::isMapUnlocked(*ctx.profile, ctx.previewMapId)
                : (ctx.previewMapId == MapId::OutrunSunset);

        const float startBtnW = UIManager::dp(ctx, 212.0f);
        const float changeBtnW = UIManager::dp(ctx, 152.0f);
        const ImVec2 footPos = ImGui::GetCursorScreenPos();

        ImGui::SetCursorScreenPos(
            ImVec2(footPos.x, footPos.y + (startBtnH - ImGui::GetTextLineHeight()) * 0.5f));
        char trackInfo[128];
        std::snprintf(trackInfo,
                      sizeof(trackInfo),
                      "TRACK: %s  (%.0f BPM)%s",
                      ctx.selectedTrackTitle.empty() ? "Neon Horizon" : ctx.selectedTrackTitle.c_str(),
                      ctx.activeTrackBpm,
                      previewUnlocked ? "" : "  |  UNLOCK MAP TO RACE");
        ImGui::TextColored(
            previewUnlocked ? ImVec4(0.0f, 0.941f, 1.0f, 1.0f) : ImVec4(1.0f, 0.72f, 0.25f, 1.0f),
            "%s",
            trackInfo);

        const float rightEdge = footPos.x + innerW;
        ImGui::SetCursorScreenPos(
            ImVec2(rightEdge - startBtnW - UIManager::dp(ctx, 10.0f) - changeBtnW, footPos.y));
        if (UIManager::neonButton("CHANGE TRACK", ImVec2(changeBtnW, startBtnH), false, true)) {
            ctx.requestScreen(ScreenId::MusicHub);
        }

        ImGui::SetCursorScreenPos(ImVec2(rightEdge - startBtnW, footPos.y));
        if (UIManager::neonButton("START RACE", ImVec2(startBtnW, startBtnH), true, previewUnlocked)) {
            if (ctx.profile != nullptr) {
                ProgressionSystem::equipMap(*ctx.profile, ctx.previewMapId);
                ctx.saveProfileRequested = true;
            }
            ctx.startRaceRequested = true;
            ctx.requestScreen(ScreenId::Playing);
        }
    }
    UIManager::endNeonPanel();
}

}  // namespace neon
