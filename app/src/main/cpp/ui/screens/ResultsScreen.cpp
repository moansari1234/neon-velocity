#include "ui/screens/ResultsScreen.hpp"

#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace neon {

namespace {

constexpr int kPanelFlags = ImGuiWindowFlags_NoDecoration |
                            ImGuiWindowFlags_NoSavedSettings |
                            ImGuiWindowFlags_NoFocusOnAppearing |
                            ImGuiWindowFlags_NoNav |
                            ImGuiWindowFlags_NoMove;

constexpr ImU32 kBackdropCol = IM_COL32(6, 7, 18, 175);
constexpr ImU32 kCyanCol = IM_COL32(0, 240, 255, 225);
constexpr ImU32 kMagentaCol = IM_COL32(255, 0, 127, 230);
constexpr ImU32 kGoldCol = IM_COL32(255, 213, 0, 240);
constexpr ImU32 kDangerCol = IM_COL32(255, 55, 78, 240);

constexpr ImVec4 kCyanVec(0.0f, 0.941f, 1.0f, 1.0f);
constexpr ImVec4 kMagentaVec(1.0f, 0.14f, 0.62f, 1.0f);
constexpr ImVec4 kGoldVec(1.0f, 0.85f, 0.22f, 1.0f);
constexpr ImVec4 kMutedVec(0.72f, 0.80f, 0.94f, 0.92f);
constexpr ImVec4 kSuccessVec(0.18f, 0.96f, 0.62f, 1.0f);
constexpr ImVec4 kDangerVec(1.0f, 0.28f, 0.34f, 1.0f);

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

uint64_t computeXpReq(uint32_t level) noexcept {
    return std::max<uint64_t>(1u, ProgressionSystem::xpRequiredForLevel(level));
}

ImU32 rankColorU32(RankGrade rank, float timeSec) noexcept {
    switch (rank) {
        case RankGrade::SPlus: {
            const float r = 0.65f + 0.35f * std::sin(timeSec * 4.5f);
            const float g = 0.70f + 0.30f * std::sin(timeSec * 4.5f + 2.1f);
            const float b = 0.45f + 0.55f * std::sin(timeSec * 4.5f + 4.2f);
            return IM_COL32(static_cast<int>(r * 255.0f),
                            static_cast<int>(g * 255.0f),
                            static_cast<int>(b * 255.0f),
                            255);
        }
        case RankGrade::S:
            return kGoldCol;
        case RankGrade::A:
            return kMagentaCol;
        case RankGrade::B:
            return kCyanCol;
        case RankGrade::C:
            return IM_COL32(140, 175, 255, 235);
        case RankGrade::D:
            return kDangerCol;
    }
    return kCyanCol;
}

}  // namespace

void ResultsScreen::onEnter(ScreenContext& ctx) noexcept {
    (void)ctx;
    animElapsedSec_ = 0.0f;
    skipRequested_ = false;
}

void ResultsScreen::onExit(ScreenContext& ctx) noexcept {
    (void)ctx;
}

void ResultsScreen::render(ScreenContext& ctx) {
    ImDrawList* bgDraw = ImGui::GetBackgroundDrawList();
    bgDraw->AddRectFilled(ImVec2(0.0f, 0.0f),
                          ImVec2(ctx.viewportWidth, ctx.viewportHeight),
                          kBackdropCol);

    animElapsedSec_ += std::max(0.0f, ctx.dtSec);
    const float rawT = skipRequested_ ? 1.0f : std::clamp(animElapsedSec_ / kCountUpDurationSec, 0.0f, 1.0f);
    const float invT = 1.0f - rawT;
    const float eased = 1.0f - invT * invT * invT;

    const float pad = UIManager::dp(ctx, 16.0f);
    const float minBtnH = UIManager::touchMinHeight(ctx);
    const float panelW = std::min(ctx.viewportWidth - pad * 2.0f, UIManager::dp(ctx, 940.0f));
    const float panelH = std::min(ctx.viewportHeight - pad * 2.0f, UIManager::dp(ctx, 540.0f));

    const RunSummaryInput& runIn = ctx.lastRunInput;
    const RewardBreakdown& rw = ctx.lastReward;
    const bool isDnf = ctx.lastRunWasDnf || runIn.isDnf;
    const RaceModeConfig modeCfg = getRaceModeConfig(runIn.mode);

    const uint64_t finalScore = (ctx.raceScore != nullptr) ? ctx.raceScore->score : 0u;
    const uint32_t maxStreak = (ctx.raceScore != nullptr) ? ctx.raceScore->maxCombo : 0u;
    const uint32_t perfects =
        (runIn.perfects > 0u || ctx.raceScore == nullptr) ? runIn.perfects : ctx.raceScore->perfectCount;
    const uint32_t goods =
        (runIn.goods > 0u || ctx.raceScore == nullptr) ? runIn.goods : ctx.raceScore->goodCount;
    const uint32_t totalOrbs =
        (runIn.totalOrbs > 0u || ctx.raceScore == nullptr) ? runIn.totalOrbs : ctx.raceScore->totalOrbsSeen;
    uint32_t misses = 0u;
    if (ctx.raceScore != nullptr && ctx.raceScore->missCount > 0u) {
        misses = ctx.raceScore->missCount;
    } else if (totalOrbs > (perfects + goods)) {
        misses = totalOrbs - perfects - goods;
    }
    const float accuracyPct = std::clamp(rw.accuracyRatio * 100.0f, 0.0f, 100.0f);

    const ImU32 panelBorder = isDnf ? kDangerCol : (ctx.lastRunIsNewBest ? kGoldCol : kCyanCol);
    bool anyActionClicked = false;

    if (UIManager::beginNeonPanel("##ResultsPanel",
                                  ImVec2(ctx.viewportWidth * 0.5f, ctx.viewportHeight * 0.5f),
                                  ImVec2(panelW, panelH),
                                  ImVec2(0.5f, 0.5f),
                                  kPanelFlags,
                                  ctx,
                                  true,
                                  panelBorder)) {
        // Header Banner: Title + Track + Badges (DNF / NEW BEST! / Tap to Skip)
        UIManager::drawNeonHeading(isDnf ? "RUN ENDED  —  SHIELD DEPLETED" : "RACE COMPLETE",
                                   isDnf ? kDangerVec : kCyanVec);

        const char* trackTitle = ctx.selectedTrackTitle.empty() ? "Neon Velocity" : ctx.selectedTrackTitle.c_str();
        char headerMeta[128];
        std::snprintf(headerMeta, sizeof(headerMeta), "%.40s  |  %s Mode", trackTitle, modeCfg.name);
        ImGui::TextColored(kMutedVec, "%s", headerMeta);

        if (ctx.lastRunIsNewBest) {
            ImGui::SameLine();
            ImGui::TextColored(kGoldVec, "   [NEW BEST!]");
        }
        if (isDnf) {
            ImGui::SameLine();
            ImGui::TextColored(kDangerVec, "   [DNF]");
        }
        if (rawT < 1.0f) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.65f, 0.78f, 0.95f, 0.70f), "   (Tap panel to skip count-up)");
        }

        ImGui::Separator();
        ImGui::Spacing();

        const float footerReserve = minBtnH + UIManager::dp(ctx, 18.0f);
        if (ImGui::BeginChild("##ResultsBody", ImVec2(0.0f, -footerReserve), false)) {
            const float availW = ImGui::GetContentRegionAvail().x;
            const float colGap = UIManager::dp(ctx, 16.0f);
            const float leftW = std::max(UIManager::dp(ctx, 220.0f), (availW - colGap) * 0.45f);
            const float rightW = std::max(UIManager::dp(ctx, 240.0f), availW - leftW - colGap);

            // -----------------------------------------------------------------
            // Left Column: Giant Glowing Letter Rank Badge + Score Breakdown
            // -----------------------------------------------------------------
            if (ImGui::BeginChild("##ResultsLeftCol", ImVec2(leftW, 0.0f), false)) {
                const float badgeSize = std::min(UIManager::dp(ctx, 108.0f),
                                                 std::max(UIManager::dp(ctx, 76.0f), panelH * 0.24f));
                const ImVec2 badgeP0 = ImGui::GetCursorScreenPos();
                const ImVec2 badgeP1(badgeP0.x + badgeSize, badgeP0.y + badgeSize);
                ImGui::Dummy(ImVec2(badgeSize, badgeSize));

                ImDrawList* draw = ImGui::GetWindowDrawList();
                const ImU32 rankCol = rankColorU32(rw.rank, ctx.elapsedTimeSec);
                const float badgeScale = 0.78f + 0.22f * eased;
                const float pulseGlow = 0.5f + 0.5f * std::sin(ctx.elapsedTimeSec * 4.0f);
                const ImU32 glowBorderCol =
                    (rankCol & ~IM_COL32_A_MASK) |
                    (static_cast<ImU32>(80 + 110 * pulseGlow) << IM_COL32_A_SHIFT);

                // Outer glow + inner chamfered badge
                UIManager::drawChamferedRect(
                    draw,
                    ImVec2(badgeP0.x - UIManager::dp(ctx, 3.0f), badgeP0.y - UIManager::dp(ctx, 3.0f)),
                    ImVec2(badgeP1.x + UIManager::dp(ctx, 3.0f), badgeP1.y + UIManager::dp(ctx, 3.0f)),
                    UIManager::dp(ctx, 16.0f),
                    IM_COL32(0, 0, 0, 0),
                    glowBorderCol,
                    UIManager::dp(ctx, 2.5f));
                UIManager::drawChamferedRect(draw,
                                             badgeP0,
                                             badgeP1,
                                             UIManager::dp(ctx, 14.0f),
                                             IM_COL32(14, 14, 34, 240),
                                             rankCol,
                                             UIManager::dp(ctx, 2.2f));

                const char* rankStr = ProgressionSystem::rankToString(rw.rank);
                ImFont* font = ImGui::GetFont();
                const float rankFontSz = ImGui::GetFontSize() * 3.1f * badgeScale;
                const ImVec2 rankTxtSz = font->CalcTextSizeA(rankFontSz, 1000.0f, 0.0f, rankStr);
                draw->AddText(font,
                              rankFontSz,
                              ImVec2(badgeP0.x + (badgeSize - rankTxtSz.x) * 0.5f,
                                     badgeP0.y + (badgeSize - rankTxtSz.y) * 0.5f - UIManager::dp(ctx, 6.0f)),
                              rankCol,
                              rankStr);

                const char* rankSub = isDnf ? "DNF" : "RANK";
                const float subSz = ImGui::GetFontSize() * 0.85f;
                const ImVec2 subTxtSz = font->CalcTextSizeA(subSz, 1000.0f, 0.0f, rankSub);
                draw->AddText(font,
                              subSz,
                              ImVec2(badgeP0.x + (badgeSize - subTxtSz.x) * 0.5f,
                                     badgeP1.y - subTxtSz.y - UIManager::dp(ctx, 8.0f)),
                              isDnf ? IM_COL32(255, 90, 105, 240) : IM_COL32(205, 225, 250, 200),
                              rankSub);

                // Score & Accuracy immediately to the right of the Rank badge
                ImGui::SameLine(0.0f, UIManager::dp(ctx, 14.0f));
                ImGui::BeginGroup();
                {
                    const uint64_t animScore = static_cast<uint64_t>(
                        std::llround(static_cast<double>(finalScore) * static_cast<double>(eased)));
                    char scoreCommas[32];
                    formatUintCommas(animScore, scoreCommas, sizeof(scoreCommas));

                    ImGui::TextColored(kMutedVec, "FINAL SCORE");
                    ImGui::SetWindowFontScale(1.45f);
                    ImGui::TextColored(kCyanVec, "%s", scoreCommas);
                    ImGui::SetWindowFontScale(1.0f);

                    const float animAcc = accuracyPct * eased;
                    char accBuf[40];
                    std::snprintf(accBuf, sizeof(accBuf), "ACCURACY: %.1f%%", animAcc);
                    ImGui::TextColored(kGoldVec, "%s", accBuf);

                    const uint32_t animStreak = static_cast<uint32_t>(
                        std::lround(static_cast<float>(maxStreak) * eased));
                    char streakBuf[40];
                    std::snprintf(streakBuf,
                                  sizeof(streakBuf),
                                  "MAX STREAK: %u",
                                  static_cast<unsigned int>(animStreak));
                    ImGui::TextColored(kMagentaVec, "%s", streakBuf);
                }
                ImGui::EndGroup();

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                const uint32_t animPerf =
                    static_cast<uint32_t>(std::lround(static_cast<float>(perfects) * eased));
                const uint32_t animGood =
                    static_cast<uint32_t>(std::lround(static_cast<float>(goods) * eased));
                const uint32_t animMiss =
                    static_cast<uint32_t>(std::lround(static_cast<float>(misses) * eased));

                char perfBuf[40];
                char goodBuf[40];
                char missBuf[40];
                std::snprintf(perfBuf, sizeof(perfBuf), "PERFECT: %u", static_cast<unsigned int>(animPerf));
                std::snprintf(goodBuf, sizeof(goodBuf), "GOOD: %u", static_cast<unsigned int>(animGood));
                std::snprintf(missBuf, sizeof(missBuf), "MISS: %u", static_cast<unsigned int>(animMiss));

                ImGui::TextColored(kSuccessVec, "%s", perfBuf);
                ImGui::TextColored(kGoldVec, "%s", goodBuf);
                ImGui::TextColored(kDangerVec, "%s", missBuf);

                if (runIn.obstacleHits > 0u) {
                    char hitBuf[48];
                    std::snprintf(hitBuf,
                                  sizeof(hitBuf),
                                  "OBSTACLE HITS: %u",
                                  static_cast<unsigned int>(runIn.obstacleHits));
                    ImGui::TextColored(kDangerVec, "%s", hitBuf);
                }
            }
            ImGui::EndChild();

            ImGui::SameLine(0.0f, colGap);

            // -----------------------------------------------------------------
            // Right Column: Itemized Beat Credits + XP Bar + Level-Up Banner
            // -----------------------------------------------------------------
            if (ImGui::BeginChild("##ResultsRightCol", ImVec2(rightW, 0.0f), false)) {
                UIManager::drawNeonHeading("REWARDS & PROGRESSION", kGoldVec);

                const float valColX = rightW - std::max(UIManager::dp(ctx, 92.0f), 85.0f);
                auto rewardRow = [&](const char* label, uint32_t fullVal, const ImVec4& col) {
                    const uint32_t animVal =
                        static_cast<uint32_t>(std::lround(static_cast<float>(fullVal) * eased));
                    char valBuf[32];
                    std::snprintf(valBuf, sizeof(valBuf), "+%u", static_cast<unsigned int>(animVal));
                    ImGui::TextColored(kMutedVec, "%s", label);
                    ImGui::SameLine(valColX);
                    ImGui::TextColored(col, "%s", valBuf);
                };

                rewardRow("Base Beat Credits", rw.baseCredits, kCyanVec);
                if (rw.freshTrackBonus > 0u) {
                    rewardRow("Fresh Track (+15%)", rw.freshTrackBonus, kSuccessVec);
                }
                if (rw.firstClearBonus > 0u) {
                    rewardRow("First Clear Bonus", rw.firstClearBonus, kGoldVec);
                }
                if (rw.levelUpBonus > 0u) {
                    rewardRow("Level-Up (+250/lvl)", rw.levelUpBonus, kMagentaVec);
                }

                ImGui::Separator();

                const uint32_t animTotalCredits =
                    static_cast<uint32_t>(std::lround(static_cast<float>(rw.totalCredits) * eased));
                char totCredBuf[32];
                std::snprintf(totCredBuf,
                              sizeof(totCredBuf),
                              "+%u CR",
                              static_cast<unsigned int>(animTotalCredits));
                ImGui::TextColored(kGoldVec, "TOTAL BEAT CREDITS");
                ImGui::SameLine(valColX);
                ImGui::TextColored(kGoldVec, "%s", totCredBuf);

                const uint32_t animXp =
                    static_cast<uint32_t>(std::lround(static_cast<float>(rw.xpEarned) * eased));
                char xpEarnBuf[32];
                std::snprintf(xpEarnBuf, sizeof(xpEarnBuf), "+%u XP", static_cast<unsigned int>(animXp));
                ImGui::TextColored(kCyanVec, "DRIVER XP EARNED");
                ImGui::SameLine(valColX);
                ImGui::TextColored(kCyanVec, "%s", xpEarnBuf);

                ImGui::Spacing();

                // Animated Level XP Progress Bar
                const uint32_t startLvl = std::max(1u, runIn.currentLevel);
                const uint32_t endLvl = std::max(startLvl, rw.newLevel);
                const uint64_t endReq = computeXpReq(endLvl);
                const float endFrac =
                    std::clamp(static_cast<float>(rw.remainingXpIntoLevel) / static_cast<float>(endReq),
                               0.0f,
                               1.0f);

                uint32_t dispLvl = startLvl;
                float barFrac = endFrac;
                if (rw.levelsGained == 0u) {
                    const float startFrac =
                        std::clamp(static_cast<float>(runIn.currentXpIntoLevel) / static_cast<float>(endReq),
                                   0.0f,
                                   1.0f);
                    barFrac = startFrac + (endFrac - startFrac) * eased;
                } else {
                    const float startFrac = std::clamp(
                        static_cast<float>(runIn.currentXpIntoLevel) /
                            static_cast<float>(computeXpReq(startLvl)),
                        0.0f,
                        1.0f);
                    const float totalSpan =
                        (1.0f - startFrac) +
                        static_cast<float>(rw.levelsGained - 1u) +
                        endFrac;
                    const float cursor = startFrac + totalSpan * eased;
                    const uint32_t stepped = static_cast<uint32_t>(std::floor(cursor));
                    dispLvl = (eased >= 0.999f) ? endLvl : std::min(endLvl, startLvl + stepped);
                    barFrac = (eased >= 0.999f) ? endFrac : (cursor - std::floor(cursor));
                }

                const uint64_t dispReq = computeXpReq(dispLvl);
                const uint64_t dispXp = (eased >= 0.999f)
                                            ? rw.remainingXpIntoLevel
                                            : static_cast<uint64_t>(std::llround(
                                                  static_cast<double>(barFrac) * static_cast<double>(dispReq)));
                const char* milestone = ProgressionSystem::milestoneTitleForLevel(dispLvl);

                char lvlHeader[96];
                std::snprintf(lvlHeader,
                              sizeof(lvlHeader),
                              "LVL %u  |  %s",
                              static_cast<unsigned int>(dispLvl),
                              milestone ? milestone : "Neon Runner");
                ImGui::TextColored(kCyanVec, "%s", lvlHeader);

                char xpBarTxt[64];
                std::snprintf(xpBarTxt,
                              sizeof(xpBarTxt),
                              "%llu / %llu XP",
                              static_cast<unsigned long long>(dispXp),
                              static_cast<unsigned long long>(dispReq));
                UIManager::drawNeonProgressBar(std::clamp(barFrac, 0.0f, 1.0f),
                                               ImVec2(ImGui::GetContentRegionAvail().x, UIManager::dp(ctx, 20.0f)),
                                               IM_COL32(0, 240, 255, 240),
                                               IM_COL32(255, 0, 127, 240),
                                               xpBarTxt);

                // Animated Level-Up Celebration Banner when levelsGained > 0
                if (rw.levelsGained > 0u) {
                    ImGui::Spacing();
                    const float bannerW = ImGui::GetContentRegionAvail().x;
                    const float bannerH = UIManager::dp(ctx, 48.0f);
                    const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                    const ImVec2 bp1(bp0.x + bannerW, bp0.y + bannerH);
                    ImGui::Dummy(ImVec2(bannerW, bannerH));

                    const float celebPulse = 0.5f + 0.5f * std::sin(ctx.elapsedTimeSec * 6.5f);
                    const ImU32 celebFill = IM_COL32(62, 14, 52, static_cast<int>(190 + 50 * celebPulse));
                    const ImU32 celebBorder = IM_COL32(255, 213, 0, static_cast<int>(180 + 75 * celebPulse));
                    ImDrawList* draw = ImGui::GetWindowDrawList();
                    UIManager::drawChamferedRect(draw,
                                                 bp0,
                                                 bp1,
                                                 UIManager::dp(ctx, 8.0f),
                                                 celebFill,
                                                 celebBorder,
                                                 2.0f);

                    const char* newTitle = ProgressionSystem::milestoneTitleForLevel(endLvl);
                    char celebMsg[112];
                    std::snprintf(celebMsg,
                                  sizeof(celebMsg),
                                  "LEVEL UP!  LVL %u -> %u   |   %s",
                                  static_cast<unsigned int>(startLvl),
                                  static_cast<unsigned int>(endLvl),
                                  newTitle ? newTitle : "");
                    ImFont* font = ImGui::GetFont();
                    float fSz = ImGui::GetFontSize() * 1.02f;
                    ImVec2 txtSz = font->CalcTextSizeA(fSz, 10000.0f, 0.0f, celebMsg);
                    const float maxTextW = std::max(40.0f, bannerW - UIManager::dp(ctx, 16.0f));
                    if (txtSz.x > maxTextW) {
                        fSz *= (maxTextW / txtSz.x);
                        txtSz = font->CalcTextSizeA(fSz, 10000.0f, 0.0f, celebMsg);
                    }
                    draw->AddText(font,
                                  fSz,
                                  ImVec2(bp0.x + (bannerW - txtSz.x) * 0.5f,
                                         bp0.y + (bannerH - txtSz.y) * 0.5f),
                                  IM_COL32(255, 228, 95, 255),
                                  celebMsg);
                }
            }
            ImGui::EndChild();
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::Spacing();

        // Bottom Action Buttons (>= 48dp touch height)
        const float gap = UIManager::dp(ctx, 10.0f);
        const float availW = ImGui::GetContentRegionAvail().x;
        const float btnW = std::max(UIManager::dp(ctx, 100.0f), (availW - gap * 3.0f) * 0.25f);

        if (UIManager::neonButton("PLAY AGAIN", ImVec2(btnW, minBtnH), true)) {
            anyActionClicked = true;
            ctx.restartRaceRequested = true;
            ctx.requestScreen(ScreenId::Playing);
        }
        ImGui::SameLine(0.0f, gap);
        if (UIManager::neonButton("CHANGE TRACK", ImVec2(btnW, minBtnH), false)) {
            anyActionClicked = true;
            ctx.quitToMenuRequested = true;
            ctx.requestScreen(ScreenId::MusicHub);
        }
        ImGui::SameLine(0.0f, gap);
        if (UIManager::neonButton("GARAGE", ImVec2(btnW, minBtnH), false)) {
            anyActionClicked = true;
            ctx.quitToMenuRequested = true;
            ctx.requestScreen(ScreenId::Garage);
        }
        ImGui::SameLine(0.0f, gap);
        if (UIManager::neonButton("MAIN MENU", ImVec2(btnW, minBtnH), false)) {
            anyActionClicked = true;
            ctx.quitToMenuRequested = true;
            ctx.requestScreen(ScreenId::MainMenu);
        }

        // Tap anywhere on panel (outside footer buttons) to skip the 1.4s count-up animation
        if (rawT < 1.0f && !anyActionClicked &&
            ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            skipRequested_ = true;
        }
    }
    UIManager::endNeonPanel();
}

}  // namespace neon
