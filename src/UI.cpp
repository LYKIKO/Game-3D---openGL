// src/UI.cpp
#include "UI.h"
#include "Game.h"
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr float kPi = 3.14159265f;

struct ThemePalette {
    const char* name;
    ImU32 accent;
    ImU32 accentHover;
    ImU32 accentGlow;
    ImVec4 accentVec;
};

const ThemePalette kThemes[] = {
    { "Blue",    IM_COL32(37,  99,  235, 255), IM_COL32(59,  130, 246, 255), IM_COL32(96,  165, 250, 255), ImVec4(0.145f, 0.388f, 0.922f, 1.0f) },
    { "Cyan",    IM_COL32(8,   145, 178, 255), IM_COL32(6,   182, 212, 255), IM_COL32(103, 232, 249, 255), ImVec4(0.031f, 0.569f, 0.698f, 1.0f) },
    { "Crimson", IM_COL32(220, 38,  38,  255), IM_COL32(239, 68,  68,  255), IM_COL32(252, 165, 165, 255), ImVec4(0.863f, 0.149f, 0.149f, 1.0f) },
    { "Emerald", IM_COL32(5,   150, 105, 255), IM_COL32(16,  185, 129, 255), IM_COL32(110, 231, 183, 255), ImVec4(0.020f, 0.588f, 0.412f, 1.0f) },
};
constexpr int kThemeCount = static_cast<int>(sizeof(kThemes) / sizeof(kThemes[0]));

// Shared modern dark glass surface tokens
constexpr ImU32 kColObsidian      = IM_COL32(7,   10,  16,  255);
constexpr ImU32 kColPanelGlass    = IM_COL32(11,  15,  23,  228);
constexpr ImU32 kColSidebarGlass  = IM_COL32(8,   11,  17,  240);
constexpr ImU32 kColSurface       = IM_COL32(19,  25,  38,  218);
constexpr ImU32 kColSurfaceHover  = IM_COL32(27,  36,  54,  238);
constexpr ImU32 kColTrack         = IM_COL32(29,  38,  56,  235);
constexpr ImU32 kColBorderSoft    = IM_COL32(255, 255, 255, 22);
constexpr ImU32 kColBorderStrong  = IM_COL32(255, 255, 255, 48);
constexpr ImU32 kColTextPrimary   = IM_COL32(248, 250, 252, 255);
constexpr ImU32 kColTextSecondary = IM_COL32(148, 163, 184, 255);
constexpr ImU32 kColTextMuted     = IM_COL32(100, 116, 139, 255);
constexpr ImU32 kColDanger        = IM_COL32(239, 68,  68,  255);
constexpr ImU32 kColDangerBg      = IM_COL32(127, 29,  29,  165);
constexpr ImU32 kColGood          = IM_COL32(34,  197, 94,  255);
constexpr ImU32 kColWarn          = IM_COL32(245, 158, 11,  255);

inline float EaseOutCubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

inline ImU32 WithAlpha(ImU32 col, float mul) {
    mul = std::clamp(mul, 0.0f, 1.0f);
    ImU32 a = (col >> IM_COL32_A_SHIFT) & 0xFFu;
    ImU32 outA = static_cast<ImU32>(std::clamp(static_cast<float>(a) * mul, 0.0f, 255.0f));
    return (col & ~IM_COL32_A_MASK) | (outA << IM_COL32_A_SHIFT);
}

inline ImU32 LerpColor(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto lerpCh = [&](int shift) -> ImU32 {
        float ca = static_cast<float>((a >> shift) & 0xFFu);
        float cb = static_cast<float>((b >> shift) & 0xFFu);
        return static_cast<ImU32>(std::clamp(ca + (cb - ca) * t, 0.0f, 255.0f));
    };
    return (lerpCh(IM_COL32_R_SHIFT) << IM_COL32_R_SHIFT) |
           (lerpCh(IM_COL32_G_SHIFT) << IM_COL32_G_SHIFT) |
           (lerpCh(IM_COL32_B_SHIFT) << IM_COL32_B_SHIFT) |
           (lerpCh(IM_COL32_A_SHIFT) << IM_COL32_A_SHIFT);
}

ImVec2 MeasureText(ImFont* font, float sizePx, const char* text) {
    if (!text) return ImVec2(0.0f, 0.0f);
    if (font) return font->CalcTextSizeA(sizePx, FLT_MAX, 0.0f, text);
    return ImGui::CalcTextSize(text);
}

void DrawTextAt(ImDrawList* dl, ImFont* font, float sizePx, const ImVec2& pos, ImU32 col, const char* text) {
    if (!text || !*text) return;
    if (font) dl->AddText(font, sizePx, pos, col, text);
    else dl->AddText(pos, col, text);
}

void DrawTextVCentered(ImDrawList* dl, ImFont* font, float sizePx, float x, float yCenter, ImU32 col, const char* text) {
    ImVec2 sz = MeasureText(font, sizePx, text);
    DrawTextAt(dl, font, sizePx, ImVec2(x, std::floor(yCenter - sz.y * 0.5f)), col, text);
}

void DrawTextCentered(ImDrawList* dl, ImFont* font, float sizePx, const ImVec2& pMin, const ImVec2& pMax, ImU32 col, const char* text) {
    ImVec2 sz = MeasureText(font, sizePx, text);
    float x = std::floor((pMin.x + pMax.x - sz.x) * 0.5f);
    float y = std::floor((pMin.y + pMax.y - sz.y) * 0.5f);
    DrawTextAt(dl, font, sizePx, ImVec2(x, y), col, text);
}

void DrawTextRight(ImDrawList* dl, ImFont* font, float sizePx, float rightX, float yCenter, ImU32 col, const char* text) {
    ImVec2 sz = MeasureText(font, sizePx, text);
    DrawTextAt(dl, font, sizePx, ImVec2(std::floor(rightX - sz.x), std::floor(yCenter - sz.y * 0.5f)), col, text);
}

void DrawGlow(ImDrawList* dl, const ImVec2& pMin, const ImVec2& pMax, float rounding, ImU32 col, float intensity, float s) {
    if (intensity <= 0.005f) return;
    for (int i = 1; i <= 3; ++i) {
        float expand = static_cast<float>(i) * 3.0f * s;
        float a = intensity * (0.14f / static_cast<float>(i));
        dl->AddRect(
            ImVec2(pMin.x - expand, pMin.y - expand),
            ImVec2(pMax.x + expand, pMax.y + expand),
            WithAlpha(col, a),
            rounding + expand * 0.6f,
            0,
            2.2f * s
        );
    }
}

void DrawChevronRight(ImDrawList* dl, const ImVec2& center, float size, ImU32 col, float thickness) {
    dl->AddLine(ImVec2(center.x - size * 0.45f, center.y - size * 0.7f),
                ImVec2(center.x + size * 0.35f, center.y), col, thickness);
    dl->AddLine(ImVec2(center.x + size * 0.35f, center.y),
                ImVec2(center.x - size * 0.45f, center.y + size * 0.7f), col, thickness);
}

ImU32 FpsColor(float fps) {
    if (fps >= 58.0f) return kColGood;
    if (fps >= 30.0f) return kColWarn;
    return kColDanger;
}

std::string FormatAnimLabel(const char* raw) {
    if (!raw || !*raw) return "IDLE";
    std::string out(raw);
    for (char& c : out) {
        if (c == '_') c = ' ';
        else if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return out;
}

const char* PresetDisplayName(int idx) {
    switch (idx) {
        case 0: return "LOW";
        case 1: return "MEDIUM";
        case 2: return "HIGH";
        case 3: return "ULTRA";
        case 4: return "CINEMATIC";
        case 5: return "CUSTOM";
        case 6: return "AUTO";
        default: return "CUSTOM";
    }
}

ImFont* TryLoadFont(ImGuiIO& io, const std::vector<const char*>& candidates, float sizePx) {
    for (const char* path : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec) && std::filesystem::is_regular_file(path, ec)) {
            if (ImFont* f = io.Fonts->AddFontFromFileTTF(path, sizePx)) {
                return f;
            }
        }
    }
    return nullptr;
}

void DrawSparkline(ImDrawList* dl, const ImVec2& pMin, const ImVec2& pMax,
                   const float* history, int head, int count, int capacity,
                   ImU32 lineCol, float targetFps, float alpha, float s) {
    const float w = pMax.x - pMin.x;
    const float h = pMax.y - pMin.y;
    if (w <= 4.0f || h <= 4.0f || count < 2) return;

    float maxVal = std::max(targetFps > 0.0f ? targetFps * 1.15f : 0.0f, 75.0f);
    for (int i = 0; i < count; ++i) {
        int idx = (head - count + i + capacity) % capacity;
        maxVal = std::max(maxVal, history[idx] * 1.12f);
    }

    // Optional FPS target reference line
    if (targetFps > 0.0f && targetFps < maxVal) {
        float y = pMax.y - (targetFps / maxVal) * h;
        dl->AddLine(ImVec2(pMin.x, y), ImVec2(pMax.x, y), WithAlpha(kColTextMuted, 0.35f * alpha), 1.0f);
    }

    std::vector<ImVec2> pts;
    pts.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        int idx = (head - count + i + capacity) % capacity;
        float norm = std::clamp(history[idx] / maxVal, 0.0f, 1.0f);
        float px = pMin.x + (static_cast<float>(i) / static_cast<float>(count - 1)) * w;
        float py = pMax.y - norm * (h - 2.0f * s) - 1.0f * s;
        pts.emplace_back(px, py);
    }

    // Translucent area fill under line
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        ImVec2 quad[4] = {
            pts[i],
            pts[i + 1],
            ImVec2(pts[i + 1].x, pMax.y),
            ImVec2(pts[i].x, pMax.y)
        };
        dl->AddConvexPolyFilled(quad, 4, WithAlpha(lineCol, 0.14f * alpha));
    }

    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), WithAlpha(lineCol, 0.92f * alpha), 0, 1.7f * s);
    dl->AddCircleFilled(pts.back(), 2.8f * s, WithAlpha(lineCol, alpha));
}

void DrawKeycap(ImDrawList* dl, ImFont* font, float sizePx, float& cursorX, float centerY,
                const char* keyLabel, const char* actionLabel, float alpha, float s) {
    ImVec2 keySz = MeasureText(font, sizePx * 0.85f, keyLabel);
    float kw = std::max(keySz.x + 12.0f * s, 22.0f * s);
    float kh = 20.0f * s;
    ImVec2 kMin(cursorX, centerY - kh * 0.5f);
    ImVec2 kMax(cursorX + kw, centerY + kh * 0.5f);

    dl->AddRectFilled(kMin, kMax, WithAlpha(IM_COL32(30, 41, 59, 230), alpha), 4.0f * s);
    dl->AddRect(kMin, kMax, WithAlpha(kColBorderStrong, alpha), 4.0f * s, 0, 1.0f);
    DrawTextCentered(dl, font, sizePx * 0.85f, kMin, kMax, WithAlpha(kColTextPrimary, alpha), keyLabel);

    cursorX = kMax.x + 6.0f * s;
    ImVec2 actSz = MeasureText(font, sizePx * 0.88f, actionLabel);
    DrawTextVCentered(dl, font, sizePx * 0.88f, cursorX, centerY, WithAlpha(kColTextSecondary, alpha), actionLabel);
    cursorX += actSz.x + 16.0f * s;
}

} // namespace

bool UI::Init(GLFWwindow* window) {
    if (!window) return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    LoadFonts();
    ApplyImGuiStyle();

    if (!ImGui_ImplGlfw_InitForOpenGL(window, true)) return false;
    if (!ImGui_ImplOpenGL3_Init("#version 460")) return false;
    return true;
}

void UI::LoadFonts() {
    ImGuiIO& io = ImGui::GetIO();

    m_FontBody = TryLoadFont(io, {
        "assets/fonts/Inter-Regular.ttf",
        "assets/fonts/Roboto-Regular.ttf",
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf"
    }, m_BaseBodyPx);

    m_FontSemiBold = TryLoadFont(io, {
        "assets/fonts/Inter-SemiBold.ttf",
        "assets/fonts/Roboto-Medium.ttf",
        "C:/Windows/Fonts/seguisb.ttf",
        "C:/Windows/Fonts/segoeuib.ttf",
        "C:/Windows/Fonts/arialbd.ttf"
    }, m_BaseSemiPx);

    m_FontTitle = TryLoadFont(io, {
        "assets/fonts/Inter-Bold.ttf",
        "assets/fonts/Montserrat-Bold.ttf",
        "C:/Windows/Fonts/segoeuib.ttf",
        "C:/Windows/Fonts/arialbd.ttf"
    }, m_BaseTitlePx);

    m_FontMono = TryLoadFont(io, {
        "assets/fonts/JetBrainsMono-Medium.ttf",
        "C:/Windows/Fonts/consolab.ttf",
        "C:/Windows/Fonts/consola.ttf"
    }, m_BaseMonoPx);

    if (!m_FontBody)     m_FontBody     = io.Fonts->AddFontDefault();
    if (!m_FontSemiBold) m_FontSemiBold = m_FontBody;
    if (!m_FontTitle)    m_FontTitle    = m_FontSemiBold;
    if (!m_FontMono)     m_FontMono     = m_FontBody;

    io.FontDefault = m_FontBody;
}

void UI::ApplyImGuiStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    style.WindowRounding    = 8.0f;
    style.ChildRounding     = 6.0f;
    style.FrameRounding     = 6.0f;
    style.PopupRounding     = 6.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding      = 6.0f;
    style.TabRounding       = 6.0f;
    style.WindowBorderSize  = 1.0f;
    style.FrameBorderSize   = 0.0f;
    style.WindowPadding     = ImVec2(14.0f, 12.0f);
    style.FramePadding      = ImVec2(10.0f, 6.0f);
    style.ItemSpacing       = ImVec2(8.0f, 7.0f);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]             = ImVec4(0.97f, 0.98f, 0.99f, 1.00f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.50f, 0.56f, 0.65f, 1.00f);
    c[ImGuiCol_WindowBg]         = ImVec4(0.043f, 0.059f, 0.090f, 0.94f);
    c[ImGuiCol_ChildBg]          = ImVec4(0.06f, 0.08f, 0.12f, 0.70f);
    c[ImGuiCol_PopupBg]          = ImVec4(0.05f, 0.07f, 0.11f, 0.96f);
    c[ImGuiCol_Border]           = ImVec4(1.00f, 1.00f, 1.00f, 0.09f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.09f, 0.12f, 0.18f, 1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.13f, 0.17f, 0.25f, 1.00f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.16f, 0.21f, 0.31f, 1.00f);
    c[ImGuiCol_TitleBg]          = ImVec4(0.04f, 0.05f, 0.08f, 1.00f);
    c[ImGuiCol_TitleBgActive]    = ImVec4(0.06f, 0.08f, 0.13f, 1.00f);
    c[ImGuiCol_CheckMark]        = theme.accentVec;
    c[ImGuiCol_SliderGrab]       = theme.accentVec;
    c[ImGuiCol_SliderGrabActive] = ImVec4(theme.accentVec.x * 1.15f, theme.accentVec.y * 1.15f, std::min(1.0f, theme.accentVec.z * 1.15f), 1.0f);
    c[ImGuiCol_Button]           = ImVec4(0.10f, 0.14f, 0.21f, 0.95f);
    c[ImGuiCol_ButtonHovered]    = theme.accentVec;
    c[ImGuiCol_ButtonActive]     = theme.accentVec;
    c[ImGuiCol_Header]           = ImVec4(theme.accentVec.x, theme.accentVec.y, theme.accentVec.z, 0.35f);
    c[ImGuiCol_HeaderHovered]    = ImVec4(theme.accentVec.x, theme.accentVec.y, theme.accentVec.z, 0.55f);
    c[ImGuiCol_HeaderActive]     = theme.accentVec;
    c[ImGuiCol_Tab]              = ImVec4(0.08f, 0.11f, 0.17f, 1.00f);
    c[ImGuiCol_TabHovered]       = ImVec4(theme.accentVec.x, theme.accentVec.y, theme.accentVec.z, 0.65f);
    c[ImGuiCol_Separator]        = ImVec4(1.00f, 1.00f, 1.00f, 0.08f);
}

void UI::UpdateTelemetry(float fps, float dt) {
    if (!std::isfinite(fps) || fps < 0.0f) fps = 0.0f;

    m_FpsSampleAccum += dt;
    if (m_FpsHistoryCount == 0 || m_FpsSampleAccum >= 0.06f) {
        m_FpsSampleAccum = 0.0f;
        m_FpsHistory[m_FpsHistoryHead] = fps;
        m_FpsHistoryHead = (m_FpsHistoryHead + 1) % kFpsHistorySize;
        if (m_FpsHistoryCount < kFpsHistorySize) ++m_FpsHistoryCount;

        float sum = 0.0f;
        for (int i = 0; i < m_FpsHistoryCount; ++i) {
            int idx = (m_FpsHistoryHead - m_FpsHistoryCount + i + kFpsHistorySize) % kFpsHistorySize;
            sum += m_FpsHistory[idx];
        }
        m_AvgFps = m_FpsHistoryCount > 0 ? sum / static_cast<float>(m_FpsHistoryCount) : fps;
    }

    if (m_ToastTimer > 0.0f) {
        m_ToastTimer = std::max(0.0f, m_ToastTimer - dt);
    }
}

void UI::ShowToast(const char* message, float duration) {
    if (!message || !*message) return;
    m_ToastText = message;
    m_ToastDuration = std::max(0.5f, duration);
    m_ToastTimer = m_ToastDuration;
}

void UI::CaptureSnapshot(const Settings& settings) {
    m_Snapshot.presetIndex      = static_cast<int>(settings.preset);
    m_Snapshot.renderScale      = settings.renderScale;
    m_Snapshot.shadowResolution = settings.shadowResolution;
    m_Snapshot.enableBloom      = settings.enableBloom;
    m_Snapshot.enableVSync      = settings.enableVSync;
    m_Snapshot.fogDensity       = settings.fogDensity;
    m_Snapshot.fpsLimit         = settings.fpsLimit;
    m_SettingsDirty             = false;
}

void UI::RestoreSnapshot(Settings& settings, bool& settingsChanged) {
    settings.preset           = static_cast<GraphicsPreset>(m_Snapshot.presetIndex);
    settings.renderScale      = m_Snapshot.renderScale;
    settings.shadowResolution = m_Snapshot.shadowResolution;
    settings.enableBloom      = m_Snapshot.enableBloom;
    settings.enableVSync      = m_Snapshot.enableVSync;
    settings.fogDensity       = m_Snapshot.fogDensity;
    settings.fpsLimit         = m_Snapshot.fpsLimit;
    settingsChanged           = true;
    m_SettingsDirty           = false;
    ShowToast("Changes reverted");
}

float UI::AnimateSlot(int slot, bool targetActive, float dt, float speed) {
    if (slot < 0 || slot >= kMaxAnimSlots) return targetActive ? 1.0f : 0.0f;
    float target = targetActive ? 1.0f : 0.0f;
    if (m_ReducedMotion || dt <= 0.0f) {
        m_HoverAnims[slot] = target;
    } else {
        float k = 1.0f - std::exp(-speed * dt);
        m_HoverAnims[slot] += (target - m_HoverAnims[slot]) * k;
    }
    return m_HoverAnims[slot];
}

float UI::ComputeScale(float viewportHeight) const {
    if (!m_UseAutoScale) return std::clamp(m_UserUiScale, 0.75f, 1.35f);
    return std::clamp(viewportHeight / 1080.0f, 0.78f, 1.40f);
}

void UI::BeginFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void UI::Draw(GameState& state, GameState returnState, Settings& settings,
              bool& quitRequested, bool& settingsChanged,
              float fps, const char* animName, const char* camModeName) {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiViewport* viewport = ImGui::GetMainViewport();

    float dt = std::clamp(io.DeltaTime, 0.0f, 0.05f);
    m_Clock += dt;
    UpdateTelemetry(fps, dt);

    // Detect mouse movement to switch smoothly between keyboard & pointer focus
    if (std::abs(io.MousePos.x - m_LastMouseX) > 2.0f || std::abs(io.MousePos.y - m_LastMouseY) > 2.0f) {
        m_KeyboardNavActive = false;
        m_LastMouseX = io.MousePos.x;
        m_LastMouseY = io.MousePos.y;
    }

    if (!m_HasPrevState || m_LastState != state) {
        m_ScreenAnim        = m_ReducedMotion ? 1.0f : 0.0f;
        m_TabAnim           = 1.0f;
        m_MenuIndex         = 0;
        m_KeyboardNavActive = false;
        m_JustEnteredState  = true;
        std::fill_n(m_HoverAnims, kMaxAnimSlots, 0.0f);
        if (state == GameState::SettingsMenu) {
            CaptureSnapshot(settings);
        }
        m_LastState    = state;
        m_HasPrevState = true;
    }

    if (m_ReducedMotion) {
        m_ScreenAnim = 1.0f;
        m_TabAnim = 1.0f;
    } else {
        m_ScreenAnim = std::min(1.0f, m_ScreenAnim + dt * 5.2f);
        m_TabAnim = std::min(1.0f, m_TabAnim + dt * 6.5f);
    }

    const float s = ComputeScale(viewport->Size.y);

    if (state == GameState::Playing) {
        DrawHUD(fps, animName, camModeName, s);
        DrawToast(s);
        m_JustEnteredState = false;
        return;
    }

    // Full-viewport transparent canvas window for interactive menus
    ImGui::SetNextWindowPos(viewport->Pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(viewport->Size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("##RemyMenuCanvas", nullptr, flags);

    if (state == GameState::MainMenu) {
        DrawMainMenu(state, quitRequested, fps, animName, s, dt);
    } else if (state == GameState::Paused) {
        DrawPausedMenu(state, quitRequested, fps, animName, camModeName, s, dt);
    } else if (state == GameState::SettingsMenu) {
        DrawSettingsMenu(state, returnState, settings, settingsChanged, fps, s, dt);
    }

    ImGui::End();
    ImGui::PopStyleVar(2);

    DrawToast(s);
    m_JustEnteredState = false;
}

void UI::DrawMainMenu(GameState& state, bool& quitRequested,
                      float fps, const char* animName, float s, float dt) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    const float ease  = EaseOutCubic(m_ScreenAnim);
    const float alpha = ease;
    const float slide = (1.0f - ease) * 34.0f * s;

    const ImVec2 vpMin = vp->Pos;
    const ImVec2 vpMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);

    // Asymmetric cinematic scrim: keeps the right side clear for the live 3D Remy scene
    const float scrimEnd = vpMin.x + vp->Size.x * 0.62f;
    dl->AddRectFilledMultiColor(
        vpMin,
        ImVec2(scrimEnd, vpMax.y),
        WithAlpha(kColObsidian, 0.90f * alpha),
        WithAlpha(kColObsidian, 0.00f),
        WithAlpha(kColObsidian, 0.00f),
        WithAlpha(kColObsidian, 0.94f * alpha)
    );
    // Subtle bottom vignette for keybind readability
    dl->AddRectFilledMultiColor(
        ImVec2(vpMin.x, vpMax.y - 130.0f * s),
        vpMax,
        WithAlpha(kColObsidian, 0.0f),
        WithAlpha(kColObsidian, 0.0f),
        WithAlpha(kColObsidian, 0.55f * alpha),
        WithAlpha(kColObsidian, 0.72f * alpha)
    );

    // Subtle ambient drifting particles on the left scrim
    if (!m_ReducedMotion) {
        for (int i = 0; i < 16; ++i) {
            float seed = static_cast<float>(i) * 1.73f;
            float px = vpMin.x + (std::fmod(seed * 97.0f, 440.0f) + std::sin(m_Clock * 0.4f + seed) * 18.0f) * s;
            float py = vpMax.y - std::fmod(m_Clock * (14.0f + (i % 5) * 4.5f) + seed * 120.0f, vp->Size.y + 80.0f * s);
            float rad = (1.2f + (i % 3) * 0.8f) * s;
            float pAlpha = (0.06f + 0.09f * (0.5f + 0.5f * std::sin(m_Clock * 1.5f + seed))) * alpha;
            dl->AddCircleFilled(ImVec2(px, py), rad, WithAlpha(theme.accentGlow, pAlpha));
        }
    }

    // Keyboard navigation
    constexpr int kItemCount = 3;
    if (!m_JustEnteredState && ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        m_MenuIndex = (m_MenuIndex + 1) % kItemCount;
        m_KeyboardNavActive = true;
    }
    if (!m_JustEnteredState && ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        m_MenuIndex = (m_MenuIndex + kItemCount - 1) % kItemCount;
        m_KeyboardNavActive = true;
    }
    bool enterPressed = !m_JustEnteredState &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));

    // Left hero column layout
    const float marginX = vpMin.x + 76.0f * s - slide;
    const float colW    = 356.0f * s;
    const float centerY = vpMin.y + vp->Size.y * 0.47f;
    float y = centerY - 210.0f * s;

    // Eyebrow badge pill
    const char* eyebrow = "INTERACTIVE 3D SANDBOX";
    ImVec2 ebSz = MeasureText(m_FontMono, m_BaseMonoPx * 0.85f * s, eyebrow);
    ImVec2 ebMin(marginX, y);
    ImVec2 ebMax(marginX + ebSz.x + 26.0f * s, y + 26.0f * s);
    dl->AddRectFilled(ebMin, ebMax, WithAlpha(theme.accent, 0.16f * alpha), 13.0f * s);
    dl->AddRect(ebMin, ebMax, WithAlpha(theme.accentGlow, 0.35f * alpha), 13.0f * s, 0, 1.0f);
    dl->AddCircleFilled(ImVec2(ebMin.x + 11.0f * s, (ebMin.y + ebMax.y) * 0.5f), 3.2f * s, WithAlpha(theme.accentGlow, alpha));
    DrawTextVCentered(dl, m_FontMono, m_BaseMonoPx * 0.82f * s, ebMin.x + 20.0f * s, (ebMin.y + ebMax.y) * 0.5f, WithAlpha(theme.accentGlow, alpha), eyebrow);
    y += 42.0f * s;

    // Main title
    DrawTextAt(dl, m_FontTitle, m_BaseTitlePx * 1.18f * s, ImVec2(marginX, y), WithAlpha(kColTextPrimary, alpha), "REMY 3D");
    y += m_BaseTitlePx * 1.24f * s;

    // Accent underline + subtitle
    dl->AddRectFilled(ImVec2(marginX, y), ImVec2(marginX + 64.0f * s, y + 3.5f * s), WithAlpha(theme.accentHover, alpha), 2.0f * s);
    dl->AddRectFilled(ImVec2(marginX + 70.0f * s, y + 1.0f * s), ImVec2(marginX + colW * 0.65f, y + 2.5f * s), WithAlpha(kColBorderStrong, alpha), 1.0f * s);
    y += 16.0f * s;

    std::string statusLine = FormatAnimLabel(animName);
    char subBuf[96];
    std::snprintf(subBuf, sizeof(subBuf), "Live Scene  •  %s  •  %.0f FPS", statusLine.c_str(), fps);
    DrawTextAt(dl, m_FontBody, m_BaseBodyPx * 0.92f * s, ImVec2(marginX, y), WithAlpha(kColTextSecondary, alpha), subBuf);
    y += 46.0f * s;

    // Action button stack helper
    struct MenuItemDef {
        const char* id;
        const char* label;
        const char* sub;
        bool isPrimary;
        bool isDanger;
    };
    const MenuItemDef items[kItemCount] = {
        { "##mm_play",     "PLAY",     "Enter the live world",       true,  false },
        { "##mm_settings", "SETTINGS", "Graphics, display & UI",     false, false },
        { "##mm_quit",     "QUIT",     "Close application",          false, true  },
    };

    for (int i = 0; i < kItemCount; ++i) {
        const float bh = (items[i].isPrimary ? 66.0f : 56.0f) * s;
        ImVec2 bMin(marginX, y);
        ImVec2 bMax(marginX + colW, y + bh);

        ImGui::SetCursorScreenPos(bMin);
        bool clicked = ImGui::InvisibleButton(items[i].id, ImVec2(colW, bh));
        bool hovered = ImGui::IsItemHovered();
        if (hovered) m_MenuIndex = i;

        bool focused = hovered || (m_KeyboardNavActive && m_MenuIndex == i);
        float hAnim = AnimateSlot(i, focused, dt, 14.0f);

        float offsetX = hAnim * 7.0f * s;
        ImVec2 dMin(bMin.x + offsetX, bMin.y);
        ImVec2 dMax(bMax.x + offsetX, bMax.y);

        if (items[i].isPrimary) {
            DrawGlow(dl, dMin, dMax, 8.0f * s, theme.accentHover, (0.45f + 0.55f * hAnim) * alpha, s);
            ImU32 fill = LerpColor(theme.accent, theme.accentHover, hAnim);
            dl->AddRectFilled(dMin, dMax, WithAlpha(fill, 0.96f * alpha), 8.0f * s);
            dl->AddRect(dMin, dMax, WithAlpha(theme.accentGlow, (0.28f + 0.50f * hAnim) * alpha), 8.0f * s, 0, 1.2f);
        } else if (items[i].isDanger) {
            ImU32 fill = LerpColor(kColSurface, kColDangerBg, hAnim);
            dl->AddRectFilled(dMin, dMax, WithAlpha(fill, 0.85f * alpha), 8.0f * s);
            ImU32 brd = LerpColor(kColBorderSoft, kColDanger, hAnim * 0.8f);
            dl->AddRect(dMin, dMax, WithAlpha(brd, alpha), 8.0f * s, 0, 1.0f);
        } else {
            ImU32 fill = LerpColor(kColSurface, kColSurfaceHover, hAnim);
            dl->AddRectFilled(dMin, dMax, WithAlpha(fill, 0.88f * alpha), 8.0f * s);
            ImU32 brd = LerpColor(kColBorderSoft, theme.accentGlow, hAnim * 0.65f);
            dl->AddRect(dMin, dMax, WithAlpha(brd, alpha), 8.0f * s, 0, 1.0f);
        }

        // Animated left edge indicator
        if (!items[i].isPrimary && hAnim > 0.02f) {
            ImU32 barCol = items[i].isDanger ? kColDanger : theme.accentHover;
            dl->AddRectFilled(
                ImVec2(dMin.x, dMin.y + 10.0f * s),
                ImVec2(dMin.x + 3.5f * s, dMax.y - 10.0f * s),
                WithAlpha(barCol, hAnim * alpha),
                2.0f * s
            );
        }

        const float textX = dMin.x + 22.0f * s;
        const float midY  = (dMin.y + dMax.y) * 0.5f;
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseSemiPx * (items[i].isPrimary ? 1.12f : 1.0f) * s,
                          textX, midY - 8.5f * s, WithAlpha(kColTextPrimary, alpha), items[i].label);
        DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.78f * s,
                          textX, midY + 11.5f * s,
                          WithAlpha(items[i].isPrimary ? IM_COL32(219, 234, 254, 230) : kColTextMuted, alpha),
                          items[i].sub);

        ImU32 chevCol = items[i].isPrimary
            ? kColTextPrimary
            : (items[i].isDanger ? LerpColor(kColTextMuted, kColDanger, hAnim) : LerpColor(kColTextMuted, theme.accentGlow, hAnim));
        DrawChevronRight(dl, ImVec2(dMax.x - (22.0f - hAnim * 3.0f) * s, midY), 7.5f * s, WithAlpha(chevCol, alpha), 2.0f * s);

        if (clicked || (enterPressed && m_KeyboardNavActive && m_MenuIndex == i)) {
            if (i == 0) state = GameState::Playing;
            else if (i == 1) state = GameState::SettingsMenu;
            else if (i == 2) quitRequested = true;
        }

        y += bh + 12.0f * s;
    }

    // Bottom-left control strip
    float kx = vpMin.x + 76.0f * s;
    float ky = vpMax.y - 44.0f * s;
    DrawKeycap(dl, m_FontMono, m_BaseMonoPx * s, kx, ky, "WASD", "Move", alpha, s);
    DrawKeycap(dl, m_FontMono, m_BaseMonoPx * s, kx, ky, "V", "Camera", alpha, s);
    DrawKeycap(dl, m_FontMono, m_BaseMonoPx * s, kx, ky, "F8", "Dev Mode", alpha, s);
    DrawKeycap(dl, m_FontMono, m_BaseMonoPx * s, kx, ky, "ESC", "Pause", alpha, s);
}

void UI::DrawPausedMenu(GameState& state, bool& quitRequested,
                        float fps, const char* animName, const char* camModeName,
                        float s, float dt) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    const float ease  = EaseOutCubic(m_ScreenAnim);
    const float alpha = ease;
    const float slide = (1.0f - ease) * 20.0f * s;

    const ImVec2 vpMin = vp->Pos;
    const ImVec2 vpMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);

    // Dim overlay over live frozen frame
    dl->AddRectFilled(vpMin, vpMax, WithAlpha(kColObsidian, 0.62f * alpha));

    // Centered sleek pause card
    const float cardW = 430.0f * s;
    const float cardH = 446.0f * s;
    const ImVec2 cMin(
        std::floor(vpMin.x + (vp->Size.x - cardW) * 0.5f),
        std::floor(vpMin.y + (vp->Size.y - cardH) * 0.5f + slide)
    );
    const ImVec2 cMax(cMin.x + cardW, cMin.y + cardH);

    // Soft outer depth ring
    DrawGlow(dl, cMin, cMax, 12.0f * s, IM_COL32(0, 0, 0, 255), 0.70f * alpha, s);
    dl->AddRectFilled(cMin, cMax, WithAlpha(kColPanelGlass, alpha), 12.0f * s);
    dl->AddRect(cMin, cMax, WithAlpha(kColBorderStrong, alpha), 12.0f * s, 0, 1.0f);

    // Top thin accent rule
    dl->AddRectFilled(ImVec2(cMin.x + 28.0f * s, cMin.y), ImVec2(cMin.x + 116.0f * s, cMin.y + 3.0f * s), WithAlpha(theme.accentHover, alpha), 2.0f * s);

    // Header
    float pad = 28.0f * s;
    float y = cMin.y + 26.0f * s;
    DrawTextAt(dl, m_FontTitle, m_BaseTitlePx * 0.66f * s, ImVec2(cMin.x + pad, y), WithAlpha(kColTextPrimary, alpha), "PAUSED");
    DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.85f * s, cMax.x - pad, y + 17.0f * s, WithAlpha(kColTextMuted, alpha), "ESC TO RESUME");
    y += 46.0f * s;

    // Live telemetry strip
    const float stripH = 54.0f * s;
    ImVec2 stMin(cMin.x + pad, y);
    ImVec2 stMax(cMax.x - pad, y + stripH);
    dl->AddRectFilled(stMin, stMax, WithAlpha(kColTrack, 0.72f * alpha), 8.0f * s);
    dl->AddRect(stMin, stMax, WithAlpha(kColBorderSoft, alpha), 8.0f * s, 0, 1.0f);

    float thirdW = (stMax.x - stMin.x) / 3.0f;
    char fpsBuf[24];
    std::snprintf(fpsBuf, sizeof(fpsBuf), "%.0f", fps);
    std::string animLbl = FormatAnimLabel(animName);
    const char* camLbl = (camModeName && *camModeName) ? camModeName : "3P";

    const char* statLabels[3] = { "FPS", "STATE", "CAMERA" };
    const char* statValues[3] = { fpsBuf, animLbl.c_str(), camLbl };
    ImU32 statColors[3] = { FpsColor(fps), kColTextPrimary, theme.accentGlow };

    for (int i = 0; i < 3; ++i) {
        float sx = stMin.x + static_cast<float>(i) * thirdW;
        if (i > 0) {
            dl->AddLine(ImVec2(sx, stMin.y + 10.0f * s), ImVec2(sx, stMax.y - 10.0f * s), WithAlpha(kColBorderSoft, alpha), 1.0f);
        }
        DrawTextCentered(dl, m_FontMono, m_BaseMonoPx * 0.72f * s, ImVec2(sx, stMin.y + 5.0f * s), ImVec2(sx + thirdW, stMin.y + 24.0f * s), WithAlpha(kColTextMuted, alpha), statLabels[i]);
        DrawTextCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.86f * s, ImVec2(sx, stMin.y + 22.0f * s), ImVec2(sx + thirdW, stMax.y - 4.0f * s), WithAlpha(statColors[i], alpha), statValues[i]);
    }
    y += stripH + 22.0f * s;

    // Keyboard navigation
    constexpr int kItemCount = 4;
    if (!m_JustEnteredState && ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        m_MenuIndex = (m_MenuIndex + 1) % kItemCount;
        m_KeyboardNavActive = true;
    }
    if (!m_JustEnteredState && ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        m_MenuIndex = (m_MenuIndex + kItemCount - 1) % kItemCount;
        m_KeyboardNavActive = true;
    }
    bool enterPressed = !m_JustEnteredState &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));

    const char* ids[kItemCount]    = { "##pm_resume", "##pm_settings", "##pm_main", "##pm_quit" };
    const char* labels[kItemCount] = { "RESUME", "SETTINGS", "MAIN MENU", "QUIT GAME" };
    const bool primary[kItemCount] = { true, false, false, false };
    const bool danger[kItemCount]  = { false, false, false, true };

    const float btnW = cardW - pad * 2.0f;
    for (int i = 0; i < kItemCount; ++i) {
        if (i == 3) y += 6.0f * s;
        float bh = (primary[i] ? 52.0f : 46.0f) * s;
        ImVec2 bMin(cMin.x + pad, y);
        ImVec2 bMax(bMin.x + btnW, y + bh);

        ImGui::SetCursorScreenPos(bMin);
        bool clicked = ImGui::InvisibleButton(ids[i], ImVec2(btnW, bh));
        bool hovered = ImGui::IsItemHovered();
        if (hovered) m_MenuIndex = i;

        bool focused = hovered || (m_KeyboardNavActive && m_MenuIndex == i);
        float hAnim = AnimateSlot(i, focused, dt, 15.0f);

        if (primary[i]) {
            DrawGlow(dl, bMin, bMax, 7.0f * s, theme.accentHover, (0.35f + 0.55f * hAnim) * alpha, s);
            dl->AddRectFilled(bMin, bMax, WithAlpha(LerpColor(theme.accent, theme.accentHover, hAnim), alpha), 7.0f * s);
        } else if (danger[i]) {
            dl->AddRectFilled(bMin, bMax, WithAlpha(LerpColor(kColSurface, kColDangerBg, hAnim), alpha), 7.0f * s);
            dl->AddRect(bMin, bMax, WithAlpha(LerpColor(kColBorderSoft, kColDanger, hAnim * 0.85f), alpha), 7.0f * s, 0, 1.0f);
        } else {
            dl->AddRectFilled(bMin, bMax, WithAlpha(LerpColor(kColSurface, kColSurfaceHover, hAnim), alpha), 7.0f * s);
            dl->AddRect(bMin, bMax, WithAlpha(LerpColor(kColBorderSoft, theme.accentGlow, hAnim * 0.65f), alpha), 7.0f * s, 0, 1.0f);
        }

        float midY = (bMin.y + bMax.y) * 0.5f;
        DrawTextCentered(dl, m_FontSemiBold, m_BaseSemiPx * (primary[i] ? 1.02f : 0.94f) * s, bMin, bMax, WithAlpha(kColTextPrimary, alpha), labels[i]);
        if (hAnim > 0.05f) {
            DrawChevronRight(dl, ImVec2(bMax.x - (18.0f - hAnim * 2.5f) * s, midY), 6.0f * s,
                             WithAlpha(danger[i] ? kColDanger : (primary[i] ? kColTextPrimary : theme.accentGlow), hAnim * alpha), 1.8f * s);
        }

        if (clicked || (enterPressed && m_KeyboardNavActive && m_MenuIndex == i)) {
            if (i == 0) state = GameState::Playing;
            else if (i == 1) state = GameState::SettingsMenu;
            else if (i == 2) state = GameState::MainMenu;
            else if (i == 3) quitRequested = true;
        }

        y += bh + 11.0f * s;
    }

    // Subtle footer divider line
    dl->AddLine(ImVec2(cMin.x + pad, cMax.y - 34.0f * s), ImVec2(cMax.x - pad, cMax.y - 34.0f * s), WithAlpha(kColBorderSoft, alpha), 1.0f);
    DrawTextCentered(dl, m_FontMono, m_BaseMonoPx * 0.78f * s, ImVec2(cMin.x, cMax.y - 32.0f * s), ImVec2(cMax.x, cMax.y - 8.0f * s), WithAlpha(kColTextMuted, alpha), "REMY 3D  •  PAUSE MENU");
}

void UI::DrawSettingsMenu(GameState& state, GameState returnState, Settings& settings,
                          bool& settingsChanged, float fps, float s, float dt) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    const float ease     = EaseOutCubic(m_ScreenAnim);
    const float alpha    = ease;
    const float tabEase  = EaseOutCubic(m_TabAnim);
    const float slide    = (1.0f - ease) * 20.0f * s;
    const float tabSlide = (1.0f - tabEase) * 14.0f * s;

    const ImVec2 vpMin = vp->Pos;
    const ImVec2 vpMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);

    // Dim backdrop
    dl->AddRectFilled(vpMin, vpMax, WithAlpha(kColObsidian, 0.72f * alpha));

    // Responsive centered glass panel
    const float panelW = std::min(900.0f * s, vp->Size.x - 48.0f * s);
    const float panelH = std::min(600.0f * s, vp->Size.y - 48.0f * s);
    const ImVec2 pMin(
        std::floor(vpMin.x + (vp->Size.x - panelW) * 0.5f),
        std::floor(vpMin.y + (vp->Size.y - panelH) * 0.5f + slide)
    );
    const ImVec2 pMax(pMin.x + panelW, pMin.y + panelH);

    const float sidebarW = 216.0f * s;
    const float headerH  = 70.0f * s;
    const float footerH  = 64.0f * s;

    DrawGlow(dl, pMin, pMax, 12.0f * s, IM_COL32(0, 0, 0, 255), 0.75f * alpha, s);
    dl->AddRectFilled(pMin, pMax, WithAlpha(kColPanelGlass, alpha), 12.0f * s);
    dl->AddRectFilled(pMin, ImVec2(pMin.x + sidebarW, pMax.y), WithAlpha(kColSidebarGlass, alpha), 12.0f * s, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(pMin.x + sidebarW, pMin.y), ImVec2(pMin.x + sidebarW, pMax.y), WithAlpha(kColBorderSoft, alpha), 1.0f);
    dl->AddRect(pMin, pMax, WithAlpha(kColBorderStrong, alpha), 12.0f * s, 0, 1.0f);

    // Top accent bar on sidebar
    dl->AddRectFilled(ImVec2(pMin.x + 22.0f * s, pMin.y), ImVec2(pMin.x + 92.0f * s, pMin.y + 3.0f * s), WithAlpha(theme.accentHover, alpha), 2.0f * s);

    // Sidebar title
    DrawTextAt(dl, m_FontTitle, m_BaseTitlePx * 0.56f * s, ImVec2(pMin.x + 24.0f * s, pMin.y + 24.0f * s), WithAlpha(kColTextPrimary, alpha), "SETTINGS");
    DrawTextAt(dl, m_FontMono, m_BaseMonoPx * 0.76f * s, ImVec2(pMin.x + 24.0f * s, pMin.y + 54.0f * s), WithAlpha(kColTextMuted, alpha), "LIVE CONFIGURATION");

    // Sidebar tabs
    struct TabDef {
        const char* id;
        const char* title;
        const char* subtitle;
        SettingsTab tab;
    };
    const TabDef tabs[3] = {
        { "##tab_gfx",  "Graphics",    "Quality & shadows",  SettingsTab::Graphics    },
        { "##tab_perf", "Performance", "Sync, cap & graph",  SettingsTab::Performance },
        { "##tab_ui",   "Interface",   "Theme, scale & HUD", SettingsTab::Interface   },
    };

    float ty = pMin.y + 92.0f * s;
    for (int i = 0; i < 3; ++i) {
        const float th = 56.0f * s;
        ImVec2 tMin(pMin.x + 14.0f * s, ty);
        ImVec2 tMax(pMin.x + sidebarW - 14.0f * s, ty + th);
        ImGui::SetCursorScreenPos(tMin);
        bool clicked = ImGui::InvisibleButton(tabs[i].id, ImVec2(tMax.x - tMin.x, th));
        bool hovered = ImGui::IsItemHovered();
        bool active  = (m_ActiveTab == tabs[i].tab);

        float aAnim = AnimateSlot(10 + i, active, dt, 14.0f);
        float hAnim = AnimateSlot(14 + i, hovered || active, dt, 14.0f);

        if (clicked && !active) {
            m_ActiveTab = tabs[i].tab;
            m_TabAnim = m_ReducedMotion ? 1.0f : 0.0f;
            m_HoveredHint.clear();
        }

        if (hAnim > 0.02f) {
            ImU32 bg = LerpColor(kColSurface, WithAlpha(theme.accent, 0.24f * 255.0f / 255.0f), aAnim);
            dl->AddRectFilled(tMin, tMax, WithAlpha(bg, hAnim * alpha), 8.0f * s);
        }
        if (aAnim > 0.02f) {
            dl->AddRect(tMin, tMax, WithAlpha(theme.accentGlow, 0.40f * aAnim * alpha), 8.0f * s, 0, 1.0f);
            dl->AddRectFilled(ImVec2(tMin.x, tMin.y + 12.0f * s), ImVec2(tMin.x + 3.5f * s, tMax.y - 12.0f * s), WithAlpha(theme.accentHover, aAnim * alpha), 2.0f * s);
        }

        float midY = (tMin.y + tMax.y) * 0.5f;
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseSemiPx * 0.94f * s, tMin.x + 16.0f * s, midY - 8.5f * s,
                          WithAlpha(LerpColor(kColTextSecondary, kColTextPrimary, hAnim), alpha), tabs[i].title);
        DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.74f * s, tMin.x + 16.0f * s, midY + 10.5f * s,
                          WithAlpha(kColTextMuted, alpha), tabs[i].subtitle);
        ty += th + 8.0f * s;
    }

    // Sidebar bottom status pill (active preset badge)
    const int curPresetIdx = static_cast<int>(settings.preset);
    ImVec2 badgeMin(pMin.x + 16.0f * s, pMax.y - 68.0f * s);
    ImVec2 badgeMax(pMin.x + sidebarW - 16.0f * s, pMax.y - 18.0f * s);
    dl->AddRectFilled(badgeMin, badgeMax, WithAlpha(kColTrack, 0.85f * alpha), 8.0f * s);
    dl->AddRect(badgeMin, badgeMax, WithAlpha(kColBorderSoft, alpha), 8.0f * s, 0, 1.0f);
    DrawTextAt(dl, m_FontMono, m_BaseMonoPx * 0.70f * s, ImVec2(badgeMin.x + 12.0f * s, badgeMin.y + 7.0f * s), WithAlpha(kColTextMuted, alpha), "ACTIVE PRESET");
    DrawTextAt(dl, m_FontSemiBold, m_BaseBodyPx * 0.90f * s, ImVec2(badgeMin.x + 12.0f * s, badgeMin.y + 22.0f * s), WithAlpha(theme.accentGlow, alpha), PresetDisplayName(curPresetIdx));
    if (m_SettingsDirty) {
        dl->AddCircleFilled(ImVec2(badgeMax.x - 14.0f * s, (badgeMin.y + badgeMax.y) * 0.5f), 4.0f * s, WithAlpha(kColWarn, alpha));
    }

    // Right pane bounds
    const float contentX   = pMin.x + sidebarW + 28.0f * s;
    const float contentW   = (pMax.x - 28.0f * s) - contentX;
    const float contentTop = pMin.y + headerH + 14.0f * s;
    const float footerY    = pMax.y - footerH;

    // Right header bar
    const char* hdrTitles[3] = { "GRAPHICS & LIGHTING", "PERFORMANCE & PACING", "INTERFACE & DYNAMIC UI" };
    const int tabIdx = static_cast<int>(m_ActiveTab);
    DrawTextVCentered(dl, m_FontSemiBold, m_BaseSemiPx * 1.05f * s, contentX, pMin.y + headerH * 0.52f, WithAlpha(kColTextPrimary, alpha), hdrTitles[tabIdx]);
    if (m_SettingsDirty) {
        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.76f * s, contentX + contentW, pMin.y + headerH * 0.52f, WithAlpha(kColWarn, alpha), "MODIFIED • LIVE");
    } else {
        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.76f * s, contentX + contentW, pMin.y + headerH * 0.52f, WithAlpha(kColGood, alpha), "APPLIED");
    }
    dl->AddLine(ImVec2(pMin.x + sidebarW, pMin.y + headerH), ImVec2(pMax.x, pMin.y + headerH), WithAlpha(kColBorderSoft, alpha), 1.0f);

    // Local helpers for right-pane controls
    const float cAlpha = alpha * tabEase;
    m_HoveredHint.clear();

    auto DrawToggleRow = [&](const char* id, const char* label, bool& value, float rowY, float rowW, float rowH, int slot, const char* hint) -> bool {
        ImVec2 rMin(contentX, rowY);
        ImVec2 rMax(contentX + rowW, rowY + rowH);
        ImGui::SetCursorScreenPos(rMin);
        bool clicked = ImGui::InvisibleButton(id, ImVec2(rowW, rowH));
        bool hovered = ImGui::IsItemHovered();
        if (hovered && hint) m_HoveredHint = hint;

        float hAnim = AnimateSlot(slot, hovered, dt, 15.0f);
        float tAnim = AnimateSlot(slot + 1, value, dt, 16.0f);

        if (clicked) value = !value;

        dl->AddRectFilled(rMin, rMax, WithAlpha(LerpColor(kColSurface, kColSurfaceHover, hAnim), cAlpha), 8.0f * s);
        dl->AddRect(rMin, rMax, WithAlpha(LerpColor(kColBorderSoft, theme.accentGlow, hAnim * 0.55f), cAlpha), 8.0f * s, 0, 1.0f);

        float midY = (rMin.y + rMax.y) * 0.5f;
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.92f * s, rMin.x + 16.0f * s, midY, WithAlpha(kColTextPrimary, cAlpha), label);

        // Status text + animated switch pill
        const float swW = 46.0f * s;
        const float swH = 24.0f * s;
        ImVec2 swMin(rMax.x - 16.0f * s - swW, midY - swH * 0.5f);
        ImVec2 swMax(swMin.x + swW, swMin.y + swH);

        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.78f * s, swMin.x - 10.0f * s, midY, WithAlpha(value ? theme.accentGlow : kColTextMuted, cAlpha), value ? "ON" : "OFF");

        ImU32 trackCol = LerpColor(IM_COL32(45, 55, 72, 255), theme.accentHover, tAnim);
        dl->AddRectFilled(swMin, swMax, WithAlpha(trackCol, cAlpha), swH * 0.5f);
        float knobR = (swH - 6.0f * s) * 0.5f;
        float knobX = swMin.x + 3.0f * s + knobR + tAnim * (swW - 6.0f * s - knobR * 2.0f);
        dl->AddCircleFilled(ImVec2(knobX, midY), knobR, WithAlpha(kColTextPrimary, cAlpha));
        return clicked;
    };

    auto DrawFloatSlider = [&](const char* id, const char* label, float& value, float minV, float maxV,
                               const char* valueText, float rowY, float rowH, int slot, const char* hint) -> bool {
        ImVec2 rMin(contentX, rowY);
        ImVec2 rMax(contentX + contentW, rowY + rowH);
        dl->AddRectFilled(rMin, rMax, WithAlpha(kColSurface, cAlpha), 8.0f * s);
        dl->AddRect(rMin, rMax, WithAlpha(kColBorderSoft, cAlpha), 8.0f * s, 0, 1.0f);

        DrawTextAt(dl, m_FontSemiBold, m_BaseBodyPx * 0.90f * s, ImVec2(rMin.x + 16.0f * s, rMin.y + 9.0f * s), WithAlpha(kColTextPrimary, cAlpha), label);
        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.90f * s, rMax.x - 16.0f * s, rMin.y + 18.0f * s, WithAlpha(theme.accentGlow, cAlpha), valueText);

        const float padX   = 16.0f * s;
        const float trackH = 6.0f * s;
        const float trackY = rMax.y - 16.0f * s;
        ImVec2 trMin(rMin.x + padX, trackY - trackH * 0.5f);
        ImVec2 trMax(rMax.x - padX, trackY + trackH * 0.5f);

        ImGui::SetCursorScreenPos(ImVec2(trMin.x, trMin.y - 10.0f * s));
        ImGui::InvisibleButton(id, ImVec2(trMax.x - trMin.x, trackH + 20.0f * s));
        bool hovered = ImGui::IsItemHovered();
        bool active  = ImGui::IsItemActive();
        if ((hovered || active) && hint) m_HoveredHint = hint;

        bool changed = false;
        if (active) {
            float t = std::clamp((ImGui::GetIO().MousePos.x - trMin.x) / (trMax.x - trMin.x), 0.0f, 1.0f);
            float nextVal = minV + t * (maxV - minV);
            if (std::abs(nextVal - value) > 1e-5f) {
                value = nextVal;
                changed = true;
            }
        }

        float norm = (maxV > minV) ? std::clamp((value - minV) / (maxV - minV), 0.0f, 1.0f) : 0.0f;
        float fillX = trMin.x + norm * (trMax.x - trMin.x);
        float aAnim = AnimateSlot(slot, hovered || active, dt, 16.0f);

        dl->AddRectFilled(trMin, trMax, WithAlpha(kColTrack, cAlpha), trackH * 0.5f);
        if (fillX > trMin.x + 1.0f) {
            dl->AddRectFilled(trMin, ImVec2(fillX, trMax.y), WithAlpha(theme.accentHover, cAlpha), trackH * 0.5f);
        }
        float knobR = (6.8f + 2.2f * aAnim) * s;
        dl->AddCircleFilled(ImVec2(fillX, trackY), knobR + 2.5f * s * aAnim, WithAlpha(theme.accentGlow, 0.28f * aAnim * cAlpha));
        dl->AddCircleFilled(ImVec2(fillX, trackY), knobR, WithAlpha(kColTextPrimary, cAlpha));
        dl->AddCircle(ImVec2(fillX, trackY), knobR, WithAlpha(theme.accentHover, cAlpha), 0, 1.8f * s);
        return changed;
    };

    auto DrawSegmentedRow = [&](const char* idPrefix, const char* const* labels, int count,
                                int selectedIdx, float rowX, float rowY, float rowW, float rowH, const char* hint) -> int {
        const float gap = 6.0f * s;
        const float segW = (rowW - gap * static_cast<float>(count - 1)) / static_cast<float>(count);
        int clickedIdx = -1;
        for (int i = 0; i < count; ++i) {
            ImVec2 bMin(rowX + static_cast<float>(i) * (segW + gap), rowY);
            ImVec2 bMax(bMin.x + segW, rowY + rowH);
            char idBuf[64];
            std::snprintf(idBuf, sizeof(idBuf), "%s_%d", idPrefix, i);
            ImGui::SetCursorScreenPos(bMin);
            bool clicked = ImGui::InvisibleButton(idBuf, ImVec2(segW, rowH));
            bool hovered = ImGui::IsItemHovered();
            if (hovered && hint) m_HoveredHint = hint;

            bool selected = (i == selectedIdx);
            ImU32 fill = selected ? theme.accent : (hovered ? kColSurfaceHover : kColSurface);
            ImU32 brd  = selected ? theme.accentGlow : (hovered ? kColBorderStrong : kColBorderSoft);
            ImU32 tCol = selected ? kColTextPrimary : (hovered ? kColTextPrimary : kColTextSecondary);

            dl->AddRectFilled(bMin, bMax, WithAlpha(fill, cAlpha), 6.0f * s);
            dl->AddRect(bMin, bMax, WithAlpha(brd, cAlpha), 6.0f * s, 0, 1.0f);
            DrawTextCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.84f * s, bMin, bMax, WithAlpha(tCol, cAlpha), labels[i]);
            if (clicked) clickedIdx = i;
        }
        return clickedIdx;
    };

    float y = contentTop + tabSlide;

    if (m_ActiveTab == SettingsTab::Graphics) {
        // Quality preset selector (2 balanced rows mapped 1:1 to GraphicsPreset enum indices)
        DrawTextAt(dl, m_FontSemiBold, m_BaseBodyPx * 0.88f * s, ImVec2(contentX, y), WithAlpha(kColTextSecondary, cAlpha), "QUALITY PRESET");
        y += 22.0f * s;

        const char* pRow1Labels[] = { "Low", "Medium", "High", "Ultra" };
        const int   pRow1Enums[]  = { 0, 1, 2, 3 };
        int sel1 = -1;
        for (int i = 0; i < 4; ++i) if (curPresetIdx == pRow1Enums[i]) sel1 = i;
        int hit1 = DrawSegmentedRow("##preset_r1", pRow1Labels, 4, sel1, contentX, y, contentW, 36.0f * s,
                                    "Applies a balanced quality preset across render scale, shadows, bloom, and fog.");
        if (hit1 >= 0 && curPresetIdx != pRow1Enums[hit1]) {
            settings.ApplyPreset(static_cast<GraphicsPreset>(pRow1Enums[hit1]));
            settingsChanged = true;
            m_SettingsDirty = true;
            char msg[64];
            std::snprintf(msg, sizeof(msg), "Preset set to %s", pRow1Labels[hit1]);
            ShowToast(msg);
        }
        y += 44.0f * s;

        const char* pRow2Labels[] = { "Cinematic", "Auto", "Custom" };
        const int   pRow2Enums[]  = { 4, 6, 5 };
        int sel2 = -1;
        for (int i = 0; i < 3; ++i) if (curPresetIdx == pRow2Enums[i]) sel2 = i;
        int hit2 = DrawSegmentedRow("##preset_r2", pRow2Labels, 3, sel2, contentX, y, contentW, 36.0f * s,
                                    "Select Cinematic for maximum fidelity, Auto to adapt, or Custom to tune manually.");
        if (hit2 >= 0 && curPresetIdx != pRow2Enums[hit2]) {
            settings.ApplyPreset(static_cast<GraphicsPreset>(pRow2Enums[hit2]));
            settingsChanged = true;
            m_SettingsDirty = true;
            char msg[64];
            std::snprintf(msg, sizeof(msg), "Preset set to %s", pRow2Labels[hit2]);
            ShowToast(msg);
        }
        y += 50.0f * s;

        // Render scale with live internal pixel dimensions
        char rsBuf[64];
        int intW = static_cast<int>(std::lround(vp->Size.x * settings.renderScale));
        int intH = static_cast<int>(std::lround(vp->Size.y * settings.renderScale));
        std::snprintf(rsBuf, sizeof(rsBuf), "%.2fx  (%dx%d)", settings.renderScale, intW, intH);
        if (DrawFloatSlider("##sl_render_scale", "Render Scale", settings.renderScale, 0.50f, 2.00f, rsBuf, y, 58.0f * s, 20,
                            "Internal 3D rendering resolution multiplier. Lower boosts FPS; higher sharpens edges.")) {
            settings.preset = GraphicsPreset::Custom;
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        y += 70.0f * s;

        // Shadow resolution 3-way segmented selector
        DrawTextAt(dl, m_FontSemiBold, m_BaseBodyPx * 0.88f * s, ImVec2(contentX, y), WithAlpha(kColTextSecondary, cAlpha), "SHADOW RESOLUTION");
        y += 22.0f * s;
        const int   shVals[]   = { 1024, 2048, 4096 };
        const char* shLabels[] = { "1024  •  Fast", "2048  •  Balanced", "4096  •  Crisp" };
        int shIdx = settings.shadowResolution == 1024 ? 0 : (settings.shadowResolution == 4096 ? 2 : 1);
        int shHit = DrawSegmentedRow("##seg_shadow", shLabels, 3, shIdx, contentX, y, contentW, 38.0f * s,
                                     "Shadow map resolution. 4096 yields sharper silhouettes at higher GPU cost.");
        if (shHit >= 0 && shHit != shIdx) {
            settings.shadowResolution = shVals[shHit];
            settings.preset = GraphicsPreset::Custom;
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        y += 52.0f * s;

        // Atmospheric fog density
        char fogBuf[32];
        std::snprintf(fogBuf, sizeof(fogBuf), "%.4f", settings.fogDensity);
        if (DrawFloatSlider("##sl_fog", "Fog Density", settings.fogDensity, 0.0f, 0.03f, fogBuf, y, 58.0f * s, 21,
                            "Controls exponential atmospheric haze density across distant terrain.")) {
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        y += 70.0f * s;

        // Bloom toggle (left) + DLSS availability status pill (right)
        const float halfW = (contentW - 14.0f * s) * 0.5f;
        if (DrawToggleRow("##tgl_bloom", "HDR Bloom", settings.enableBloom, y, halfW, 48.0f * s, 22,
                          "Adds soft cinematic light glow around bright sky highlights and specular surfaces.")) {
            settingsChanged = true;
            m_SettingsDirty = true;
        }

        ImVec2 dlssMin(contentX + halfW + 14.0f * s, y);
        ImVec2 dlssMax(contentX + contentW, y + 48.0f * s);
        dl->AddRectFilled(dlssMin, dlssMax, WithAlpha(kColSurface, cAlpha), 8.0f * s);
        dl->AddRect(dlssMin, dlssMax, WithAlpha(kColBorderSoft, cAlpha), 8.0f * s, 0, 1.0f);
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.88f * s, dlssMin.x + 16.0f * s, (dlssMin.y + dlssMax.y) * 0.5f, WithAlpha(kColTextPrimary, cAlpha), "DLSS");
        const char* dlssStatus = settings.dlssAvailable ? "AVAILABLE" : "NATIVE / SCALE";
        ImU32 dlssCol = settings.dlssAvailable ? kColGood : kColTextMuted;
        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.80f * s, dlssMax.x - 16.0f * s, (dlssMin.y + dlssMax.y) * 0.5f, WithAlpha(dlssCol, cAlpha), dlssStatus);
    } else if (m_ActiveTab == SettingsTab::Performance) {
        // Live telemetry KPI cards
        const float cardGap = 12.0f * s;
        const float kpiW = (contentW - cardGap * 2.0f) / 3.0f;
        const float kpiH = 68.0f * s;

        float frameMs = (fps > 0.1f) ? (1000.0f / fps) : 0.0f;
        char cFps[24], cMs[24], cAvg[24];
        std::snprintf(cFps, sizeof(cFps), "%.0f", fps);
        std::snprintf(cMs,  sizeof(cMs),  "%.1f ms", frameMs);
        std::snprintf(cAvg, sizeof(cAvg), "%.0f", m_AvgFps);

        const char* kTitles[3] = { "CURRENT FPS", "FRAME TIME", "AVERAGE FPS" };
        const char* kVals[3]   = { cFps, cMs, cAvg };
        ImU32 kCols[3]         = { FpsColor(fps), kColTextPrimary, theme.accentGlow };

        for (int i = 0; i < 3; ++i) {
            ImVec2 km(contentX + static_cast<float>(i) * (kpiW + cardGap), y);
            ImVec2 kx(km.x + kpiW, y + kpiH);
            dl->AddRectFilled(km, kx, WithAlpha(kColSurface, cAlpha), 8.0f * s);
            dl->AddRect(km, kx, WithAlpha(kColBorderSoft, cAlpha), 8.0f * s, 0, 1.0f);
            DrawTextAt(dl, m_FontMono, m_BaseMonoPx * 0.72f * s, ImVec2(km.x + 14.0f * s, km.y + 11.0f * s), WithAlpha(kColTextMuted, cAlpha), kTitles[i]);
            DrawTextAt(dl, m_FontTitle, m_BaseTitlePx * 0.50f * s, ImVec2(km.x + 14.0f * s, km.y + 29.0f * s), WithAlpha(kCols[i], cAlpha), kVals[i]);
        }
        y += kpiH + 12.0f * s;

        // Live sparkline graph panel
        const float chartH = 112.0f * s;
        ImVec2 chMin(contentX, y);
        ImVec2 chMax(contentX + contentW, y + chartH);
        dl->AddRectFilled(chMin, chMax, WithAlpha(kColSurface, cAlpha), 8.0f * s);
        dl->AddRect(chMin, chMax, WithAlpha(kColBorderSoft, cAlpha), 8.0f * s, 0, 1.0f);
        DrawTextAt(dl, m_FontMono, m_BaseMonoPx * 0.72f * s, ImVec2(chMin.x + 14.0f * s, chMin.y + 9.0f * s), WithAlpha(kColTextMuted, cAlpha), "FRAME RATE HISTORY");
        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.72f * s, chMax.x - 14.0f * s, chMin.y + 15.0f * s,
                      WithAlpha(settings.fpsLimit > 0 ? theme.accentGlow : kColTextMuted, cAlpha),
                      settings.fpsLimit > 0 ? "CAP ACTIVE" : "UNCAPPED");
        DrawSparkline(dl, ImVec2(chMin.x + 12.0f * s, chMin.y + 28.0f * s), ImVec2(chMax.x - 12.0f * s, chMax.y - 10.0f * s),
                      m_FpsHistory, m_FpsHistoryHead, m_FpsHistoryCount, kFpsHistorySize,
                      theme.accentHover, static_cast<float>(settings.fpsLimit), cAlpha, s);
        y += chartH + 16.0f * s;

        // V-Sync toggle
        if (DrawToggleRow("##tgl_vsync", "Vertical Sync (V-Sync)", settings.enableVSync, y, contentW, 48.0f * s, 24,
                          "Synchronizes presentation to monitor refresh rate to eliminate screen tearing.")) {
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        y += 62.0f * s;

        // FPS limit slider + quick caps
        float limitF = static_cast<float>(settings.fpsLimit);
        char capBuf[32];
        if (settings.fpsLimit <= 0) std::snprintf(capBuf, sizeof(capBuf), "Unlimited");
        else std::snprintf(capBuf, sizeof(capBuf), "%d FPS", settings.fpsLimit);

        if (DrawFloatSlider("##sl_fps_limit", "FPS Limit", limitF, 0.0f, 240.0f, capBuf, y, 58.0f * s, 26,
                            "Caps maximum frame rate (0 = Off) to keep GPU thermals and fan noise lower.")) {
            settings.fpsLimit = static_cast<int>(std::lround(limitF));
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        y += 68.0f * s;

        const int   capVals[]   = { 0, 30, 60, 120, 144, 240 };
        const char* capLabels[] = { "Off", "30", "60", "120", "144", "240" };
        int capIdx = -1;
        for (int i = 0; i < 6; ++i) if (settings.fpsLimit == capVals[i]) capIdx = i;
        int capHit = DrawSegmentedRow("##seg_fps_cap", capLabels, 6, capIdx, contentX, y, contentW, 36.0f * s,
                                      "Quickly snap FPS Limit to common monitor refresh targets.");
        if (capHit >= 0 && settings.fpsLimit != capVals[capHit]) {
            settings.fpsLimit = capVals[capHit];
            settingsChanged = true;
            m_SettingsDirty = true;
        }
    } else if (m_ActiveTab == SettingsTab::Interface) {
        // Accent color swatches
        DrawTextAt(dl, m_FontSemiBold, m_BaseBodyPx * 0.88f * s, ImVec2(contentX, y), WithAlpha(kColTextSecondary, cAlpha), "ACCENT THEME");
        y += 24.0f * s;

        const float swGap = 10.0f * s;
        const float swW = (contentW - swGap * static_cast<float>(kThemeCount - 1)) / static_cast<float>(kThemeCount);
        const float swH = 44.0f * s;
        for (int i = 0; i < kThemeCount; ++i) {
            ImVec2 bm(contentX + static_cast<float>(i) * (swW + swGap), y);
            ImVec2 bx(bm.x + swW, y + swH);
            char idBuf[32];
            std::snprintf(idBuf, sizeof(idBuf), "##swatch_%d", i);
            ImGui::SetCursorScreenPos(bm);
            bool clicked = ImGui::InvisibleButton(idBuf, ImVec2(swW, swH));
            bool hovered = ImGui::IsItemHovered();
            if (hovered) m_HoveredHint = "Switches menu highlight color and ImGui styling immediately.";

            bool active = (m_AccentIndex == i);
            dl->AddRectFilled(bm, bx, WithAlpha(active ? kColSurfaceHover : kColSurface, cAlpha), 8.0f * s);
            dl->AddRect(bm, bx, WithAlpha(active ? kThemes[i].accentGlow : (hovered ? kColBorderStrong : kColBorderSoft), cAlpha), 8.0f * s, 0, active ? 1.5f : 1.0f);

            float midY = (bm.y + bx.y) * 0.5f;
            dl->AddCircleFilled(ImVec2(bm.x + 20.0f * s, midY), 7.5f * s, WithAlpha(kThemes[i].accentHover, cAlpha));
            DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.86f * s, bm.x + 36.0f * s, midY, WithAlpha(active ? kColTextPrimary : kColTextSecondary, cAlpha), kThemes[i].name);

            if (clicked && !active) {
                m_AccentIndex = i;
                ApplyImGuiStyle();
                char msg[64];
                std::snprintf(msg, sizeof(msg), "Theme changed to %s", kThemes[i].name);
                ShowToast(msg);
            }
        }
        y += swH + 16.0f * s;

        // UI Scale slider (live auto/manual scaling)
        char scBuf[32];
        if (m_UseAutoScale) std::snprintf(scBuf, sizeof(scBuf), "Auto (%.2fx)", s);
        else std::snprintf(scBuf, sizeof(scBuf), "%.2fx", m_UserUiScale);
        float scaleVal = m_UseAutoScale ? s : m_UserUiScale;
        if (DrawFloatSlider("##sl_ui_scale", "UI Scale", scaleVal, 0.78f, 1.32f, scBuf, y, 58.0f * s, 28,
                            "Overrides resolution-based automatic UI scaling. Click Reset to return to Auto.")) {
            m_UseAutoScale = false;
            m_UserUiScale = scaleVal;
        }
        y += 72.0f * s;

        DrawToggleRow("##tgl_compact", "Compact HUD", m_CompactHud, y, contentW, 44.0f * s, 30,
                      "Shrinks in-game status pills to keep maximum viewport space clear.");
        y += 53.0f * s;

        DrawToggleRow("##tgl_graph", "FPS Sparkline Graph", m_ShowFpsGraph, y, contentW, 44.0f * s, 32,
                      "Shows a mini rolling FPS curve inside the top-left gameplay HUD pill.");
        y += 53.0f * s;

        DrawToggleRow("##tgl_keys", "Control Keybind Bar", m_ShowKeyHints, y, contentW, 44.0f * s, 34,
                      "Displays the subtle bottom-center keycap hint bar while playing.");
        y += 53.0f * s;

        DrawToggleRow("##tgl_motion", "Reduced Motion", m_ReducedMotion, y, contentW, 44.0f * s, 36,
                      "Disables slide animations and ambient particles for instant menu snaps.");
    }

    // Dynamic contextual helper hint line above footer
    const char* hintText = m_HoveredHint.empty()
        ? "Hover any option to view its description. All graphics tweaks apply live."
        : m_HoveredHint.c_str();
    DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.80f * s, contentX, footerY - 16.0f * s, WithAlpha(kColTextMuted, alpha), hintText);

    // Footer action bar
    dl->AddLine(ImVec2(pMin.x + sidebarW, footerY), ImVec2(pMax.x, footerY), WithAlpha(kColBorderSoft, alpha), 1.0f);
    const float btnH = 38.0f * s;
    const float btnY = footerY + (footerH - btnH) * 0.5f;

    // Reset button (context-aware per tab)
    const char* resetLabel = (m_ActiveTab == SettingsTab::Interface) ? "RESET UI" : "RESET HIGH";
    const float resetW = 128.0f * s;
    ImVec2 rsMin(contentX, btnY);
    ImVec2 rsMax(rsMin.x + resetW, btnY + btnH);
    ImGui::SetCursorScreenPos(rsMin);
    bool rsClick = ImGui::InvisibleButton("##btn_reset", ImVec2(resetW, btnH));
    bool rsHover = ImGui::IsItemHovered();
    dl->AddRectFilled(rsMin, rsMax, WithAlpha(rsHover ? kColSurfaceHover : kColSurface, alpha), 7.0f * s);
    dl->AddRect(rsMin, rsMax, WithAlpha(rsHover ? kColBorderStrong : kColBorderSoft, alpha), 7.0f * s, 0, 1.0f);
    DrawTextCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.82f * s, rsMin, rsMax, WithAlpha(kColTextSecondary, alpha), resetLabel);
    if (rsClick) {
        if (m_ActiveTab == SettingsTab::Interface) {
            m_AccentIndex   = 0;
            m_UseAutoScale  = true;
            m_UserUiScale   = 1.0f;
            m_CompactHud    = false;
            m_ShowFpsGraph  = true;
            m_ShowKeyHints  = true;
            m_ReducedMotion = false;
            ApplyImGuiStyle();
            ShowToast("Interface reset to defaults");
        } else {
            settings.ApplyPreset(GraphicsPreset::High);
            settingsChanged = true;
            m_SettingsDirty = true;
            ShowToast("Graphics reset to High");
        }
    }

    // Revert button (only when changes were made during this settings session)
    if (m_SettingsDirty) {
        const float revW = 104.0f * s;
        ImVec2 rvMin(rsMax.x + 10.0f * s, btnY);
        ImVec2 rvMax(rvMin.x + revW, btnY + btnH);
        ImGui::SetCursorScreenPos(rvMin);
        bool rvClick = ImGui::InvisibleButton("##btn_revert", ImVec2(revW, btnH));
        bool rvHover = ImGui::IsItemHovered();
        dl->AddRectFilled(rvMin, rvMax, WithAlpha(rvHover ? kColDangerBg : kColSurface, alpha), 7.0f * s);
        dl->AddRect(rvMin, rvMax, WithAlpha(rvHover ? kColDanger : kColBorderSoft, alpha), 7.0f * s, 0, 1.0f);
        DrawTextCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.82f * s, rvMin, rvMax, WithAlpha(rvHover ? kColTextPrimary : kColDanger, alpha), "REVERT");
        if (rvClick) RestoreSnapshot(settings, settingsChanged);
    }

    // Back primary button
    const float backW = 132.0f * s;
    ImVec2 bkMin(contentX + contentW - backW, btnY);
    ImVec2 bkMax(contentX + contentW, btnY + btnH);
    ImGui::SetCursorScreenPos(bkMin);
    bool bkClick = ImGui::InvisibleButton("##btn_back", ImVec2(backW, btnH));
    bool bkHover = ImGui::IsItemHovered();
    float bkAnim = AnimateSlot(38, bkHover, dt, 15.0f);
    DrawGlow(dl, bkMin, bkMax, 7.0f * s, theme.accentHover, (0.25f + 0.50f * bkAnim) * alpha, s);
    dl->AddRectFilled(bkMin, bkMax, WithAlpha(LerpColor(theme.accent, theme.accentHover, bkAnim), alpha), 7.0f * s);
    DrawTextCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.90f * s, bkMin, bkMax, WithAlpha(kColTextPrimary, alpha), "BACK");
    if (bkClick) state = returnState;
}

void UI::DrawHUD(float fps, const char* animName, const char* camModeName, float s) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    // Draw on background draw list so F8 Developer Mode windows always stay on top
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    const float pad = 16.0f * s;
    const float alpha = 0.96f;
    const char* camLbl = (camModeName && *camModeName) ? camModeName : "3P";
    std::string animLbl = FormatAnimLabel(animName);

    // Top-left FPS telemetry pill
    {
        ImU32 fpsCol = FpsColor(fps);
        char fpsNum[24];
        std::snprintf(fpsNum, sizeof(fpsNum), "%.0f", fps);
        float ms = (fps > 0.1f) ? (1000.0f / fps) : 0.0f;
        char msBuf[24];
        std::snprintf(msBuf, sizeof(msBuf), "%.1fms", ms);

        bool showGraph = m_ShowFpsGraph && !m_CompactHud;
        float w = showGraph ? 186.0f * s : (m_CompactHud ? 88.0f * s : 126.0f * s);
        float h = m_CompactHud ? 32.0f * s : 40.0f * s;
        ImVec2 pMin(vp->Pos.x + pad, vp->Pos.y + pad);
        ImVec2 pMax(pMin.x + w, pMin.y + h);

        dl->AddRectFilled(pMin, pMax, WithAlpha(kColPanelGlass, 0.72f), 8.0f * s);
        dl->AddRect(pMin, pMax, WithAlpha(kColBorderSoft, 0.9f), 8.0f * s, 0, 1.0f);

        float midY = (pMin.y + pMax.y) * 0.5f;
        dl->AddCircleFilled(ImVec2(pMin.x + 12.0f * s, midY), 3.6f * s, WithAlpha(fpsCol, alpha));
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * (m_CompactHud ? 0.88f : 0.96f) * s, pMin.x + 22.0f * s, midY, WithAlpha(kColTextPrimary, alpha), fpsNum);
        DrawTextVCentered(dl, m_FontMono, m_BaseMonoPx * 0.72f * s, pMin.x + 54.0f * s, midY + 1.0f * s, WithAlpha(kColTextMuted, alpha), "FPS");

        if (!m_CompactHud && !showGraph) {
            DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.76f * s, pMax.x - 10.0f * s, midY, WithAlpha(kColTextSecondary, alpha), msBuf);
        }
        if (showGraph) {
            DrawSparkline(dl, ImVec2(pMin.x + 88.0f * s, pMin.y + 8.0f * s), ImVec2(pMax.x - 10.0f * s, pMax.y - 8.0f * s),
                          m_FpsHistory, m_FpsHistoryHead, m_FpsHistoryCount, kFpsHistorySize,
                          fpsCol, 0.0f, 0.90f, s * 0.85f);
        }
    }

    // Top-right character state & camera pill
    {
        std::string rightText = animLbl + "  |  " + camLbl;
        ImVec2 txtSz = MeasureText(m_FontSemiBold, m_BaseBodyPx * (m_CompactHud ? 0.78f : 0.84f) * s, rightText.c_str());
        float h = m_CompactHud ? 32.0f * s : 38.0f * s;
        float w = txtSz.x + 34.0f * s;
        ImVec2 pMax(vp->Pos.x + vp->Size.x - pad, vp->Pos.y + pad + h);
        ImVec2 pMin(pMax.x - w, vp->Pos.y + pad);

        dl->AddRectFilled(pMin, pMax, WithAlpha(kColPanelGlass, 0.72f), 8.0f * s);
        dl->AddRect(pMin, pMax, WithAlpha(kColBorderSoft, 0.9f), 8.0f * s, 0, 1.0f);

        float midY = (pMin.y + pMax.y) * 0.5f;
        dl->AddRectFilled(ImVec2(pMin.x + 8.0f * s, midY - 6.0f * s), ImVec2(pMin.x + 11.0f * s, midY + 6.0f * s), WithAlpha(theme.accentHover, alpha), 1.5f * s);
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * (m_CompactHud ? 0.78f : 0.84f) * s, pMin.x + 20.0f * s, midY, WithAlpha(kColTextPrimary, alpha), rightText.c_str());
    }

    // Subtle bottom-center keybind bar
    if (m_ShowKeyHints) {
        const float barH = 34.0f * s;
        const float barW = 294.0f * s;
        ImVec2 bMin(vp->Pos.x + (vp->Size.x - barW) * 0.5f, vp->Pos.y + vp->Size.y - pad - barH);
        ImVec2 bMax(bMin.x + barW, bMin.y + barH);

        dl->AddRectFilled(bMin, bMax, WithAlpha(kColPanelGlass, 0.58f), 17.0f * s);
        dl->AddRect(bMin, bMax, WithAlpha(kColBorderSoft, 0.65f), 17.0f * s, 0, 1.0f);

        float kx = bMin.x + 16.0f * s;
        float ky = (bMin.y + bMax.y) * 0.5f;
        DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.92f * s, kx, ky, "V", "Cam", 0.86f, s);
        DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.92f * s, kx, ky, "F8", "Dev", 0.86f, s);
        DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.92f * s, kx, ky, "ESC", "Pause", 0.86f, s);
    }

    // Subtle center reticle dot when in First-Person mode
    if (std::strcmp(camLbl, "1P") == 0) {
        ImVec2 c(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f);
        dl->AddCircleFilled(c, 3.0f * s, WithAlpha(kColObsidian, 0.45f));
        dl->AddCircleFilled(c, 1.8f * s, WithAlpha(kColTextPrimary, 0.82f));
    }
}

void UI::DrawToast(float s) {
    if (m_ToastTimer <= 0.0f || m_ToastText.empty()) return;

    float tNorm = m_ToastTimer / m_ToastDuration;
    float fadeIn  = std::min(1.0f, (m_ToastDuration - m_ToastTimer) * 8.0f);
    float fadeOut = std::min(1.0f, tNorm * 4.5f);
    float alpha   = std::min(fadeIn, fadeOut);
    float lift    = (1.0f - fadeIn) * 16.0f * s;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    ImVec2 txtSz = MeasureText(m_FontSemiBold, m_BaseBodyPx * 0.88f * s, m_ToastText.c_str());
    float w = txtSz.x + 40.0f * s;
    float h = 38.0f * s;
    ImVec2 pMax(vp->Pos.x + vp->Size.x - 24.0f * s, vp->Pos.y + vp->Size.y - 24.0f * s + lift);
    ImVec2 pMin(pMax.x - w, pMax.y - h);

    dl->AddRectFilled(pMin, pMax, WithAlpha(kColPanelGlass, 0.94f * alpha), 8.0f * s);
    dl->AddRect(pMin, pMax, WithAlpha(theme.accentGlow, 0.55f * alpha), 8.0f * s, 0, 1.0f);
    dl->AddCircleFilled(ImVec2(pMin.x + 16.0f * s, (pMin.y + pMax.y) * 0.5f), 4.0f * s, WithAlpha(theme.accentHover, alpha));
    DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.88f * s, pMin.x + 28.0f * s, (pMin.y + pMax.y) * 0.5f, WithAlpha(kColTextPrimary, alpha), m_ToastText.c_str());
}

void UI::EndFrame() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void UI::Shutdown() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}