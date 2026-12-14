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
                                    InputManager& input) noexcept {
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
        std::snprintf(line2, sizeof(line2), "VECTOR-84  |  LANE: %s  |  %.1f u/s",
                      kLaneNames[laneIdx], vehicle.forwardSpeed());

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

void UIManager::endFrame() noexcept {
    if (!initialized_) {
        return;
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

}  // namespace neon
