#include "ui/UIManager.hpp"

#include "core/InputManager.hpp"
#include "gameplay/VehicleController.hpp"

#include <imgui.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace neon {

namespace {
constexpr const char* kLaneNames[3] = {"LEFT", "CENTER", "RIGHT"};

const char* findRenderedTextEnd(const char* text) noexcept {
    if (!text) {
        return nullptr;
    }
    const char* p = text;
    while (*p != '\0') {
        if (p[0] == '#' && p[1] == '#') {
            return p;
        }
        ++p;
    }
    return p;
}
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
    const float clampedDensity = std::clamp(densityScale, 0.75f, 4.0f);
    const bool densityChanged = std::fabs(clampedDensity - densityScale_) > 0.01f;
    densityScale_ = clampedDensity;

    if (ImGui::GetCurrentContext() != nullptr) {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(widthPx_), static_cast<float>(heightPx_));
        io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
        if (densityChanged && initialized_) {
            applySynthwaveTheme(densityScale_);
        }
    }
}

void UIManager::shutdown() noexcept {
    if (initialized_) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui::DestroyContext();
        initialized_ = false;
    }
    hasEnteredInitialScreen_ = false;
    activeScreenId_ = ScreenId::Title;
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

    style.WindowRounding = 0.0f;
    style.ChildRounding = 2.0f;
    style.FrameRounding = 2.0f;
    style.GrabRounding = 2.0f;
    style.PopupRounding = 2.0f;
    style.ScrollbarRounding = 2.0f;
    style.WindowBorderSize = 1.5f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(12.0f, 10.0f);
    style.FramePadding = ImVec2(10.0f, 7.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ScrollbarSize = 14.0f;

    const float scale = std::clamp(densityScale * 0.72f, 1.0f, 2.5f);
    style.ScaleAllSizes(scale);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImVec4(0.039f, 0.043f, 0.094f, 0.80f);       // #0A0B18CC
    colors[ImGuiCol_ChildBg] = ImVec4(0.047f, 0.055f, 0.125f, 0.55f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.039f, 0.043f, 0.094f, 0.94f);
    colors[ImGuiCol_Border] = ImVec4(0.00f, 0.941f, 1.00f, 0.78f);          // Electric Cyan
    colors[ImGuiCol_Text] = ImVec4(0.95f, 0.97f, 1.00f, 1.00f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.60f, 0.72f, 0.70f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.08f, 0.09f, 0.20f, 0.88f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.16f, 0.34f, 0.94f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.22f, 0.10f, 0.34f, 0.96f);
    colors[ImGuiCol_Button] = ImVec4(0.14f, 0.07f, 0.24f, 0.90f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(1.00f, 0.00f, 0.498f, 0.85f);   // Hot Magenta
    colors[ImGuiCol_ButtonActive] = ImVec4(0.00f, 0.941f, 1.00f, 0.85f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.00f, 0.941f, 1.00f, 0.95f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(1.00f, 0.00f, 0.498f, 1.00f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.00f, 0.941f, 1.00f, 1.00f);
    colors[ImGuiCol_Header] = ImVec4(1.00f, 0.00f, 0.498f, 0.65f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(1.00f, 0.00f, 0.498f, 0.85f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.00f, 0.941f, 1.00f, 0.80f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.04f, 0.20f, 0.95f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.04f, 0.04f, 0.10f, 0.60f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.00f, 0.941f, 1.00f, 0.45f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1.00f, 0.00f, 0.498f, 0.75f);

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

IScreen* UIManager::screenForId(ScreenId id) noexcept {
    switch (id) {
        case ScreenId::Title:
            return &titleScreen_;
        case ScreenId::MainMenu:
            return &mainMenuScreen_;
        case ScreenId::MusicHub:
            return &musicHubScreen_;
        case ScreenId::Garage:
            return &garageScreen_;
        case ScreenId::MapMode:
            return &mapModeScreen_;
        case ScreenId::Settings:
            return &settingsScreen_;
        case ScreenId::Playing:
            return &hudScreen_;
        case ScreenId::Paused:
            return &pauseScreen_;
        case ScreenId::Results:
            return &resultsScreen_;
    }
    return &titleScreen_;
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

void UIManager::renderScreen(ScreenContext& ctx) noexcept {
    if (!initialized_) {
        return;
    }

    ctx.clearInteractiveRects();

    if (!hasEnteredInitialScreen_) {
        activeScreenId_ = ctx.activeScreen;
        if (IScreen* initial = screenForId(activeScreenId_)) {
            initial->onEnter(ctx);
        }
        hasEnteredInitialScreen_ = true;
    } else if (ctx.activeScreen != activeScreenId_) {
        if (IScreen* prev = screenForId(activeScreenId_)) {
            prev->onExit(ctx);
        }
        activeScreenId_ = ctx.activeScreen;
        if (IScreen* next = screenForId(activeScreenId_)) {
            next->onEnter(ctx);
        }
    }

    if (IScreen* current = screenForId(activeScreenId_)) {
        current->render(ctx);
    }

    for (std::size_t i = 0; i < interactiveRects_.size(); ++i) {
        interactiveRects_[i] = ctx.interactiveRects[i];
    }
}

float UIManager::uiScale(const ScreenContext& ctx) noexcept {
    const float density = std::isfinite(ctx.densityScale) ? ctx.densityScale : 2.0f;
    return std::clamp(density * 0.72f, 1.0f, 2.5f);
}

float UIManager::dp(const ScreenContext& ctx, float dpVal) noexcept {
    const float density = std::isfinite(ctx.densityScale) ? std::clamp(ctx.densityScale, 0.75f, 4.0f) : 2.0f;
    return dpVal * density;
}

float UIManager::touchMinHeight(const ScreenContext& ctx) noexcept {
    return dp(ctx, 48.0f);
}

void UIManager::recordWindowInteractive(ScreenContext& ctx) noexcept {
    const ImVec2 pos = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    ctx.addInteractiveRect(pos.x, pos.y, pos.x + size.x, pos.y + size.y);
}

void UIManager::drawChamferedRect(ImDrawList* draw,
                                  const ImVec2& p0,
                                  const ImVec2& p1,
                                  float chamfer,
                                  ImU32 fillCol,
                                  ImU32 borderCol,
                                  float thickness) noexcept {
    if (!draw) {
        return;
    }
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    if (w <= 1.0f || h <= 1.0f) {
        return;
    }

    const float c = std::clamp(chamfer, 0.0f, std::min(w, h) * 0.45f);
    if (c <= 0.5f) {
        if ((fillCol & IM_COL32_A_MASK) != 0u) {
            draw->AddRectFilled(p0, p1, fillCol);
        }
        if ((borderCol & IM_COL32_A_MASK) != 0u && thickness > 0.0f) {
            draw->AddRect(p0, p1, borderCol, 0.0f, 0, thickness);
        }
        return;
    }

    const ImVec2 pts[8] = {
        ImVec2(p0.x + c, p0.y),
        ImVec2(p1.x - c, p0.y),
        ImVec2(p1.x,     p0.y + c),
        ImVec2(p1.x,     p1.y - c),
        ImVec2(p1.x - c, p1.y),
        ImVec2(p0.x + c, p1.y),
        ImVec2(p0.x,     p1.y - c),
        ImVec2(p0.x,     p0.y + c),
    };

    if ((fillCol & IM_COL32_A_MASK) != 0u) {
        draw->AddConvexPolyFilled(pts, 8, fillCol);
    }
    if ((borderCol & IM_COL32_A_MASK) != 0u && thickness > 0.0f) {
        const ImU32 glowAlpha = ((borderCol >> IM_COL32_A_SHIFT) & 0xFFu) / 5u;
        const ImU32 glowCol = (borderCol & ~IM_COL32_A_MASK) | (glowAlpha << IM_COL32_A_SHIFT);
        draw->AddPolyline(pts, 8, glowCol, ImDrawFlags_Closed, thickness + 3.0f);
        draw->AddPolyline(pts, 8, borderCol, ImDrawFlags_Closed, thickness);
    }
}

bool UIManager::beginNeonPanel(const char* windowId,
                               const ImVec2& pos,
                               const ImVec2& size,
                               const ImVec2& pivot,
                               int windowFlags,
                               ScreenContext& ctx,
                               bool interactive,
                               ImU32 borderCol) noexcept {
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
    ImGuiWindowFlags finalFlags = static_cast<ImGuiWindowFlags>(windowFlags) |
                                  ImGuiWindowFlags_NoDecoration |
                                  ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoFocusOnAppearing |
                                  ImGuiWindowFlags_NoNav;

    if (size.x > 0.0f && size.y > 0.0f) {
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    } else {
        if (size.x > 0.0f || size.y > 0.0f) {
            ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        }
        finalFlags |= ImGuiWindowFlags_AlwaysAutoResize;
    }

    if (!interactive) {
        finalFlags |= ImGuiWindowFlags_NoInputs;
    }

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    const bool open = ImGui::Begin(windowId ? windowId : "##NeonPanel", nullptr, finalFlags);
    if (open) {
        const ImVec2 wPos = ImGui::GetWindowPos();
        const ImVec2 wSize = ImGui::GetWindowSize();
        if ((finalFlags & ImGuiWindowFlags_NoBackground) == 0 &&
            wSize.x > 2.0f && wSize.y > 2.0f) {
            const float chamfer = std::clamp(dp(ctx, 9.0f), 4.0f, std::min(wSize.x, wSize.y) * 0.25f);
            drawChamferedRect(ImGui::GetWindowDrawList(),
                              wPos,
                              ImVec2(wPos.x + wSize.x, wPos.y + wSize.y),
                              chamfer,
                              IM_COL32(10, 11, 24, 204),  // #0A0B18CC
                              borderCol,
                              std::max(1.25f, dp(ctx, 1.0f)));
        }
        if (interactive) {
            recordWindowInteractive(ctx);
        }
    }
    return open;
}

void UIManager::endNeonPanel() noexcept {
    ImGui::End();
    ImGui::PopStyleVar(1);
    ImGui::PopStyleColor(2);
}

void UIManager::drawNeonHeading(const char* text, const ImVec4& color) noexcept {
    if (!text || text[0] == '\0') {
        return;
    }
    ImFont* font = ImGui::GetFont();
    const float headingSize = ImGui::GetFontSize() * 1.18f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 textSize = font->CalcTextSizeA(headingSize, 2048.0f, 0.0f, text);
    ImDrawList* draw = ImGui::GetWindowDrawList();

    const ImU32 mainCol = ImGui::ColorConvertFloat4ToU32(color);
    const ImU32 glowCol = ImGui::ColorConvertFloat4ToU32(
        ImVec4(color.x, color.y, color.z, color.w * 0.28f));

    draw->AddText(font, headingSize, ImVec2(pos.x + 1.0f, pos.y + 1.0f), glowCol, text);
    draw->AddText(font, headingSize, pos, mainCol, text);

    const float availW = std::max(textSize.x, ImGui::GetContentRegionAvail().x);
    const float lineW = std::min(availW, textSize.x + 16.0f);
    const float lineY = pos.y + textSize.y + 2.0f;
    const ImU32 fadeCol = ImGui::ColorConvertFloat4ToU32(
        ImVec4(color.x, color.y, color.z, 0.0f));
    draw->AddRectFilledMultiColor(
        ImVec2(pos.x, lineY),
        ImVec2(pos.x + lineW, lineY + 2.0f),
        mainCol,
        fadeCol,
        fadeCol,
        mainCol);

    ImGui::Dummy(ImVec2(textSize.x, textSize.y + 6.0f));
}

bool UIManager::neonButton(const char* label,
                           const ImVec2& size,
                           bool primary,
                           bool enabled) noexcept {
    const char* safeLabel = (label && label[0] != '\0') ? label : "##NeonBtn";
    const char* textEnd = findRenderedTextEnd(safeLabel);
    const ImVec2 textSize = ImGui::CalcTextSize(safeLabel, textEnd);
    const ImGuiStyle& style = ImGui::GetStyle();

    const float w = (size.x > 0.0f)
                        ? size.x
                        : std::max(textSize.x + style.FramePadding.x * 2.6f, 64.0f);
    const float h = (size.y > 0.0f)
                        ? size.y
                        : std::max(textSize.y + style.FramePadding.y * 2.2f, 44.0f);

    if (!enabled) {
        ImGui::BeginDisabled(true);
    }
    const bool clicked = ImGui::InvisibleButton(safeLabel, ImVec2(w, h));
    if (!enabled) {
        ImGui::EndDisabled();
    }

    const bool hovered = enabled && ImGui::IsItemHovered();
    const bool held = enabled && ImGui::IsItemActive();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();

    ImU32 fillCol = IM_COL32(20, 24, 54, 222);
    ImU32 borderCol = IM_COL32(0, 240, 255, 200);
    ImU32 textCol = IM_COL32(238, 246, 255, 255);
    ImU32 accentCol = IM_COL32(0, 240, 255, 190);

    if (!enabled) {
        fillCol = IM_COL32(14, 16, 30, 178);
        borderCol = IM_COL32(95, 108, 138, 120);
        textCol = IM_COL32(145, 155, 180, 150);
        accentCol = IM_COL32(95, 108, 138, 80);
    } else if (primary) {
        if (held) {
            fillCol = IM_COL32(0, 140, 175, 242);
            borderCol = IM_COL32(0, 245, 255, 255);
            accentCol = IM_COL32(255, 0, 127, 255);
        } else if (hovered) {
            fillCol = IM_COL32(118, 16, 98, 240);
            borderCol = IM_COL32(255, 88, 185, 255);
            accentCol = IM_COL32(0, 240, 255, 245);
        } else {
            fillCol = IM_COL32(66, 12, 74, 228);
            borderCol = IM_COL32(255, 0, 127, 240);
            accentCol = IM_COL32(0, 240, 255, 210);
        }
    } else {
        if (held) {
            fillCol = IM_COL32(84, 16, 78, 238);
            borderCol = IM_COL32(255, 0, 127, 255);
            accentCol = IM_COL32(255, 0, 127, 255);
        } else if (hovered) {
            fillCol = IM_COL32(34, 42, 92, 235);
            borderCol = IM_COL32(0, 250, 255, 255);
            accentCol = IM_COL32(0, 250, 255, 240);
        }
    }

    const float chamfer = std::clamp(h * 0.22f, 4.0f, 12.0f);
    drawChamferedRect(draw, p0, p1, chamfer, fillCol, borderCol, held ? 2.2f : 1.6f);

    if (primary && enabled && w > 24.0f && h > 16.0f) {
        draw->AddRectFilled(
            ImVec2(p0.x + chamfer * 0.6f, p0.y + 5.0f),
            ImVec2(p0.x + chamfer * 0.6f + 3.0f, p1.y - 5.0f),
            accentCol,
            1.0f);
    }

    if (textEnd > safeLabel) {
        const ImVec2 textPos(
            p0.x + (w - textSize.x) * 0.5f,
            p0.y + (h - textSize.y) * 0.5f);
        draw->AddText(ImVec2(textPos.x + 1.0f, textPos.y + 1.0f),
                      IM_COL32(4, 6, 14, 175),
                      safeLabel,
                      textEnd);
        draw->AddText(textPos, textCol, safeLabel, textEnd);
    }

    return enabled && clicked;
}

void UIManager::drawNeonProgressBar(float fraction01,
                                    const ImVec2& size,
                                    ImU32 colLeft,
                                    ImU32 colRight,
                                    const char* overlayText) noexcept {
    const float f = std::isfinite(fraction01) ? std::clamp(fraction01, 0.0f, 1.0f) : 0.0f;
    const float w = (size.x > 0.0f) ? size.x : std::max(80.0f, ImGui::GetContentRegionAvail().x);
    const float h = (size.y > 0.0f) ? size.y : std::max(10.0f, ImGui::GetFrameHeight() * 0.65f);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImDrawList* draw = ImGui::GetWindowDrawList();

    const float chamfer = std::clamp(h * 0.25f, 2.0f, 7.0f);
    drawChamferedRect(draw,
                      p0,
                      p1,
                      chamfer,
                      IM_COL32(8, 10, 22, 225),
                      IM_COL32(0, 240, 255, 155),
                      1.2f);

    const float innerPad = 2.0f;
    const float innerW = std::max(0.0f, w - innerPad * 2.0f);
    const float fillW = innerW * f;
    if (fillW > 1.5f && h > innerPad * 2.0f + 1.0f) {
        const ImVec2 fp0(p0.x + innerPad, p0.y + innerPad);
        const ImVec2 fp1(p0.x + innerPad + fillW, p1.y - innerPad);
        draw->AddRectFilledMultiColor(fp0, fp1, colLeft, colRight, colRight, colLeft);
        draw->AddRectFilled(
            ImVec2(std::max(fp0.x, fp1.x - 2.5f), fp0.y),
            fp1,
            IM_COL32(255, 255, 255, 210));
    }

    if (overlayText && overlayText[0] != '\0') {
        const char* textEnd = findRenderedTextEnd(overlayText);
        const ImVec2 textSize = ImGui::CalcTextSize(overlayText, textEnd);
        const ImVec2 textPos(p0.x + (w - textSize.x) * 0.5f, p0.y + (h - textSize.y) * 0.5f);
        draw->AddText(ImVec2(textPos.x + 1.0f, textPos.y + 1.0f),
                      IM_COL32(4, 6, 14, 215),
                      overlayText,
                      textEnd);
        draw->AddText(textPos, IM_COL32(245, 250, 255, 255), overlayText, textEnd);
    }
}

void UIManager::drawBackHeader(ScreenContext& ctx,
                               const char* title,
                               ScreenId backTarget) noexcept {
    const float margin = dp(ctx, 14.0f);
    const float btnH = touchMinHeight(ctx);
    const float padY = dp(ctx, 8.0f);
    const float headerH = btnH + padY * 2.0f;
    const float headerW = std::max(dp(ctx, 280.0f), ctx.viewportWidth - margin * 2.0f);

    if (beginNeonPanel("##BackHeaderBar",
                       ImVec2(margin, margin),
                       ImVec2(headerW, headerH),
                       ImVec2(0.0f, 0.0f),
                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
                       ctx,
                       true,
                       IM_COL32(0, 240, 255, 215))) {
        const float backW = dp(ctx, 112.0f);
        if (neonButton("< BACK", ImVec2(backW, btnH), false, true)) {
            ctx.requestScreen(backTarget);
        }

        ImGui::SameLine(0.0f, dp(ctx, 16.0f));
        const float curY = ImGui::GetCursorPosY();
        const float textH = ImGui::GetTextLineHeight() * 1.18f;
        const float offsetY = std::max(0.0f, (btnH - textH) * 0.5f - dp(ctx, 2.0f));
        ImGui::SetCursorPosY(curY + offsetY);
        drawNeonHeading(title ? title : "", ImVec4(0.0f, 0.941f, 1.0f, 1.0f));

        if (ctx.profile != nullptr) {
            char walletBuf[64];
            std::snprintf(walletBuf,
                          sizeof(walletBuf),
                          "LV %u  |  %llu CR",
                          ctx.profile->level,
                          static_cast<unsigned long long>(ctx.profile->credits));
            const float rightTextW = ImGui::CalcTextSize(walletBuf).x;
            const float targetX = std::max(backW + dp(ctx, 180.0f),
                                           headerW - rightTextW - dp(ctx, 22.0f));
            ImGui::SameLine();
            ImGui::SetCursorPosX(targetX);
            ImGui::SetCursorPosY(padY + std::max(0.0f, (btnH - ImGui::GetTextLineHeight()) * 0.5f));
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.25f, 1.0f), "%s", walletBuf);
        }
    }
    endNeonPanel();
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
