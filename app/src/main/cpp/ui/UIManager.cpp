#include "ui/UIManager.hpp"

#include "core/InputManager.hpp"
#include "gameplay/VehicleController.hpp"

#include <imgui.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cstdio>

namespace neon {

namespace {
constexpr const char* kLaneNames[3] = {"LEFT", "CENTER", "RIGHT"};
}  // namespace

UIManager::~UIManager() {
    shutdown();
}

bool UIManager::init(int32_t widthPx, int32_t heightPx, float densityScale) {
    shutdown();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // Do not write imgui.ini to read-only cwd on Android
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

    setViewport(widthPx, heightPx, densityScale);
    applySynthwaveTheme(densityScale_);

    if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
        ImGui::DestroyContext();
        return false;
    }

    initialized_ = true;
    return true;
}

void UIManager::setViewport(int32_t widthPx, int32_t heightPx, float densityScale) noexcept {
    widthPx_ = std::max(1, widthPx);
    heightPx_ = std::max(1, heightPx);
    densityScale_ = std::max(0.75f, densityScale);

    if (ImGui::GetCurrentContext() != nullptr) {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(widthPx_), static_cast<float>(heightPx_));
        io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    }
}

void UIManager::shutdown() noexcept {
    if (initialized_) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui::DestroyContext();
        initialized_ = false;
    }
    for (auto& rect : interactiveRects_) {
        rect.active = false;
    }
}

void UIManager::feedTouchEvent(float x, float y, bool down) noexcept {
    if (!initialized_) {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(x, y);
    io.AddMouseButtonEvent(0, down);
}

bool UIManager::isPointInsideUi(float x, float y) const noexcept {
    for (const auto& rect : interactiveRects_) {
        if (rect.contains(x, y)) {
            return true;
        }
    }
    return false;
}

void UIManager::applySynthwaveTheme(float densityScale) noexcept {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle{};

    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.WindowBorderSize = 1.5f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(12.0f, 10.0f);
    style.FramePadding = ImVec2(10.0f, 7.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);

    const float scale = std::clamp(densityScale * 0.72f, 1.0f, 2.2f);
    style.ScaleAllSizes(scale);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImVec4(0.039f, 0.043f, 0.094f, 0.80f);      // #0A0B18CC
    colors[ImGuiCol_Border] = ImVec4(0.00f, 0.941f, 1.00f, 0.78f);         // Electric Cyan
    colors[ImGuiCol_Text] = ImVec4(0.95f, 0.97f, 1.00f, 1.00f);
    colors[ImGuiCol_Button] = ImVec4(0.14f, 0.07f, 0.24f, 0.90f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(1.00f, 0.00f, 0.498f, 0.85f);  // Hot Magenta
    colors[ImGuiCol_ButtonActive] = ImVec4(0.00f, 0.941f, 1.00f, 0.85f);
    colors[ImGuiCol_Header] = ImVec4(1.00f, 0.00f, 0.498f, 0.65f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.04f, 0.20f, 0.95f);

    ImGui::GetIO().FontGlobalScale = scale;
}

void UIManager::recordCurrentWindowRect(std::size_t slot) noexcept {
    if (slot >= interactiveRects_.size()) {
        return;
    }
    const ImVec2 pos = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    interactiveRects_[slot] = UiRect{
        .x0 = pos.x,
        .y0 = pos.y,
        .x1 = pos.x + size.x,
        .y1 = pos.y + size.y,
        .active = true,
    };
}

void UIManager::beginFrame(float dtSec) noexcept {
    if (!initialized_) {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = (dtSec > 0.0f) ? dtSec : (1.0f / 60.0f);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    for (auto& rect : interactiveRects_) {
        rect.active = false;
    }
}

void UIManager::renderPhase1Overlay(const FrameTimingStats& stats,
                                    VehicleController& vehicle,
                                    InputManager& input,
                                    const char* vehicleName) noexcept {
    if (!initialized_) {
        return;
    }

    const float pad = 14.0f * std::clamp(densityScale_ * 0.5f, 0.8f, 1.6f);
    const float buttonH = 38.0f * std::clamp(densityScale_ * 0.6f, 0.9f, 1.6f);

    // Top-Left Telemetry & FPS Pill (non-interactive display)
    ImGui::SetNextWindowPos(ImVec2(pad, pad), ImGuiCond_Always);
    constexpr ImGuiWindowFlags kHudFlags = ImGuiWindowFlags_NoDecoration |
                                           ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing |
                                           ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoMove;

    if (ImGui::Begin("##Phase1Telemetry", nullptr, kHudFlags)) {
        const int32_t laneIdx = std::clamp(vehicle.targetLane(), 0, 2);
        char line1[64];
        char line2[64];
        std::snprintf(line1, sizeof(line1), "NEON VELOCITY  |  %.0f FPS (%.2f ms)",
                      stats.fps, stats.frameTimeMs);
        std::snprintf(line2, sizeof(line2), "%s  |  LANE: %s  |  %.1f u/s",
                      vehicleName ? vehicleName : "VECTOR-84",
                      kLaneNames[laneIdx],
                      vehicle.forwardSpeed());

        ImGui::TextColored(ImVec4(0.0f, 0.941f, 1.0f, 1.0f), "%s", line1);
        ImGui::TextColored(ImVec4(1.0f, 0.28f, 0.68f, 1.0f), "%s", line2);
    }
    ImGui::End();

    // Top-Right Touch Scheme Switcher (interactive buttons)
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(widthPx_) - pad, pad),
                            ImGuiCond_Always,
                            ImVec2(1.0f, 0.0f));
    if (ImGui::Begin("##Phase1Controls", nullptr, kHudFlags)) {
        const ControlScheme current = input.controlScheme();

        auto schemeButton = [&](const char* label, ControlScheme scheme) {
            const bool selected = (current == scheme);
            if (selected) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.0f, 0.498f, 0.90f));
            }
            if (ImGui::Button(label, ImVec2(0.0f, buttonH))) {
                input.setControlScheme(scheme);
            }
            if (selected) {
                ImGui::PopStyleColor();
            }
        };

        schemeButton("SWIPE", ControlScheme::Swipe);
        ImGui::SameLine();
        schemeButton("TAP", ControlScheme::SplitTap);
        ImGui::SameLine();
        schemeButton("DRAG", ControlScheme::DirectDrag);
        ImGui::SameLine();
        if (ImGui::Button("RESET", ImVec2(0.0f, buttonH))) {
            vehicle.reset(1);
        }

        recordCurrentWindowRect(0);
    }
    ImGui::End();

    // Subtle bottom lane-guide bar when Direct 3-Lane Drag mode is active
    if (input.controlScheme() == ControlScheme::DirectDrag) {
        const float barHeight = 52.0f * std::clamp(densityScale_ * 0.55f, 0.9f, 1.5f);
        const float barWidth = static_cast<float>(widthPx_) * 0.76f;
        ImGui::SetNextWindowPos(
            ImVec2(static_cast<float>(widthPx_) * 0.5f,
                   static_cast<float>(heightPx_) - pad),
            ImGuiCond_Always,
            ImVec2(0.5f, 1.0f));
        ImGui::SetNextWindowSize(ImVec2(barWidth, barHeight), ImGuiCond_Always);
        if (ImGui::Begin("##DirectDragGuide", nullptr, kHudFlags | ImGuiWindowFlags_NoInputs)) {
            const float third = barWidth / 3.0f;
            const int32_t lane = vehicle.targetLane();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 winPos = ImGui::GetWindowPos();
            for (int i = 0; i < 3; ++i) {
                const float xA = winPos.x + static_cast<float>(i) * third + 6.0f;
                const float xB = winPos.x + static_cast<float>(i + 1) * third - 6.0f;
                const ImU32 fill = (i == lane) ? IM_COL32(255, 0, 127, 130) : IM_COL32(0, 240, 255, 35);
                const ImU32 border = (i == lane) ? IM_COL32(255, 0, 127, 240) : IM_COL32(0, 240, 255, 140);
                draw->AddRectFilled(ImVec2(xA, winPos.y + 6.0f), ImVec2(xB, winPos.y + barHeight - 6.0f), fill, 6.0f);
                draw->AddRect(ImVec2(xA, winPos.y + 6.0f), ImVec2(xB, winPos.y + barHeight - 6.0f), border, 6.0f, 0, 1.5f);
            }
        }
        ImGui::End();
    }
}

void UIManager::renderPhase2AudioOverlay(const AudioOverlayState& audioState,
                                         AudioOverlayActions& outActions) noexcept {
    outActions = AudioOverlayActions{};
    if (!initialized_) {
        return;
    }

    const float pad = 14.0f * std::clamp(densityScale_ * 0.5f, 0.8f, 1.6f);
    const float buttonH = 34.0f * std::clamp(densityScale_ * 0.55f, 0.85f, 1.45f);
    constexpr ImGuiWindowFlags kHudFlags = ImGuiWindowFlags_NoDecoration |
                                           ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing |
                                           ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoMove;

    ImGui::SetNextWindowPos(ImVec2(pad, pad * 6.0f), ImGuiCond_Always);
    if (ImGui::Begin("##Phase2AudioDeck", nullptr, kHudFlags)) {
        const int curSec = static_cast<int>(audioState.playbackTimeSec);
        const int totSec = static_cast<int>(audioState.durationSec);
        char line[128];
        if (audioState.isLoading) {
            std::snprintf(line, sizeof(line), "SYNTH ENGINE  |  Generating %s...",
                          audioState.trackTitle ? audioState.trackTitle : "Track");
        } else {
            std::snprintf(line, sizeof(line), "%s (%s)  |  %.1f BPM  |  %d:%02d / %d:%02d",
                          audioState.trackTitle ? audioState.trackTitle : "Track",
                          audioState.musicalKey ? audioState.musicalKey : "",
                          audioState.detectedBpm,
                          curSec / 60, curSec % 60,
                          totSec / 60, totSec % 60);
        }
        ImGui::TextColored(ImVec4(0.0f, 0.941f, 1.0f, 1.0f), "%s", line);

        char mapInfo[96];
        std::snprintf(mapInfo, sizeof(mapInfo), "BeatMap: %zu orbs  |  %zu barriers",
                      audioState.beatCount, audioState.obstacleCount);
        ImGui::TextColored(ImVec4(0.75f, 0.82f, 0.95f, 0.90f), "%s", mapInfo);

        if (ImGui::Button("<<", ImVec2(0.0f, buttonH))) {
            outActions.trackStepDelta = -1;
        }
        ImGui::SameLine();
        if (ImGui::Button(audioState.isPlaying ? "PAUSE" : "PLAY", ImVec2(0.0f, buttonH))) {
            outActions.togglePlayPause = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(">>", ImVec2(0.0f, buttonH))) {
            outActions.trackStepDelta = +1;
        }
        ImGui::SameLine();
        if (ImGui::Button("+15s", ImVec2(0.0f, buttonH))) {
            outActions.seekRequested = true;
            outActions.seekTargetSec = audioState.playbackTimeSec + 15.0;
        }
        ImGui::SameLine();
        if (ImGui::Button("ORB", ImVec2(0.0f, buttonH))) {
            outActions.triggerOrbSfx = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("CRASH", ImVec2(0.0f, buttonH))) {
            outActions.triggerCrashSfx = true;
        }

        // 32-band KissFFT equalizer strip rendered cleanly via DrawList
        if (audioState.spectrum != nullptr) {
            const float eqW = 240.0f * std::clamp(densityScale_ * 0.55f, 0.9f, 1.5f);
            const float eqH = 34.0f * std::clamp(densityScale_ * 0.55f, 0.9f, 1.5f);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(eqW, eqH));
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(p0, ImVec2(p0.x + eqW, p0.y + eqH), IM_COL32(8, 10, 24, 180), 4.0f);
            const float barSlot = eqW / static_cast<float>(FFTConstants::kNumBands);
            for (std::size_t b = 0; b < FFTConstants::kNumBands; ++b) {
                const float level = std::clamp(audioState.spectrum->bands[b], 0.02f, 1.0f);
                const float bx0 = p0.x + static_cast<float>(b) * barSlot + 1.0f;
                const float bx1 = bx0 + std::max(2.0f, barSlot - 2.0f);
                const float by1 = p0.y + eqH - 2.0f;
                const float by0 = by1 - level * (eqH - 4.0f);
                const ImU32 col = (b < 8u)
                                      ? IM_COL32(255, 0, 127, 235)
                                      : IM_COL32(0, 240, 255, 225);
                draw->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), col, 1.5f);
            }
        }

        recordCurrentWindowRect(1);
    }
    ImGui::End();
}

void UIManager::renderPhase3RaceHud(const RaceHudState& hudState,
                                    RaceHudActions& outActions) noexcept {
    outActions = RaceHudActions{};
    if (!initialized_ || !hudState.score) {
        return;
    }

    const RaceScoreState& s = *hudState.score;
    const RaceModeConfig modeCfg = getRaceModeConfig(hudState.mode);
    const float pad = 14.0f * std::clamp(densityScale_ * 0.5f, 0.8f, 1.6f);
    const float buttonH = 34.0f * std::clamp(densityScale_ * 0.55f, 0.85f, 1.45f);

    constexpr ImGuiWindowFlags kHudFlags = ImGuiWindowFlags_NoDecoration |
                                           ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing |
                                           ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoMove;

    // Top-Center: Song Progress + Shield Energy Bar + Mode Selector
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(widthPx_) * 0.5f, pad),
                            ImGuiCond_Always,
                            ImVec2(0.5f, 0.0f));
    if (ImGui::Begin("##Phase3TopCenter", nullptr, kHudFlags)) {
        const float barW = std::min(340.0f * std::clamp(densityScale_ * 0.55f, 0.9f, 1.45f),
                                    static_cast<float>(widthPx_) * 0.34f);

        const float progress = (s.trackDurationSec > 0.0)
                                   ? std::clamp(static_cast<float>(s.elapsedSec / s.trackDurationSec), 0.0f, 1.0f)
                                   : 0.0f;

        char scoreLine[96];
        if (s.isOverdrive) {
            std::snprintf(scoreLine, sizeof(scoreLine), "SCORE %llu  |  %ux OVERDRIVE (%u STREAK)",
                          static_cast<unsigned long long>(s.score),
                          s.multiplier,
                          s.combo);
            ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.22f, 1.0f), "%s", scoreLine);
        } else {
            std::snprintf(scoreLine, sizeof(scoreLine), "SCORE %llu  |  x%u  |  %u STREAK",
                          static_cast<unsigned long long>(s.score),
                          s.multiplier,
                          s.combo);
            ImGui::TextColored(ImVec4(0.0f, 0.941f, 1.0f, 1.0f), "%s", scoreLine);
        }

        // Song progress bar
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.0f, 0.941f, 1.0f, 0.92f));
        ImGui::ProgressBar(progress, ImVec2(barW, 7.0f * std::clamp(densityScale_ * 0.5f, 0.9f, 1.4f)), "");
        ImGui::PopStyleColor();

        // Shield energy bar (mode-aware)
        if (modeCfg.id == RaceModeId::Standard) {
            char shieldTxt[48];
            std::snprintf(shieldTxt, sizeof(shieldTxt), "SHIELD %.0f%%", s.shieldEnergy * 100.0f);
            const ImVec4 shieldCol = (s.shieldEnergy > 0.3f)
                                         ? ImVec4(0.15f, 0.95f, 0.58f, 0.95f)
                                         : ImVec4(1.0f, 0.22f, 0.16f, 0.95f);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, shieldCol);
            ImGui::ProgressBar(s.shieldEnergy,
                               ImVec2(barW, 13.0f * std::clamp(densityScale_ * 0.5f, 0.9f, 1.4f)),
                               shieldTxt);
            ImGui::PopStyleColor();
        } else if (modeCfg.id == RaceModeId::Hardcore) {
            char hcTxt[64];
            float fill = s.shieldEnergy;
            if (s.shieldEnergy >= 0.5f) {
                std::snprintf(hcTxt, sizeof(hcTxt), "1-HIT SHIELD READY");
            } else {
                fill = (s.hardcoreRechargeTarget > 0)
                           ? static_cast<float>(s.hardcoreCleanBeats) /
                                 static_cast<float>(s.hardcoreRechargeTarget)
                           : 0.0f;
                std::snprintf(hcTxt, sizeof(hcTxt), "SHIELD BROKEN  %u / %u BEATS",
                              s.hardcoreCleanBeats, s.hardcoreRechargeTarget);
            }
            const ImVec4 hcCol = (s.shieldEnergy >= 0.5f)
                                     ? ImVec4(1.0f, 0.62f, 0.10f, 0.95f)
                                     : ImVec4(1.0f, 0.16f, 0.18f, 0.95f);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, hcCol);
            ImGui::ProgressBar(std::clamp(fill, 0.0f, 1.0f),
                               ImVec2(barW, 13.0f * std::clamp(densityScale_ * 0.5f, 0.9f, 1.4f)),
                               hcTxt);
            ImGui::PopStyleColor();
        } else if (modeCfg.id == RaceModeId::Zen) {
            ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.85f, 0.95f), "ZEN MODE  |  NO FAIL CRUISE");
        } else {
            ImGui::TextColored(ImVec4(0.95f, 0.75f, 1.0f, 0.95f), "CINEMATIC AUTO-PILOT");
        }

        // 4-Way Race Mode Selector Pills
        auto modeButton = [&](const char* label, RaceModeId m) {
            const bool selected = (hudState.mode == m);
            if (selected) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.0f, 0.498f, 0.92f));
            }
            if (ImGui::Button(label, ImVec2(0.0f, buttonH))) {
                if (!selected) {
                    outActions.modeChangeRequested = true;
                    outActions.requestedMode = m;
                }
            }
            if (selected) {
                ImGui::PopStyleColor();
            }
        };

        modeButton("STD", RaceModeId::Standard);
        ImGui::SameLine();
        modeButton("ZEN", RaceModeId::Zen);
        ImGui::SameLine();
        modeButton("HC", RaceModeId::Hardcore);
        ImGui::SameLine();
        modeButton("CIN", RaceModeId::Cinematic);
        ImGui::SameLine();
        if (ImGui::Button("RESTART", ImVec2(0.0f, buttonH))) {
            outActions.restartRequested = true;
        }

        recordCurrentWindowRect(2);
    }
    ImGui::End();

    // Center-Lower Transient Hit Judgment Callout (non-interactive)
    if (s.judgmentTimerSec > 0.0f && s.latestJudgment != HitJudgment::None &&
        !s.isFailed && !s.isFinished && !modeCfg.isMinimalHud) {
        ImGui::SetNextWindowPos(
            ImVec2(static_cast<float>(widthPx_) * 0.5f, static_cast<float>(heightPx_) * 0.72f),
            ImGuiCond_Always,
            ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.0f);
        if (ImGui::Begin("##HitCallout", nullptr,
                         kHudFlags | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground)) {
            const char* label = "PERFECT";
            ImVec4 col(0.0f, 1.0f, 0.92f, 1.0f);
            if (s.latestJudgment == HitJudgment::Good) {
                label = "GOOD";
                col = ImVec4(1.0f, 0.85f, 0.22f, 1.0f);
            } else if (s.latestJudgment == HitJudgment::Miss) {
                label = "MISS";
                col = ImVec4(1.0f, 0.25f, 0.35f, 1.0f);
            }
            if (s.isOverdrive && s.latestJudgment == HitJudgment::Perfect) {
                label = "OVERDRIVE PERFECT!";
                col = ImVec4(1.0f, 0.90f, 0.25f, 1.0f);
            }
            col.w = std::clamp(s.judgmentTimerSec * 2.2f, 0.0f, 1.0f);
            ImGui::TextColored(col, "%s", label);
        }
        ImGui::End();
    }

    // Race End / DNF Banner (Interactive Retry / Next Track)
    if (s.isFailed || s.isFinished) {
        ImGui::SetNextWindowPos(
            ImVec2(static_cast<float>(widthPx_) * 0.5f, static_cast<float>(heightPx_) * 0.50f),
            ImGuiCond_Always,
            ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("##RaceEndBanner", nullptr, kHudFlags)) {
            if (s.isFailed) {
                ImGui::TextColored(ImVec4(1.0f, 0.22f, 0.25f, 1.0f),
                                   "SHIELD DEPLETED  —  DNF (%s)", modeCfg.name);
            } else {
                ImGui::TextColored(ImVec4(0.0f, 0.98f, 0.72f, 1.0f),
                                   "RACE COMPLETE  —  %s (%s)",
                                   hudState.trackTitle ? hudState.trackTitle : "Track",
                                   modeCfg.name);
            }

            const float accPct = (s.totalOrbsSeen > 0)
                                     ? (100.0f * (static_cast<float>(s.perfectCount) +
                                                  0.6f * static_cast<float>(s.goodCount)) /
                                        static_cast<float>(s.totalOrbsSeen))
                                     : 0.0f;
            char statsBuf[128];
            std::snprintf(statsBuf, sizeof(statsBuf),
                          "Score: %llu  |  Acc: %.1f%%  |  Max Combo: %u  |  P:%u G:%u M:%u",
                          static_cast<unsigned long long>(s.score),
                          accPct,
                          s.maxCombo,
                          s.perfectCount,
                          s.goodCount,
                          s.missCount);
            ImGui::Text("%s", statsBuf);

            if (ImGui::Button("PLAY AGAIN", ImVec2(0.0f, buttonH * 1.15f))) {
                outActions.restartRequested = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("NEXT TRACK", ImVec2(0.0f, buttonH * 1.15f))) {
                outActions.nextTrackRequested = true;
            }

            recordCurrentWindowRect(3);
        }
        ImGui::End();
    }
}

void UIManager::renderPhase4RosterOverlay(const RosterOverlayState& rosterState,
                                          RosterOverlayActions& outActions) noexcept {
    outActions = RosterOverlayActions{};
    if (!initialized_) {
        return;
    }

    const float pad = 14.0f * std::clamp(densityScale_ * 0.5f, 0.8f, 1.6f);
    const float buttonH = 32.0f * std::clamp(densityScale_ * 0.55f, 0.85f, 1.40f);
    constexpr ImGuiWindowFlags kHudFlags = ImGuiWindowFlags_NoDecoration |
                                           ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing |
                                           ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoMove;

    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(widthPx_) - pad, pad * 6.0f),
                            ImGuiCond_Always,
                            ImVec2(1.0f, 0.0f));
    if (ImGui::Begin("##Phase4RosterBar", nullptr, kHudFlags)) {
        const VehicleSpec& vSpec = Catalog::vehicle(rosterState.vehicleId);
        const MapSpec& mSpec = Catalog::map(rosterState.mapId);
        const PaletteSpec& pSpec = Catalog::palette(rosterState.paletteId);

        if (ImGui::Button("<##VehPrev", ImVec2(0.0f, buttonH))) {
            outActions.vehicleDelta = -1;
        }
        ImGui::SameLine();
        if (ImGui::Button(">##VehNext", ImVec2(0.0f, buttonH))) {
            outActions.vehicleDelta = +1;
        }
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.0f, 0.941f, 1.0f, 1.0f), "CAR: %s", vSpec.displayName);

        if (ImGui::Button("<##MapPrev", ImVec2(0.0f, buttonH))) {
            outActions.mapDelta = -1;
        }
        ImGui::SameLine();
        if (ImGui::Button(">##MapNext", ImVec2(0.0f, buttonH))) {
            outActions.mapDelta = +1;
        }
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.36f, 0.76f, 1.0f), "MAP: %s", mSpec.displayName);

        if (ImGui::Button("<##PalPrev", ImVec2(0.0f, buttonH))) {
            outActions.paletteDelta = -1;
        }
        ImGui::SameLine();
        if (ImGui::Button(">##PalNext", ImVec2(0.0f, buttonH))) {
            outActions.paletteDelta = +1;
        }
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.95f, 0.86f, 0.35f, 1.0f), "PAL: %s", pSpec.displayName);

        recordCurrentWindowRect(4);
    }
    ImGui::End();
}

void UIManager::endFrame() noexcept {
    if (!initialized_) {
        return;
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

}  // namespace neon
