#include "ui/screens/MusicHubScreen.hpp"

#include "audio/SynthTrackGenerator.hpp"
#include "progression/ProgressionSystem.hpp"
#include "ui/UIManager.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace neon {

namespace {

bool isBuiltInTrackCleared(const PlayerProfile* profile, const char* idHash) noexcept {
    if (!profile || !idHash) {
        return false;
    }
    for (const auto& cleared : profile->clearedBuiltInTracks) {
        if (cleared == idHash) {
            return true;
        }
    }
    return false;
}

void drawSpectrumStrip(const SpectrumFrame* spectrum,
                       float width,
                       float height,
                       float chamfer) noexcept {
    if (!spectrum || width <= 8.0f || height <= 8.0f) {
        return;
    }
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, height));
    const ImVec2 p1(p0.x + width, p0.y + height);
    ImDrawList* draw = ImGui::GetWindowDrawList();

    UIManager::drawChamferedRect(
        draw, p0, p1, chamfer, IM_COL32(6, 8, 20, 225), IM_COL32(0, 240, 255, 160), 1.2f);

    const float pad = 4.0f;
    const float innerW = std::max(1.0f, width - pad * 2.0f);
    const float innerH = std::max(1.0f, height - pad * 2.0f);
    const float slotW = innerW / static_cast<float>(FFTConstants::kNumBands);

    for (std::size_t b = 0; b < FFTConstants::kNumBands; ++b) {
        const float lvl = std::clamp(spectrum->bands[b], 0.04f, 1.0f);
        const float bx0 = p0.x + pad + static_cast<float>(b) * slotW + 1.0f;
        const float bx1 = std::max(bx0 + 1.5f, bx0 + slotW - 2.0f);
        const float by1 = p1.y - pad;
        const float by0 = by1 - lvl * innerH;
        const float t = static_cast<float>(b) / static_cast<float>(FFTConstants::kNumBands - 1u);
        const auto r = static_cast<uint8_t>(255.0f * (1.0f - t));
        const auto g = static_cast<uint8_t>(240.0f * t);
        const auto bl = static_cast<uint8_t>(127.0f + 128.0f * t);
        draw->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), IM_COL32(r, g, bl, 235), 1.0f);
    }
}

}  // namespace

void MusicHubScreen::ensureCachedTrackKeys() noexcept {
    if (!builtInIdKeys_[0].empty()) {
        return;
    }
    SynthTrackGenerator synthGen;
    for (std::size_t i = 0; i < SynthTrackGenerator::kTrackCount; ++i) {
        const SynthTrackDescriptor desc =
            synthGen.getDescriptor(SynthTrackGenerator::trackIdFromIndex(i));
        builtInIdKeys_[i] = desc.idHash ? desc.idHash : "";
    }
}

void MusicHubScreen::onEnter(ScreenContext& ctx) noexcept {
    ensureCachedTrackKeys();
    if (ctx.youtubeModeActive) {
        activeTab_ = Tab::YouTubeMode;
    } else if (!ctx.isBuiltInTrackSelected) {
        activeTab_ = Tab::DeviceMusic;
    }
}

void MusicHubScreen::onExit(ScreenContext& /*ctx*/) noexcept {
}

void MusicHubScreen::render(ScreenContext& ctx) {
    UIManager::drawBackHeader(ctx, "MUSIC HUB", ScreenId::MainMenu);

    const float w = std::max(1.0f, ctx.viewportWidth);
    const float h = std::max(1.0f, ctx.viewportHeight);
    const float margin = UIManager::dp(ctx, 14.0f);
    const float bodyTop = UIManager::dp(ctx, 88.0f);
    const float bodyW = std::max(UIManager::dp(ctx, 300.0f), w - margin * 2.0f);
    const float bodyH = std::max(UIManager::dp(ctx, 200.0f), h - bodyTop - margin);

    if (UIManager::beginNeonPanel("##MusicHubPanel",
                                  ImVec2(margin, bodyTop),
                                  ImVec2(bodyW, bodyH),
                                  ImVec2(0.0f, 0.0f),
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
                                  ctx,
                                  true,
                                  IM_COL32(0, 240, 255, 205))) {
        const float innerW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
        const float tabGap = UIManager::dp(ctx, 10.0f);
        const float tabW = (innerW - tabGap * 2.0f) / 3.0f;
        const float tabH = UIManager::touchMinHeight(ctx);

        if (UIManager::neonButton("BUILT-IN SYNTHWAVE",
                                  ImVec2(tabW, tabH),
                                  activeTab_ == Tab::BuiltIn,
                                  true)) {
            activeTab_ = Tab::BuiltIn;
        }
        ImGui::SameLine(0.0f, tabGap);
        if (UIManager::neonButton("DEVICE MUSIC",
                                  ImVec2(tabW, tabH),
                                  activeTab_ == Tab::DeviceMusic,
                                  true)) {
            activeTab_ = Tab::DeviceMusic;
        }
        ImGui::SameLine(0.0f, tabGap);
        if (UIManager::neonButton("YOUTUBE MODE",
                                  ImVec2(tabW, tabH),
                                  activeTab_ == Tab::YouTubeMode,
                                  true)) {
            activeTab_ = Tab::YouTubeMode;
        }

        ImGui::Spacing();

        const ImVec2 childAvail = ImGui::GetContentRegionAvail();
        const float childW = std::max(100.0f, childAvail.x);
        const float childH = std::max(80.0f, childAvail.y);

        if (ImGui::BeginChild("##MusicHubTabBody", ImVec2(childW, childH), false)) {
            switch (activeTab_) {
                case Tab::BuiltIn:
                    renderBuiltInTab(ctx, childW, childH);
                    break;
                case Tab::DeviceMusic:
                    renderDeviceMusicTab(ctx, childW, childH);
                    break;
                case Tab::YouTubeMode:
                    renderYouTubeTab(ctx, childW, childH);
                    break;
            }
        }
        ImGui::EndChild();
    }
    UIManager::endNeonPanel();
}

void MusicHubScreen::renderBuiltInTab(ScreenContext& ctx, float availW, float /*availH*/) {
    ensureCachedTrackKeys();
    // Compact live 32-band spectrum visualizer strip
    if (ctx.liveSpectrum != nullptr) {
        const float eqH = UIManager::dp(ctx, 40.0f);
        const float eqW = std::max(UIManager::dp(ctx, 160.0f), availW - UIManager::dp(ctx, 16.0f));
        drawSpectrumStrip(ctx.liveSpectrum, eqW, eqH, UIManager::dp(ctx, 5.0f));
        ImGui::Spacing();
    }

    SynthTrackGenerator synthGen;
    const float cardW = std::max(UIManager::dp(ctx, 260.0f), availW - UIManager::dp(ctx, 14.0f));
    const float btnH = UIManager::touchMinHeight(ctx);
    const float cardH = std::max(btnH + UIManager::dp(ctx, 18.0f), UIManager::dp(ctx, 68.0f));
    const float previewBtnW = UIManager::dp(ctx, 114.0f);
    const float selectBtnW = UIManager::dp(ctx, 126.0f);
    const float chamfer = UIManager::dp(ctx, 8.0f);

    for (std::size_t i = 0; i < SynthTrackGenerator::kTrackCount; ++i) {
        const SynthTrackDescriptor desc =
            synthGen.getDescriptor(SynthTrackGenerator::trackIdFromIndex(i));
        const bool isSelected =
            ctx.isBuiltInTrackSelected &&
            !ctx.youtubeModeActive &&
            ctx.selectedBuiltInTrackIdx == static_cast<int32_t>(i);

        ImGui::PushID(static_cast<int>(i));
        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
        const ImVec2 rowEnd(rowPos.x + cardW, rowPos.y + cardH);
        ImDrawList* draw = ImGui::GetWindowDrawList();

        const ImU32 fillCol = isSelected ? IM_COL32(28, 18, 56, 225) : IM_COL32(14, 16, 36, 215);
        const ImU32 borderCol = isSelected ? IM_COL32(255, 0, 127, 240) : IM_COL32(0, 240, 255, 165);
        UIManager::drawChamferedRect(draw, rowPos, rowEnd, chamfer, fillCol, borderCol, isSelected ? 1.8f : 1.3f);

        const int durSec = static_cast<int>(desc.durationSec);
        char metaBuf[96];
        std::snprintf(metaBuf,
                      sizeof(metaBuf),
                      "%.0f BPM  |  %d:%02d  |  %s",
                      desc.bpm,
                      durSec / 60,
                      durSec % 60,
                      desc.musicalKey ? desc.musicalKey : "");

        const float textX = rowPos.x + UIManager::dp(ctx, 14.0f);
        const float textTopY = rowPos.y + UIManager::dp(ctx, 10.0f);
        draw->AddText(ImVec2(textX, textTopY),
                      isSelected ? IM_COL32(255, 225, 245, 255) : IM_COL32(240, 248, 255, 255),
                      desc.title);
        draw->AddText(ImVec2(textX, textTopY + ImGui::GetTextLineHeight() + UIManager::dp(ctx, 4.0f)),
                      IM_COL32(0, 240, 255, 220),
                      metaBuf);

        // Best score / rank badge or First Clear indicator
        const float badgeX = rowPos.x + std::max(UIManager::dp(ctx, 210.0f), cardW * 0.42f);
        if (ctx.profile != nullptr) {
            const auto hsIt = ctx.profile->highScores.find(builtInIdKeys_[i]);
            if (hsIt != ctx.profile->highScores.end() && hsIt->second.bestScore > 0u) {
                char scoreBuf[96];
                std::snprintf(scoreBuf,
                              sizeof(scoreBuf),
                              "BEST %llu  |  RANK %s  |  %.0f%%",
                              static_cast<unsigned long long>(hsIt->second.bestScore),
                              hsIt->second.bestRank.c_str(),
                              hsIt->second.bestAccuracy * 100.0f);
                draw->AddText(ImVec2(badgeX, textTopY), IM_COL32(255, 214, 56, 255), scoreBuf);
            } else {
                draw->AddText(ImVec2(badgeX, textTopY), IM_COL32(175, 195, 225, 210), "NO SCORE YET");
            }

            if (!isBuiltInTrackCleared(ctx.profile, desc.idHash)) {
                draw->AddText(ImVec2(badgeX, textTopY + ImGui::GetTextLineHeight() + UIManager::dp(ctx, 4.0f)),
                              IM_COL32(120, 255, 180, 230),
                              "FIRST CLEAR +200 CR");
            }
        }

        // Interactive right-aligned buttons (>= 48dp)
        const float buttonsRightX = rowEnd.x - UIManager::dp(ctx, 12.0f);
        const float btnY = rowPos.y + (cardH - btnH) * 0.5f;

        ImGui::SetCursorScreenPos(ImVec2(buttonsRightX - selectBtnW - UIManager::dp(ctx, 8.0f) - previewBtnW, btnY));
        const char* prevLabel = (isSelected && ctx.audioPlaying) ? "PLAYING" : "PREVIEW";
        if (UIManager::neonButton(prevLabel, ImVec2(previewBtnW, btnH), false, true)) {
            ctx.previewBuiltInTrackRequested = true;
            ctx.previewBuiltInTrackIdx = static_cast<int32_t>(i);
            ctx.selectedBuiltInTrackIdx = static_cast<int32_t>(i);
            ctx.isBuiltInTrackSelected = true;
            ctx.youtubeModeActive = false;
            ctx.selectedTrackHash = desc.idHash;
            ctx.selectedTrackTitle = desc.title;
            ctx.selectedTrackSubtitle = metaBuf;
            ctx.activeTrackBpm = desc.bpm;
            ctx.trackDurationSec = static_cast<double>(desc.durationSec);
        }

        ImGui::SetCursorScreenPos(ImVec2(buttonsRightX - selectBtnW, btnY));
        if (UIManager::neonButton("SELECT >", ImVec2(selectBtnW, btnH), true, true)) {
            if (!isSelected) {
                ctx.previewBuiltInTrackRequested = true;
                ctx.previewBuiltInTrackIdx = static_cast<int32_t>(i);
            }
            ctx.selectedBuiltInTrackIdx = static_cast<int32_t>(i);
            ctx.isBuiltInTrackSelected = true;
            ctx.youtubeModeActive = false;
            ctx.selectedTrackHash = desc.idHash;
            ctx.selectedTrackTitle = desc.title;
            ctx.selectedTrackSubtitle = metaBuf;
            ctx.activeTrackBpm = desc.bpm;
            ctx.trackDurationSec = static_cast<double>(desc.durationSec);
            ctx.requestScreen(ScreenId::MapMode);
        }

        ImGui::SetCursorScreenPos(ImVec2(rowPos.x, rowEnd.y));
        ImGui::Dummy(ImVec2(cardW, UIManager::dp(ctx, 8.0f)));
        ImGui::PopID();
    }
}

void MusicHubScreen::renderDeviceMusicTab(ScreenContext& ctx, float availW, float /*availH*/) {
    const float btnH = UIManager::touchMinHeight(ctx);
    const float contentW = std::max(UIManager::dp(ctx, 260.0f), availW - UIManager::dp(ctx, 14.0f));

    if (ctx.liveSpectrum != nullptr && !ctx.isBuiltInTrackSelected && !ctx.youtubeModeActive) {
        const float eqH = UIManager::dp(ctx, 40.0f);
        drawSpectrumStrip(ctx.liveSpectrum, contentW, eqH, UIManager::dp(ctx, 5.0f));
        ImGui::Spacing();
    }

    if (UIManager::neonButton("BROWSE LOCAL MUSIC (MP3 / WAV / OGG)",
                              ImVec2(contentW, btnH + UIManager::dp(ctx, 6.0f)),
                              true,
                              !ctx.trackLoading)) {
        ctx.browseLocalMusicRequested = true;
    }

    ImGui::Spacing();
    if (ctx.trackLoading && !ctx.isBuiltInTrackSelected && !ctx.youtubeModeActive) {
        ImGui::TextColored(
            ImVec4(0.0f, 0.941f, 1.0f, 0.98f),
            "Decoding & analyzing audio BeatMap — please wait...");
    } else if (!ctx.localAudioStatusText.empty()) {
        ImGui::TextColored(
            ImVec4(0.55f, 0.98f, 0.78f, 0.95f),
            "%s",
            ctx.localAudioStatusText.c_str());
    } else {
        ImGui::TextColored(
            ImVec4(0.75f, 0.86f, 0.96f, 0.90f),
            "Imports device audio via Android SAF, detects BPM + beats, and caches BeatMaps locally.");
    }
    ImGui::Spacing();

    UIManager::drawNeonHeading("RECENT LOCAL TRACKS");

    if (ctx.profile == nullptr || ctx.profile->recentLocalTracks.empty()) {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float boxH = UIManager::dp(ctx, 74.0f);
        ImGui::Dummy(ImVec2(contentW, boxH));
        UIManager::drawChamferedRect(
            ImGui::GetWindowDrawList(),
            p0,
            ImVec2(p0.x + contentW, p0.y + boxH),
            UIManager::dp(ctx, 8.0f),
            IM_COL32(12, 14, 30, 200),
            IM_COL32(0, 240, 255, 130),
            1.2f);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(p0.x + UIManager::dp(ctx, 16.0f), p0.y + UIManager::dp(ctx, 24.0f)),
            IM_COL32(185, 205, 230, 220),
            "No local tracks imported yet. Tap Browse Local Music above to choose an audio file.");
        return;
    }

    const float rowH = std::max(btnH + UIManager::dp(ctx, 14.0f), UIManager::dp(ctx, 64.0f));
    const float selectW = UIManager::dp(ctx, 128.0f);
    const float chamfer = UIManager::dp(ctx, 8.0f);

    for (std::size_t i = 0; i < ctx.profile->recentLocalTracks.size(); ++i) {
        const RecentLocalTrack& track = ctx.profile->recentLocalTracks[i];
        const bool isSelected =
            !ctx.isBuiltInTrackSelected &&
            !ctx.youtubeModeActive &&
            ctx.selectedTrackHash == track.idHash;

        ImGui::PushID(static_cast<int>(i));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + contentW, p0.y + rowH);
        ImDrawList* draw = ImGui::GetWindowDrawList();

        UIManager::drawChamferedRect(
            draw,
            p0,
            p1,
            chamfer,
            isSelected ? IM_COL32(28, 18, 56, 225) : IM_COL32(14, 16, 36, 215),
            isSelected ? IM_COL32(255, 0, 127, 235) : IM_COL32(0, 240, 255, 160),
            1.4f);

        const float textX = p0.x + UIManager::dp(ctx, 14.0f);
        const float topY = p0.y + UIManager::dp(ctx, 10.0f);
        const char* title = track.displayName.empty() ? "Local Audio Track" : track.displayName.c_str();
        draw->AddText(ImVec2(textX, topY), IM_COL32(242, 248, 255, 255), title);

        const int durSec = static_cast<int>(std::max(0.0, track.durationSec));
        char metaBuf[96];
        std::snprintf(metaBuf,
                      sizeof(metaBuf),
                      "%.0f BPM  |  %d:%02d  |  LOCAL AUDIO",
                      track.bpm > 1.0f ? track.bpm : 120.0f,
                      durSec / 60,
                      durSec % 60);
        draw->AddText(ImVec2(textX, topY + ImGui::GetTextLineHeight() + UIManager::dp(ctx, 4.0f)),
                      IM_COL32(0, 240, 255, 220),
                      metaBuf);

        const auto hsIt = ctx.profile->highScores.find(track.idHash);
        if (hsIt != ctx.profile->highScores.end() && hsIt->second.bestScore > 0u) {
            char hsBuf[64];
            std::snprintf(hsBuf,
                          sizeof(hsBuf),
                          "BEST %llu (%s)",
                          static_cast<unsigned long long>(hsIt->second.bestScore),
                          hsIt->second.bestRank.c_str());
            draw->AddText(ImVec2(p0.x + contentW * 0.48f, topY), IM_COL32(255, 214, 56, 255), hsBuf);
        }

        ImGui::SetCursorScreenPos(ImVec2(p1.x - selectW - UIManager::dp(ctx, 12.0f),
                                         p0.y + (rowH - btnH) * 0.5f));
        if (UIManager::neonButton("SELECT >", ImVec2(selectW, btnH), isSelected, true)) {
            ctx.isBuiltInTrackSelected = false;
            ctx.youtubeModeActive = false;
            ctx.selectLocalTrackRequested = true;
            ctx.selectedLocalTrackIdx = static_cast<int32_t>(i);
            ctx.selectedTrackHash = track.idHash;
            ctx.selectedTrackTitle = title;
            ctx.selectedTrackSubtitle = metaBuf;
            ctx.activeTrackBpm = (track.bpm > 1.0f) ? track.bpm : 120.0f;
            ctx.trackDurationSec = track.durationSec;
            ctx.requestScreen(ScreenId::MapMode);
        }

        ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
        ImGui::Dummy(ImVec2(contentW, UIManager::dp(ctx, 8.0f)));
        ImGui::PopID();
    }
}

void MusicHubScreen::renderYouTubeTab(ScreenContext& ctx, float availW, float /*availH*/) {
    const float contentW = std::max(UIManager::dp(ctx, 260.0f), availW - UIManager::dp(ctx, 14.0f));
    const float btnH = UIManager::touchMinHeight(ctx);

    if (ctx.liveSpectrum != nullptr) {
        const float eqH = UIManager::dp(ctx, 36.0f);
        drawSpectrumStrip(ctx.liveSpectrum, contentW, eqH, UIManager::dp(ctx, 5.0f));
        ImGui::Spacing();
    }

    // 1. Capture Mode Status Pill + Live BPM Readout
    const bool liveReady = ctx.audioCaptureActive && !ctx.youtubeTapBpmFallback;
    const ImU32 statusFill = liveReady ? IM_COL32(8, 52, 46, 220) : IM_COL32(58, 30, 12, 220);
    const ImU32 statusBorder = liveReady ? IM_COL32(30, 255, 175, 235) : IM_COL32(255, 175, 40, 235);
    const char* statusTitle = liveReady ? "LIVE AUDIO CAPTURE READY"
                                        : "TAP-BPM SYNC FALLBACK";

    const ImVec2 stP0 = ImGui::GetCursorScreenPos();
    const float stH = UIManager::dp(ctx, 40.0f);
    ImGui::Dummy(ImVec2(contentW, stH));
    UIManager::drawChamferedRect(
        ImGui::GetWindowDrawList(),
        stP0,
        ImVec2(stP0.x + contentW, stP0.y + stH),
        UIManager::dp(ctx, 6.0f),
        statusFill,
        statusBorder,
        1.5f);

    const float shownBpm = liveReady ? ctx.activeTrackBpm : ctx.manualTapBpm;
    char statusLine[224];
    std::snprintf(statusLine,
                  sizeof(statusLine),
                  "%s (%.0f BPM)%s%s",
                  statusTitle,
                  shownBpm,
                  ctx.audioCaptureStatusReason.empty() ? "" : "  —  ",
                  ctx.audioCaptureStatusReason.empty() ? "" : ctx.audioCaptureStatusReason.c_str());
    ImGui::GetWindowDrawList()->AddText(
        ImVec2(stP0.x + UIManager::dp(ctx, 14.0f),
               stP0.y + (stH - ImGui::GetTextLineHeight()) * 0.5f),
        liveReady ? IM_COL32(120, 255, 200, 255) : IM_COL32(255, 215, 110, 255),
        statusLine);

    if (!ctx.youtubeVideoTitle.empty()) {
        ImGui::Spacing();
        const char* stateLabel = (ctx.youtubePlayerState == 1) ? "PLAYING"
                                 : (ctx.youtubePlayerState == 2) ? "PAUSED"
                                 : (ctx.youtubePlayerState == 3) ? "BUFFERING"
                                 : (ctx.youtubePlayerState == 0) ? "ENDED"
                                                                 : "READY";
        ImGui::TextColored(ImVec4(0.0f, 0.941f, 1.0f, 0.96f),
                           "PiP Video [%s]: %s",
                           stateLabel,
                           ctx.youtubeVideoTitle.c_str());
    }

    ImGui::Spacing();

    // 2. URL Paste Input Box + Launch YouTube Action
    const float clearW = UIManager::dp(ctx, 88.0f);
    const float launchW = UIManager::dp(ctx, 178.0f);
    const float inputW = std::max(UIManager::dp(ctx, 140.0f),
                                  contentW - clearW - launchW - UIManager::dp(ctx, 16.0f));

    ImGui::SetNextItemWidth(inputW);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(UIManager::dp(ctx, 10.0f), UIManager::dp(ctx, 12.0f)));
    ImGui::InputTextWithHint("##YtUrlInput",
                             "Paste YouTube URL (youtube.com / youtu.be / music.youtube.com)",
                             ytUrlBuffer_.data(),
                             ytUrlBuffer_.size());
    ImGui::PopStyleVar();

    ImGui::SameLine(0.0f, UIManager::dp(ctx, 8.0f));
    if (UIManager::neonButton("CLEAR", ImVec2(clearW, btnH), false, ytUrlBuffer_[0] != '\0')) {
        ytUrlBuffer_[0] = '\0';
    }

    ImGui::SameLine(0.0f, UIManager::dp(ctx, 8.0f));
    if (UIManager::neonButton("LAUNCH YOUTUBE", ImVec2(launchW, btnH), true, true)) {
        ctx.openYouTubeRequested = true;
        ctx.requestedYouTubeUrl =
            (ytUrlBuffer_[0] != '\0') ? std::string(ytUrlBuffer_.data())
                                      : std::string("https://www.youtube.com");
        ctx.youtubeModeActive = true;
        ctx.isBuiltInTrackSelected = false;
    }

    ImGui::Spacing();

    // 3. Audio Capture Consent Card + Controls
    const float consentW = contentW;
    const ImVec2 conP0 = ImGui::GetCursorScreenPos();
    const float textBlockH = ImGui::GetTextLineHeightWithSpacing() * 2.4f;
    const float conH = textBlockH + btnH + UIManager::dp(ctx, 30.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    UIManager::drawChamferedRect(
        draw,
        conP0,
        ImVec2(conP0.x + consentW, conP0.y + conH),
        UIManager::dp(ctx, 8.0f),
        IM_COL32(12, 14, 34, 215),
        IM_COL32(0, 240, 255, 165),
        1.3f);

    ImGui::SetCursorScreenPos(ImVec2(conP0.x + UIManager::dp(ctx, 14.0f), conP0.y + UIManager::dp(ctx, 10.0f)));
    ImGui::PushTextWrapPos(conP0.x + consentW - UIManager::dp(ctx, 14.0f));
    ImGui::TextColored(
        ImVec4(0.84f, 0.92f, 1.0f, 0.95f),
        "Android Audio Capture Consent: Granting MediaProjection audio capture lets NEON VELOCITY "
        "sync beat orbs directly to YouTube audio in real time (nothing is saved or recorded). "
        "Declining or restricted ROMs seamlessly fall back to Tap-BPM Sync.");
    ImGui::PopTextWrapPos();

    const float actY = conP0.y + conH - btnH - UIManager::dp(ctx, 10.0f);
    const float capBtnW = UIManager::dp(ctx, 232.0f);
    const float tapToggleW = UIManager::dp(ctx, 200.0f);
    const float raceYtW = std::max(UIManager::dp(ctx, 150.0f),
                                   consentW - capBtnW - tapToggleW - UIManager::dp(ctx, 44.0f));

    ImGui::SetCursorScreenPos(ImVec2(conP0.x + UIManager::dp(ctx, 14.0f), actY));
    const char* capBtnLabel = ctx.audioCaptureActive ? "STOP AUDIO CAPTURE" : "GRANT CAPTURE PERMISSION";
    if (UIManager::neonButton(capBtnLabel, ImVec2(capBtnW, btnH), !ctx.audioCaptureActive, true)) {
        if (ctx.audioCaptureActive) {
            ctx.stopAudioCaptureRequested = true;
        } else {
            ctx.requestAudioCaptureRequested = true;
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(conP0.x + UIManager::dp(ctx, 22.0f) + capBtnW, actY));
    if (UIManager::neonButton(ctx.youtubeTapBpmFallback ? "TAP-BPM SYNC: ON" : "USE TAP-BPM SYNC",
                              ImVec2(tapToggleW, btnH),
                              ctx.youtubeTapBpmFallback,
                              true)) {
        ctx.youtubeTapBpmFallback = !ctx.youtubeTapBpmFallback;
        if (ctx.youtubeTapBpmFallback) {
            ctx.activeTrackBpm = ctx.manualTapBpm;
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(conP0.x + consentW - raceYtW - UIManager::dp(ctx, 14.0f), actY));
    if (UIManager::neonButton("SELECT MAP >",
                              ImVec2(raceYtW, btnH),
                              true,
                              ctx.youtubeModeActive || ctx.youtubePipActive || ytUrlBuffer_[0] != '\0')) {
        ctx.youtubeModeActive = true;
        ctx.isBuiltInTrackSelected = false;
        ctx.activeTrackBpm =
            (ctx.audioCaptureActive && !ctx.youtubeTapBpmFallback) ? ctx.activeTrackBpm : ctx.manualTapBpm;
        ctx.selectedTrackTitle =
            !ctx.youtubeVideoTitle.empty() ? ctx.youtubeVideoTitle : std::string("YouTube Live Track");
        if (ytUrlBuffer_[0] != '\0' && !ctx.youtubePipActive) {
            ctx.openYouTubeRequested = true;
            ctx.requestedYouTubeUrl = std::string(ytUrlBuffer_.data());
        }
        ctx.requestScreen(ScreenId::MapMode);
    }

    ImGui::SetCursorScreenPos(ImVec2(conP0.x, conP0.y + conH + UIManager::dp(ctx, 10.0f)));

    // Tap-BPM Preset Slider when fallback is enabled
    if (ctx.youtubeTapBpmFallback || !ctx.audioCaptureActive) {
        ImGui::SetNextItemWidth(std::min(UIManager::dp(ctx, 280.0f), contentW * 0.55f));
        if (ImGui::SliderFloat("Fallback Tempo (BPM)##TapBpmSlider",
                               &ctx.manualTapBpm,
                               90.0f,
                               160.0f,
                               "%.0f BPM")) {
            ctx.manualTapBpm = std::clamp(ctx.manualTapBpm, 90.0f, 160.0f);
            if (ctx.youtubeModeActive) {
                ctx.activeTrackBpm = ctx.manualTapBpm;
            }
        }
        ImGui::Spacing();
    }

    // 4. Recent YouTube URL History List
    UIManager::drawNeonHeading("RECENT YOUTUBE URLS");
    if (ctx.profile == nullptr || ctx.profile->recentYouTubeUrls.empty()) {
        ImGui::TextColored(ImVec4(0.66f, 0.76f, 0.90f, 0.85f),
                           "No recent YouTube links yet. Paste a link above and tap Launch YouTube.");
        return;
    }

    for (std::size_t i = 0; i < ctx.profile->recentYouTubeUrls.size(); ++i) {
        const std::string& url = ctx.profile->recentYouTubeUrls[i];
        ImGui::PushID(static_cast<int>(i));
        char rowLabel[192];
        std::snprintf(rowLabel, sizeof(rowLabel), "%.150s##YtHist%zu", url.c_str(), i);
        if (UIManager::neonButton(rowLabel, ImVec2(contentW, btnH), false, true)) {
            std::snprintf(ytUrlBuffer_.data(), ytUrlBuffer_.size(), "%s", url.c_str());
        }
        ImGui::PopID();
    }
}

}  // namespace neon
