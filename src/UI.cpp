// src/UI.cpp
#include "UI.h"
#include "Game.h"
#include "SettingsIO.h"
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

struct ThemePalette {
    const char* name;
    ImU32 accent;
    ImU32 accentHover;
    ImU32 accentLine;
    ImVec4 accentVec;
};

const ThemePalette kThemes[] = {
    { "Blue",    IM_COL32(37,  99,  235, 255), IM_COL32(59,  130, 246, 255), IM_COL32(147, 197, 253, 255), ImVec4(0.145f, 0.388f, 0.922f, 1.0f) },
    { "Cyan",    IM_COL32(8,   145, 178, 255), IM_COL32(14,  165, 233, 255), IM_COL32(125, 211, 252, 255), ImVec4(0.031f, 0.569f, 0.698f, 1.0f) },
    { "Crimson", IM_COL32(185, 28,  28,  255), IM_COL32(220, 38,  38,  255), IM_COL32(252, 165, 165, 255), ImVec4(0.725f, 0.110f, 0.110f, 1.0f) },
    { "Emerald", IM_COL32(4,   120, 87,  255), IM_COL32(5,   150, 105, 255), IM_COL32(110, 231, 183, 255), ImVec4(0.016f, 0.471f, 0.341f, 1.0f) },
};
constexpr int kThemeCount = static_cast<int>(sizeof(kThemes) / sizeof(kThemes[0]));

// Neutral dark ramp so the live 3D scene remains legible
constexpr ImU32 kColBackdrop      = IM_COL32(10,  12,  16,  255);
constexpr ImU32 kColRowGlass      = IM_COL32(24,  28,  36,  142);
constexpr ImU32 kColRowHover      = IM_COL32(42,  48,  60,  178);
constexpr ImU32 kColCardGlass     = IM_COL32(16,  19,  25,  218);
constexpr ImU32 kColTrack         = IM_COL32(255, 255, 255, 28);
constexpr ImU32 kColHairline      = IM_COL32(255, 255, 255, 36);
constexpr ImU32 kColHairlineHover = IM_COL32(255, 255, 255, 84);
constexpr ImU32 kColTextPrimary   = IM_COL32(244, 246, 248, 255);
constexpr ImU32 kColTextSecondary = IM_COL32(196, 203, 214, 255);
constexpr ImU32 kColTextMuted     = IM_COL32(142, 151, 165, 255);
constexpr ImU32 kColDanger        = IM_COL32(248, 113, 113, 255);
constexpr ImU32 kColDangerBg      = IM_COL32(127, 29,  29,  155);
constexpr ImU32 kColGood          = IM_COL32(74,  222, 128, 255);
constexpr ImU32 kColWarn          = IM_COL32(251, 191, 36,  255);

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

void DrawChevronRight(ImDrawList* dl, const ImVec2& center, float size, ImU32 col, float thickness) {
    dl->AddLine(ImVec2(center.x - size * 0.4f, center.y - size * 0.65f),
                ImVec2(center.x + size * 0.35f, center.y), col, thickness);
    dl->AddLine(ImVec2(center.x + size * 0.35f, center.y),
                ImVec2(center.x - size * 0.4f, center.y + size * 0.65f), col, thickness);
}

ImU32 FpsColor(float fps) {
    if (fps >= 58.0f) return kColGood;
    if (fps >= 30.0f) return kColWarn;
    return kColDanger;
}

std::string FormatAnimLabel(const char* raw) {
    if (!raw || !*raw) return "Idle";
    std::string out(raw);
    for (char& c : out) {
        if (c == '_') c = ' ';
    }
    if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') {
        out[0] = static_cast<char>(out[0] - 'a' + 'A');
    }
    return out;
}

const char* PresetDisplayName(int idx) {
    switch (idx) {
        case 0: return "Low";
        case 1: return "Medium";
        case 2: return "High";
        case 3: return "Ultra";
        case 4: return "Cinematic";
        case 5: return "Custom";
        case 6: return "Auto";
        default: return "Custom";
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

    if (targetFps > 0.0f && targetFps < maxVal) {
        float y = pMax.y - (targetFps / maxVal) * h;
        dl->AddLine(ImVec2(pMin.x, y), ImVec2(pMax.x, y), WithAlpha(kColHairline, alpha), 1.0f);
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

    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        ImVec2 quad[4] = {
            pts[i],
            pts[i + 1],
            ImVec2(pts[i + 1].x, pMax.y),
            ImVec2(pts[i].x, pMax.y)
        };
        dl->AddConvexPolyFilled(quad, 4, WithAlpha(lineCol, 0.12f * alpha));
    }

    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), WithAlpha(lineCol, 0.90f * alpha), 0, 1.6f * s);
    dl->AddCircleFilled(pts.back(), 2.5f * s, WithAlpha(lineCol, alpha));
}

void DrawKeycap(ImDrawList* dl, ImFont* font, float sizePx, float& cursorX, float centerY,
                const char* keyLabel, const char* actionLabel, float alpha, float s) {
    ImVec2 keySz = MeasureText(font, sizePx * 0.84f, keyLabel);
    float kw = std::max(keySz.x + 12.0f * s, 22.0f * s);
    float kh = 20.0f * s;
    ImVec2 kMin(cursorX, centerY - kh * 0.5f);
    ImVec2 kMax(cursorX + kw, centerY + kh * 0.5f);

    dl->AddRectFilled(kMin, kMax, WithAlpha(kColRowGlass, alpha), 3.0f * s);
    dl->AddRect(kMin, kMax, WithAlpha(kColHairline, alpha), 3.0f * s, 0, 1.0f);
    DrawTextCentered(dl, font, sizePx * 0.84f, kMin, kMax, WithAlpha(kColTextPrimary, alpha), keyLabel);

    cursorX = kMax.x + 6.0f * s;
    ImVec2 actSz = MeasureText(font, sizePx * 0.86f, actionLabel);
    DrawTextVCentered(dl, font, sizePx * 0.86f, cursorX, centerY, WithAlpha(kColTextSecondary, alpha), actionLabel);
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
        "assets/fonts/consolab.ttf",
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

    style.WindowRounding    = 6.0f;
    style.ChildRounding     = 4.0f;
    style.FrameRounding     = 4.0f;
    style.PopupRounding     = 4.0f;
    style.ScrollbarRounding = 4.0f;
    style.GrabRounding      = 4.0f;
    style.TabRounding       = 4.0f;
    style.WindowBorderSize  = 1.0f;
    style.FrameBorderSize   = 0.0f;
    style.WindowPadding     = ImVec2(14.0f, 12.0f);
    style.FramePadding      = ImVec2(10.0f, 6.0f);
    style.ItemSpacing       = ImVec2(8.0f, 8.0f);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]             = ImVec4(0.96f, 0.97f, 0.98f, 1.00f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.56f, 0.60f, 0.66f, 1.00f);
    c[ImGuiCol_WindowBg]         = ImVec4(0.06f, 0.07f, 0.10f, 0.92f);
    c[ImGuiCol_ChildBg]          = ImVec4(0.09f, 0.11f, 0.14f, 0.65f);
    c[ImGuiCol_PopupBg]          = ImVec4(0.07f, 0.08f, 0.11f, 0.96f);
    c[ImGuiCol_Border]           = ImVec4(1.00f, 1.00f, 1.00f, 0.12f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.12f, 0.14f, 0.19f, 0.95f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.18f, 0.21f, 0.28f, 0.95f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.22f, 0.26f, 0.34f, 0.95f);
    c[ImGuiCol_CheckMark]        = theme.accentVec;
    c[ImGuiCol_SliderGrab]       = theme.accentVec;
    c[ImGuiCol_SliderGrabActive] = theme.accentVec;
    c[ImGuiCol_Button]           = ImVec4(0.13f, 0.16f, 0.21f, 0.92f);
    c[ImGuiCol_ButtonHovered]    = theme.accentVec;
    c[ImGuiCol_ButtonActive]     = theme.accentVec;
    c[ImGuiCol_Separator]        = ImVec4(1.00f, 1.00f, 1.00f, 0.10f);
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
    m_Snapshot.renderDistance   = settings.renderDistance;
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
    settings.renderDistance   = m_Snapshot.renderDistance;
    settings.shadowResolution = m_Snapshot.shadowResolution;
    settings.enableBloom      = m_Snapshot.enableBloom;
    settings.enableVSync      = m_Snapshot.enableVSync;
    settings.fogDensity       = m_Snapshot.fogDensity;
    settings.fpsLimit         = m_Snapshot.fpsLimit;
    settingsChanged           = true;
    m_SettingsDirty           = false;

    UiPrefsSave prefs{
        m_AccentIndex, m_UseAutoScale, m_UserUiScale,
        m_CompactHud, m_ShowFpsGraph, m_ShowKeyHints, m_ReducedMotion
    };
    SettingsIO::Save(settings, &prefs);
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
    if (!m_UseAutoScale) return std::clamp(m_UserUiScale, 0.78f, 1.32f);
    return std::clamp(viewportHeight / 1080.0f, 0.80f, 1.35f);
}

void UI::BeginFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void UI::Draw(GameState& state, GameState returnState, Settings& settings,
              bool& quitRequested, bool& settingsChanged,
              float fps, const char* animName, const char* camModeName,
              const ShooterHudState* shooter) {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiViewport* viewport = ImGui::GetMainViewport();

    float dt = std::clamp(io.DeltaTime, 0.0f, 0.05f);
    m_Clock += dt;
    UpdateTelemetry(fps, dt);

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
        m_TabAnim    = 1.0f;
    } else {
        m_ScreenAnim = std::min(1.0f, m_ScreenAnim + dt * 5.8f);
        m_TabAnim    = std::min(1.0f, m_TabAnim + dt * 7.2f);
    }

    const float s = ComputeScale(viewport->Size.y);

    if (state == GameState::Playing) {
        DrawHUD(fps, animName, camModeName, s, shooter);
        DrawToast(s);
        m_JustEnteredState = false;
        return;
    }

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
        DrawSettingsMenu(state, returnState, settings, settingsChanged, fps, s, dt,
                         shooter ? shooter->cameraCfg : nullptr);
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
    const float slide = (1.0f - ease) * 16.0f * s;

    const ImVec2 vpMin = vp->Pos;
    const ImVec2 vpMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);

    const float scrimEnd = vpMin.x + vp->Size.x * 0.54f;
    dl->AddRectFilledMultiColor(
        vpMin,
        ImVec2(scrimEnd, vpMax.y),
        WithAlpha(kColBackdrop, 0.82f * alpha),
        WithAlpha(kColBackdrop, 0.00f),
        WithAlpha(kColBackdrop, 0.00f),
        WithAlpha(kColBackdrop, 0.88f * alpha)
    );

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

    const float marginX = std::max(44.0f * s, vp->Size.x * 0.055f) - slide;
    const float colW    = std::min(360.0f * s, vp->Size.x * 0.34f);
    float y = vpMin.y + vp->Size.y * 0.21f;

    DrawTextAt(dl, m_FontTitle, m_BaseTitlePx * 1.02f * s, ImVec2(marginX, y),
               WithAlpha(kColTextPrimary, alpha), "REMY 3D");
    y += m_BaseTitlePx * 1.08f * s;

    dl->AddRectFilled(ImVec2(marginX, y), ImVec2(marginX + 56.0f * s, y + 2.5f * s),
                      WithAlpha(theme.accentHover, alpha), 1.0f);
    y += 14.0f * s;

    std::string animLbl = FormatAnimLabel(animName);
    char metaBuf[96];
    std::snprintf(metaBuf, sizeof(metaBuf), "%s  ·  %.0f fps", animLbl.c_str(), fps);
    DrawTextAt(dl, m_FontBody, m_BaseBodyPx * 0.92f * s, ImVec2(marginX, y),
               WithAlpha(kColTextSecondary, alpha), metaBuf);
    y += 38.0f * s;

    struct MenuRow {
        const char* id;
        const char* label;
        const char* hint;
        bool primary;
        bool danger;
    };
    const MenuRow rows[kItemCount] = {
        { "##mm_play",     "Start Game", "Enter live scene", true,  false },
        { "##mm_settings", "Settings",   "Graphics & HUD",   false, false },
        { "##mm_quit",     "Quit",       "Exit game",        false, true  },
    };

    for (int i = 0; i < kItemCount; ++i) {
        const float rh = (rows[i].primary ? 58.0f : 52.0f) * s;
        ImVec2 rMin(marginX, y);
        ImVec2 rMax(marginX + colW, y + rh);

        ImGui::SetCursorScreenPos(rMin);
        bool clicked = ImGui::InvisibleButton(rows[i].id, ImVec2(colW, rh));
        bool hovered = ImGui::IsItemHovered();
        if (hovered) m_MenuIndex = i;

        bool focused = hovered || (m_KeyboardNavActive && m_MenuIndex == i);
        float hAnim = AnimateSlot(i, focused, dt, 16.0f);

        ImVec2 dMin(rMin.x + hAnim * 4.0f * s, rMin.y);
        ImVec2 dMax(rMax.x + hAnim * 4.0f * s, rMax.y);

        if (rows[i].primary) {
            ImU32 fill = LerpColor(theme.accent, theme.accentHover, hAnim);
            dl->AddRectFilled(dMin, dMax, WithAlpha(fill, 0.95f * alpha), 3.0f * s);
            dl->AddRect(dMin, dMax, WithAlpha(theme.accentLine, (0.35f + 0.35f * hAnim) * alpha), 3.0f * s, 0, 1.0f);
        } else {
            ImU32 bg = rows[i].danger
                ? LerpColor(kColRowGlass, kColDangerBg, hAnim)
                : LerpColor(kColRowGlass, kColRowHover, hAnim);
            ImU32 brd = rows[i].danger
                ? LerpColor(kColHairline, kColDanger, hAnim * 0.8f)
                : LerpColor(kColHairline, kColHairlineHover, hAnim);
            dl->AddRectFilled(dMin, dMax, WithAlpha(bg, alpha), 3.0f * s);
            dl->AddRect(dMin, dMax, WithAlpha(brd, alpha), 3.0f * s, 0, 1.0f);
            if (hAnim > 0.02f) {
                dl->AddRectFilled(ImVec2(dMin.x, dMin.y), ImVec2(dMin.x + 3.0f * s, dMax.y),
                                  WithAlpha(rows[i].danger ? kColDanger : theme.accentHover, hAnim * alpha), 1.0f);
            }
        }

        float midY = (dMin.y + dMax.y) * 0.5f;
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseSemiPx * (rows[i].primary ? 1.04f : 0.96f) * s,
                          dMin.x + 18.0f * s, midY,
                          WithAlpha(rows[i].danger && !rows[i].primary ? LerpColor(kColTextPrimary, kColDanger, hAnim) : kColTextPrimary, alpha),
                          rows[i].label);
        DrawTextRight(dl, m_FontBody, m_BaseBodyPx * 0.84f * s, dMax.x - 34.0f * s, midY,
                      WithAlpha(rows[i].primary ? kColTextPrimary : kColTextMuted, alpha), rows[i].hint);
        DrawChevronRight(dl, ImVec2(dMax.x - 16.0f * s, midY), 6.0f * s,
                         WithAlpha(rows[i].primary ? kColTextPrimary : kColTextSecondary, alpha), 1.6f * s);

        if (clicked || (enterPressed && m_KeyboardNavActive && m_MenuIndex == i)) {
            if (i == 0) state = GameState::Playing;
            else if (i == 1) state = GameState::SettingsMenu;
            else if (i == 2) quitRequested = true;
        }
        y += rh + 6.0f * s;
    }

    float kx = std::max(44.0f * s, vp->Size.x * 0.055f);
    float ky = vpMax.y - 38.0f * s;
    DrawKeycap(dl, m_FontMono, m_BaseMonoPx * s, kx, ky, "WASD", "Move", alpha, s);
    DrawKeycap(dl, m_FontMono, m_BaseMonoPx * s, kx, ky, "V", "Camera", alpha, s);
    DrawKeycap(dl, m_FontMono, m_BaseMonoPx * s, kx, ky, "F8", "Dev", alpha, s);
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
    const float slide = (1.0f - ease) * 12.0f * s;

    const ImVec2 vpMin = vp->Pos;
    const ImVec2 vpMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);

    dl->AddRectFilled(vpMin, vpMax, WithAlpha(kColBackdrop, 0.54f * alpha));

    const float panelW = std::min(460.0f * s, vp->Size.x - 64.0f * s);
    const float panelH = 388.0f * s;
    const ImVec2 pMin(
        std::floor(vpMin.x + (vp->Size.x - panelW) * 0.5f),
        std::floor(vpMin.y + (vp->Size.y - panelH) * 0.5f + slide)
    );
    const ImVec2 pMax(pMin.x + panelW, pMin.y + panelH);

    dl->AddRectFilled(pMin, pMax, WithAlpha(kColCardGlass, alpha), 4.0f * s);
    dl->AddRect(pMin, pMax, WithAlpha(kColHairline, alpha), 4.0f * s, 0, 1.0f);
    dl->AddRectFilled(ImVec2(pMin.x, pMin.y), ImVec2(pMin.x + 88.0f * s, pMin.y + 2.5f * s),
                      WithAlpha(theme.accentHover, alpha), 1.0f);

    const float pad = 24.0f * s;
    float y = pMin.y + 22.0f * s;

    DrawTextAt(dl, m_FontTitle, m_BaseTitlePx * 0.64f * s, ImVec2(pMin.x + pad, y),
               WithAlpha(kColTextPrimary, alpha), "PAUSED");
    DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.80f * s, pMax.x - pad, y + 18.0f * s,
                  WithAlpha(kColTextMuted, alpha), "ESC RESUME");
    y += 48.0f * s;

    const float stripH = 44.0f * s;
    ImVec2 stMin(pMin.x + pad, y);
    ImVec2 stMax(pMax.x - pad, y + stripH);
    dl->AddRectFilled(stMin, stMax, WithAlpha(kColRowGlass, alpha), 3.0f * s);
    dl->AddRect(stMin, stMax, WithAlpha(kColHairline, alpha), 3.0f * s, 0, 1.0f);

    char fpsBuf[24];
    std::snprintf(fpsBuf, sizeof(fpsBuf), "%.0f FPS", fps);
    std::string animLbl = FormatAnimLabel(animName);
    const char* camLbl = (camModeName && *camModeName) ? camModeName : "3P";

    float thirdW = (stMax.x - stMin.x) / 3.0f;
    const char* vals[3] = { fpsBuf, animLbl.c_str(), camLbl };
    ImU32 cols[3]       = { FpsColor(fps), kColTextPrimary, theme.accentLine };
    for (int i = 0; i < 3; ++i) {
        float sx = stMin.x + static_cast<float>(i) * thirdW;
        if (i > 0) dl->AddLine(ImVec2(sx, stMin.y + 9.0f * s), ImVec2(sx, stMax.y - 9.0f * s), WithAlpha(kColHairline, alpha), 1.0f);
        DrawTextCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.88f * s,
                         ImVec2(sx, stMin.y), ImVec2(sx + thirdW, stMax.y),
                         WithAlpha(cols[i], alpha), vals[i]);
    }
    y += stripH + 16.0f * s;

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
    const char* labels[kItemCount] = { "Resume", "Settings", "Main Menu", "Quit Game" };
    const bool primary[kItemCount] = { true, false, false, false };
    const bool danger[kItemCount]  = { false, false, false, true };

    const float btnW = panelW - pad * 2.0f;
    for (int i = 0; i < kItemCount; ++i) {
        if (i == 3) y += 6.0f * s;
        const float bh = 46.0f * s;
        ImVec2 bMin(pMin.x + pad, y);
        ImVec2 bMax(bMin.x + btnW, y + bh);

        ImGui::SetCursorScreenPos(bMin);
        bool clicked = ImGui::InvisibleButton(ids[i], ImVec2(btnW, bh));
        bool hovered = ImGui::IsItemHovered();
        if (hovered) m_MenuIndex = i;

        bool focused = hovered || (m_KeyboardNavActive && m_MenuIndex == i);
        float hAnim = AnimateSlot(i, focused, dt, 16.0f);

        if (primary[i]) {
            dl->AddRectFilled(bMin, bMax, WithAlpha(LerpColor(theme.accent, theme.accentHover, hAnim), alpha), 3.0f * s);
        } else if (danger[i]) {
            dl->AddRectFilled(bMin, bMax, WithAlpha(LerpColor(kColRowGlass, kColDangerBg, hAnim), alpha), 3.0f * s);
            dl->AddRect(bMin, bMax, WithAlpha(LerpColor(kColHairline, kColDanger, hAnim * 0.8f), alpha), 3.0f * s, 0, 1.0f);
        } else {
            dl->AddRectFilled(bMin, bMax, WithAlpha(LerpColor(kColRowGlass, kColRowHover, hAnim), alpha), 3.0f * s);
            dl->AddRect(bMin, bMax, WithAlpha(LerpColor(kColHairline, kColHairlineHover, hAnim), alpha), 3.0f * s, 0, 1.0f);
        }

        DrawTextCentered(dl, m_FontSemiBold, m_BaseSemiPx * 0.94f * s, bMin, bMax,
                         WithAlpha(danger[i] ? LerpColor(kColTextPrimary, kColDanger, hAnim) : kColTextPrimary, alpha),
                         labels[i]);

        if (clicked || (enterPressed && m_KeyboardNavActive && m_MenuIndex == i)) {
            if (i == 0) state = GameState::Playing;
            else if (i == 1) state = GameState::SettingsMenu;
            else if (i == 2) state = GameState::MainMenu;
            else if (i == 3) quitRequested = true;
        }
        y += bh + 6.0f * s;
    }
}

void UI::DrawSettingsMenu(GameState& state, GameState returnState, Settings& settings,
                          bool& settingsChanged, float fps, float s, float dt,
                          CameraSettings* cameraCfg) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    auto PersistNow = [&](const char* toastMsg) {
        UiPrefsSave prefs{
            m_AccentIndex, m_UseAutoScale, m_UserUiScale,
            m_CompactHud, m_ShowFpsGraph, m_ShowKeyHints, m_ReducedMotion
        };
        if (SettingsIO::Save(settings, &prefs)) {
            m_SettingsDirty = false;
            ShowToast(toastMsg);
        } else {
            ShowToast("Failed to save settings");
        }
    };

    if (!m_JustEnteredState && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if (m_SettingsDirty) PersistNow("Settings saved");
        state = returnState;
        return;
    }

    const float ease     = EaseOutCubic(m_ScreenAnim);
    const float alpha    = ease;
    const float tabEase  = EaseOutCubic(m_TabAnim);
    const float tabSlide = (1.0f - tabEase) * 8.0f * s;

    const ImVec2 vpMin = vp->Pos;
    const ImVec2 vpMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);

    dl->AddRectFilledMultiColor(
        vpMin,
        ImVec2(vpMin.x + vp->Size.x * 0.72f, vpMax.y),
        WithAlpha(kColBackdrop, 0.78f * alpha),
        WithAlpha(kColBackdrop, 0.14f * alpha),
        WithAlpha(kColBackdrop, 0.14f * alpha),
        WithAlpha(kColBackdrop, 0.84f * alpha)
    );

    const float leftPad   = std::max(36.0f * s, vp->Size.x * 0.055f);
    const float contentW  = std::min(740.0f * s, vp->Size.x * 0.58f);
    const float rightEdge = leftPad + contentW;

    float y = vpMin.y + 42.0f * s;

    DrawTextAt(dl, m_FontTitle, m_BaseTitlePx * 0.92f * s, ImVec2(leftPad, y),
               WithAlpha(kColTextPrimary, alpha), "SETTINGS");
    DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.84f * s, rightEdge, y + 32.0f * s,
                  WithAlpha(m_SettingsDirty ? kColWarn : kColTextMuted, alpha),
                  m_SettingsDirty ? "Modified" : "Applied");
    y += 66.0f * s;

    const char* tabLabels[4] = { "Graphics", "Performance", "Camera", "Interface" };
    const SettingsTab tabEnums[4] = { SettingsTab::Graphics, SettingsTab::Performance, SettingsTab::Camera, SettingsTab::Interface };
    float tx = leftPad;
    const float tabH = 34.0f * s;

    for (int i = 0; i < 4; ++i) {
        ImVec2 tSz = MeasureText(m_FontSemiBold, m_BaseSemiPx * 0.96f * s, tabLabels[i]);
        float tw = tSz.x + 8.0f * s;
        ImVec2 tMin(tx, y);
        ImVec2 tMax(tx + tw, y + tabH);

        ImGui::SetCursorScreenPos(tMin);
        bool clicked = ImGui::InvisibleButton(tabLabels[i], ImVec2(tw, tabH));
        bool hovered = ImGui::IsItemHovered();
        bool active  = (m_ActiveTab == tabEnums[i]);

        if (clicked && !active) {
            m_ActiveTab = tabEnums[i];
            m_TabAnim = m_ReducedMotion ? 1.0f : 0.0f;
            m_SettingsScrollY = 0.0f;
            m_HoveredHint.clear();
        }

        DrawTextVCentered(dl, m_FontSemiBold, m_BaseSemiPx * 0.96f * s, tMin.x + 4.0f * s, (tMin.y + tMax.y) * 0.5f,
                          WithAlpha(active ? kColTextPrimary : (hovered ? kColTextSecondary : kColTextMuted), alpha), tabLabels[i]);

        if (active) {
            dl->AddRectFilled(ImVec2(tMin.x, tMax.y - 2.5f * s), ImVec2(tMax.x, tMax.y),
                              WithAlpha(theme.accentHover, alpha), 1.0f);
        }
        tx += tw + 26.0f * s;
    }
    y += tabH;
    dl->AddLine(ImVec2(leftPad, y), ImVec2(rightEdge, y), WithAlpha(kColHairline, alpha), 1.0f);
    y += 14.0f * s;

    const float footerH = 74.0f * s;
    const float listTop = y;
    const float listBot = vpMax.y - footerH;
    const float listH   = std::max(180.0f * s, listBot - listTop);

    ImGui::SetCursorScreenPos(ImVec2(leftPad, listTop));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild("##settings_rows", ImVec2(contentW + 16.0f * s, listH), false,
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
        m_SettingsScrollY -= ImGui::GetIO().MouseWheel * 44.0f * s;
    }

    dl->PushClipRect(ImVec2(leftPad, listTop), ImVec2(rightEdge, listBot), true);

    const int curPresetIdx = static_cast<int>(settings.preset);
    const float rowW = contentW;
    const float cAlpha = alpha * tabEase;
    m_HoveredHint.clear();

    auto RowRect = [&](float ry, float rh) -> ImVec2 {
        (void)rh;
        return ImVec2(leftPad, listTop - m_SettingsScrollY + ry + tabSlide * 0.4f);
    };

    auto DrawHairlineRow = [&](const char* id, const char* label, const char* valueText,
                               float ry, float rh, bool activeHighlight, const char* hint) -> bool {
        ImVec2 rMin = RowRect(ry, rh);
        ImVec2 rMax(rMin.x + rowW, rMin.y + rh);
        ImGui::SetCursorScreenPos(rMin);
        bool clicked = ImGui::InvisibleButton(id, ImVec2(rowW, rh));
        bool hovered = ImGui::IsItemHovered();
        if (hovered && hint) m_HoveredHint = hint;

        ImU32 bg = activeHighlight ? WithAlpha(theme.accent, 0.24f * cAlpha)
                 : (hovered ? WithAlpha(kColRowHover, cAlpha) : WithAlpha(kColRowGlass, cAlpha));
        dl->AddRectFilled(rMin, rMax, bg, 2.0f * s);
        dl->AddRect(rMin, rMax, WithAlpha(activeHighlight ? theme.accentLine : (hovered ? kColHairlineHover : kColHairline), cAlpha), 2.0f * s, 0, 1.0f);

        float midY = (rMin.y + rMax.y) * 0.5f;
        DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.96f * s, rMin.x + 18.0f * s, midY, WithAlpha(kColTextPrimary, cAlpha), label);
        if (valueText) {
            DrawTextRight(dl, m_FontSemiBold, m_BaseBodyPx * 0.92f * s, rMax.x - 18.0f * s, midY,
                          WithAlpha(activeHighlight ? kColTextPrimary : kColTextSecondary, cAlpha), valueText);
        }
        return clicked;
    };

    auto DrawHairlineToggle = [&](const char* id, const char* label, bool& value,
                                  float ry, float rh, int slot, const char* hint) -> bool {
        ImVec2 rMin = RowRect(ry, rh);
        ImVec2 rMax(rMin.x + rowW, rMin.y + rh);
        ImGui::SetCursorScreenPos(rMin);
        bool clicked = ImGui::InvisibleButton(id, ImVec2(rowW, rh));
        bool hovered = ImGui::IsItemHovered();
        if (hovered && hint) m_HoveredHint = hint;
        if (clicked) value = !value;

        float tAnim = AnimateSlot(slot, value, dt, 16.0f);
        dl->AddRectFilled(rMin, rMax, WithAlpha(hovered ? kColRowHover : kColRowGlass, cAlpha), 2.0f * s);
        dl->AddRect(rMin, rMax, WithAlpha(hovered ? kColHairlineHover : kColHairline, cAlpha), 2.0f * s, 0, 1.0f);

        float midY = (rMin.y + rMax.y) * 0.5f;
        DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.96f * s, rMin.x + 18.0f * s, midY, WithAlpha(kColTextPrimary, cAlpha), label);

        const float swW = 42.0f * s;
        const float swH = 20.0f * s;
        ImVec2 swMin(rMax.x - 18.0f * s - swW, midY - swH * 0.5f);
        ImVec2 swMax(swMin.x + swW, swMin.y + swH);
        dl->AddRectFilled(swMin, swMax, WithAlpha(LerpColor(kColTrack, theme.accentHover, tAnim), cAlpha), swH * 0.5f);
        float knobR = (swH - 6.0f * s) * 0.5f;
        float knobX = swMin.x + 3.0f * s + knobR + tAnim * (swW - 6.0f * s - knobR * 2.0f);
        dl->AddCircleFilled(ImVec2(knobX, midY), knobR, WithAlpha(kColTextPrimary, cAlpha));
        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.78f * s, swMin.x - 10.0f * s, midY,
                      WithAlpha(value ? theme.accentLine : kColTextMuted, cAlpha), value ? "On" : "Off");
        return clicked;
    };

    auto DrawHairlineSlider = [&](const char* id, const char* label, float& value, float minV, float maxV,
                                  const char* valueText, float ry, float rh, const char* hint) -> bool {
        ImVec2 rMin = RowRect(ry, rh);
        ImVec2 rMax(rMin.x + rowW, rMin.y + rh);
        dl->AddRectFilled(rMin, rMax, WithAlpha(kColRowGlass, cAlpha), 2.0f * s);
        dl->AddRect(rMin, rMax, WithAlpha(kColHairline, cAlpha), 2.0f * s, 0, 1.0f);

        float topY = rMin.y + rh * 0.36f;
        DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.96f * s, rMin.x + 18.0f * s, topY, WithAlpha(kColTextPrimary, cAlpha), label);
        DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.88f * s, rMax.x - 18.0f * s, topY, WithAlpha(theme.accentLine, cAlpha), valueText);

        const float padX = 18.0f * s;
        const float trackY = rMax.y - 13.0f * s;
        ImVec2 trMin(rMin.x + padX, trackY - 2.0f * s);
        ImVec2 trMax(rMax.x - padX, trackY + 2.0f * s);

        ImGui::SetCursorScreenPos(ImVec2(trMin.x, trackY - 10.0f * s));
        ImGui::InvisibleButton(id, ImVec2(trMax.x - trMin.x, 20.0f * s));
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
        dl->AddRectFilled(trMin, trMax, WithAlpha(kColTrack, cAlpha), 1.0f);
        if (fillX > trMin.x + 1.0f) {
            dl->AddRectFilled(trMin, ImVec2(fillX, trMax.y), WithAlpha(theme.accentHover, cAlpha), 1.0f);
        }
        dl->AddCircleFilled(ImVec2(fillX, trackY), (hovered || active ? 6.2f : 4.8f) * s, WithAlpha(kColTextPrimary, cAlpha));
        return changed;
    };

    float ry = 0.0f;
    const float rh = 46.0f * s;
    const float gap = 5.0f * s;

    if (m_ActiveTab == SettingsTab::Graphics) {
        const GraphicsPreset presets[] = {
            GraphicsPreset::Low, GraphicsPreset::Medium, GraphicsPreset::High,
            GraphicsPreset::Ultra, GraphicsPreset::Cinematic, GraphicsPreset::Auto, GraphicsPreset::Custom
        };
        if (DrawHairlineRow("##preset_cycle", "Quality Preset", PresetDisplayName(curPresetIdx), ry, rh, false,
                           "Click to cycle quality presets (Low, Medium, High, Ultra, Cinematic, Auto, Custom).")) {
            int next = (curPresetIdx + 1) % 7;
            settings.ApplyPreset(presets[next]);
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += rh + gap;

        char rsBuf[64];
        int intW = static_cast<int>(std::lround(vp->Size.x * settings.renderScale));
        int intH = static_cast<int>(std::lround(vp->Size.y * settings.renderScale));
        std::snprintf(rsBuf, sizeof(rsBuf), "%.2fx (%dx%d)", settings.renderScale, intW, intH);
        if (DrawHairlineSlider("##sl_scale", "Render Scale", settings.renderScale, 0.50f, 2.00f, rsBuf, ry, 58.0f * s,
                             "Internal 3D resolution multiplier applied live.")) {
            settings.preset = GraphicsPreset::Custom;
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += 58.0f * s + gap;

        char rdBuf[32];
        std::snprintf(rdBuf, sizeof(rdBuf), "%.0f m", settings.renderDistance);
        if (DrawHairlineSlider("##sl_dist", "Render Distance", settings.renderDistance, 100.0f, 2000.0f, rdBuf, ry, 58.0f * s,
                             "Long-distance camera far clipping plane in meters.")) {
            settings.preset = GraphicsPreset::Custom;
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += 58.0f * s + gap;

        const int shVals[] = { 1024, 2048, 4096 };
        char shBuf[32];
        std::snprintf(shBuf, sizeof(shBuf), "%d px", settings.shadowResolution);
        if (DrawHairlineRow("##seg_shadow", "Shadow Resolution", shBuf, ry, rh, false,
                           "Click to cycle shadow map resolution (1024, 2048, 4096).")) {
            int idx = settings.shadowResolution == 1024 ? 0 : (settings.shadowResolution == 4096 ? 2 : 1);
            settings.shadowResolution = shVals[(idx + 1) % 3];
            settings.preset = GraphicsPreset::Custom;
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += rh + gap;

        char fogBuf[32];
        std::snprintf(fogBuf, sizeof(fogBuf), "%.4f", settings.fogDensity);
        if (DrawHairlineSlider("##sl_fog", "Fog Density", settings.fogDensity, 0.0f, 0.03f, fogBuf, ry, 58.0f * s,
                             "Exponential atmospheric haze density.")) {
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += 58.0f * s + gap;

        if (DrawHairlineToggle("##tgl_bloom", "HDR Bloom", settings.enableBloom, ry, rh, 10,
                               "Soft highlight bloom around bright lights.")) {
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += rh + gap;

        DrawHairlineRow("##dlss_info", "DLSS", settings.dlssAvailable ? "Available" : "Native", ry, rh, false,
                        "Hardware upscaling availability reported by the renderer.");
        ry += rh + gap;
    } else if (m_ActiveTab == SettingsTab::Performance) {
        char fpsRow[64];
        float ms = fps > 0.1f ? 1000.0f / fps : 0.0f;
        std::snprintf(fpsRow, sizeof(fpsRow), "%.0f fps  ·  %.1f ms  ·  avg %.0f", fps, ms, m_AvgFps);
        DrawHairlineRow("##perf_kpi", "Frame Telemetry", fpsRow, ry, rh, false, "Rolling live frame rate and frame time.");
        ry += rh + gap;

        ImVec2 spMin = RowRect(ry, 96.0f * s);
        ImVec2 spMax(spMin.x + rowW, spMin.y + 96.0f * s);
        dl->AddRectFilled(spMin, spMax, WithAlpha(kColRowGlass, cAlpha), 2.0f * s);
        dl->AddRect(spMin, spMax, WithAlpha(kColHairline, cAlpha), 2.0f * s, 0, 1.0f);
        DrawSparkline(dl, ImVec2(spMin.x + 16.0f * s, spMin.y + 14.0f * s), ImVec2(spMax.x - 16.0f * s, spMax.y - 14.0f * s),
                      m_FpsHistory, m_FpsHistoryHead, m_FpsHistoryCount, kFpsHistorySize,
                      theme.accentHover, static_cast<float>(settings.fpsLimit), cAlpha, s);
        ry += 96.0f * s + gap;

        if (DrawHairlineToggle("##tgl_vsync", "Vertical Sync", settings.enableVSync, ry, rh, 12,
                               "Locks presentation to display refresh rate.")) {
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += rh + gap;

        float capF = static_cast<float>(settings.fpsLimit);
        char capBuf[32];
        if (settings.fpsLimit <= 0) std::snprintf(capBuf, sizeof(capBuf), "Unlimited");
        else std::snprintf(capBuf, sizeof(capBuf), "%d fps", settings.fpsLimit);
        if (DrawHairlineSlider("##sl_fps", "FPS Limit", capF, 0.0f, 240.0f, capBuf, ry, 58.0f * s,
                             "Maximum target frame rate (0 = Unlimited).")) {
            settings.fpsLimit = static_cast<int>(std::lround(capF));
            settingsChanged = true;
            m_SettingsDirty = true;
        }
        ry += 58.0f * s + gap;
    } else if (m_ActiveTab == SettingsTab::Camera && cameraCfg) {
        char buf[48];
        if (DrawHairlineRow("##cam_shoulder", "Aiming Shoulder", cameraCfg->rightShoulder ? "Right (Q)" : "Left (Q)", ry, rh, false,
                           "Switches the over-the-shoulder aiming camera side (hotkey Q).")) {
            cameraCfg->rightShoulder = !cameraCfg->rightShoulder;
        }
        ry += rh + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->distance);
        DrawHairlineSlider("##cam_dist", "Camera Distance", cameraCfg->distance, 1.8f, 9.0f, buf, ry, 58.0f * s,
                           "Base follow distance behind the character.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->height);
        DrawHairlineSlider("##cam_height", "Camera Height", cameraCfg->height, 0.9f, 2.4f, buf, ry, 58.0f * s,
                           "Vertical pivot height above the character's feet.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->offsetX);
        DrawHairlineSlider("##cam_offx", "Camera Offset X", cameraCfg->offsetX, -1.5f, 1.5f, buf, ry, 58.0f * s,
                           "Horizontal hip-fire camera offset.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->offsetY);
        DrawHairlineSlider("##cam_offy", "Camera Offset Y", cameraCfg->offsetY, -0.8f, 1.2f, buf, ry, 58.0f * s,
                           "Vertical hip-fire camera offset.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->offsetZ);
        DrawHairlineSlider("##cam_offz", "Camera Offset Z", cameraCfg->offsetZ, -1.5f, 2.5f, buf, ry, 58.0f * s,
                           "Forward/back hip-fire camera offset.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->aimOffsetX);
        DrawHairlineSlider("##cam_aimx", "Aiming Offset X", cameraCfg->aimOffsetX, 0.1f, 1.5f, buf, ry, 58.0f * s,
                           "Side offset when aiming over the shoulder (shifts character left/right).");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->aimOffsetY);
        DrawHairlineSlider("##cam_aimy", "Aiming Offset Y", cameraCfg->aimOffsetY, -0.5f, 0.8f, buf, ry, 58.0f * s,
                           "Vertical pivot adjustment while aiming.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2f m", cameraCfg->aimOffsetZ);
        DrawHairlineSlider("##cam_aimz", "Aiming Distance (Z)", cameraCfg->aimOffsetZ, 0.9f, 3.8f, buf, ry, 58.0f * s,
                           "Over-the-shoulder distance while holding Right Mouse Button.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.0f deg", cameraCfg->normalFov);
        DrawHairlineSlider("##cam_nfov", "Normal FOV", cameraCfg->normalFov, 45.0f, 90.0f, buf, ry, 58.0f * s,
                           "Field of view during normal exploration.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.0f deg", cameraCfg->aimFov);
        DrawHairlineSlider("##cam_afov", "Aiming FOV", cameraCfg->aimFov, 22.0f, 65.0f, buf, ry, 58.0f * s,
                           "Zoomed field of view while aiming with RMB.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.1f", cameraCfg->transitionSpeed);
        DrawHairlineSlider("##cam_tspeed", "Transition Speed", cameraCfg->transitionSpeed, 3.0f, 24.0f, buf, ry, 58.0f * s,
                           "Smoothing speed for aim zoom and shoulder transitions.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2fx", cameraCfg->recoilStrength);
        DrawHairlineSlider("##cam_recoil", "Recoil Strength", cameraCfg->recoilStrength, 0.0f, 2.5f, buf, ry, 58.0f * s,
                           "Multiplier for vertical and horizontal weapon recoil.");
        ry += 58.0f * s + gap;

        std::snprintf(buf, sizeof(buf), "%.2fx", cameraCfg->shakeIntensity);
        DrawHairlineSlider("##cam_shake", "Camera Shake Intensity", cameraCfg->shakeIntensity, 0.0f, 2.5f, buf, ry, 58.0f * s,
                           "Multiplier for firing camera shake.");
        ry += 58.0f * s + gap;
    } else if (m_ActiveTab == SettingsTab::Camera) {
        DrawHairlineRow("##cam_na", "Camera Controls", "Unavailable", ry, rh, false, "Camera settings unavailable.");
        ry += rh + gap;
    } else {
        const char* curTheme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)].name;
        if (DrawHairlineRow("##ui_theme", "Accent Theme", curTheme, ry, rh, false,
                           "Click to cycle Blue, Cyan, Crimson, and Emerald accents.")) {
            m_AccentIndex = (m_AccentIndex + 1) % kThemeCount;
            ApplyImGuiStyle();
            m_SettingsDirty = true;
        }
        ry += rh + gap;

        char scBuf[32];
        if (m_UseAutoScale) std::snprintf(scBuf, sizeof(scBuf), "Auto (%.2fx)", s);
        else std::snprintf(scBuf, sizeof(scBuf), "%.2fx", m_UserUiScale);
        float scVal = m_UseAutoScale ? s : m_UserUiScale;
        if (DrawHairlineSlider("##sl_uiscale", "UI Scale", scVal, 0.78f, 1.32f, scBuf, ry, 58.0f * s,
                             "Adjusts UI sizing independently of viewport height.")) {
            m_UseAutoScale = false;
            m_UserUiScale = scVal;
            m_SettingsDirty = true;
        }
        ry += 58.0f * s + gap;

        if (DrawHairlineToggle("##tgl_hud", "Compact HUD", m_CompactHud, ry, rh, 14, "Reduces in-game HUD pill size.")) m_SettingsDirty = true;
        ry += rh + gap;

        if (DrawHairlineToggle("##tgl_graph", "HUD FPS Graph", m_ShowFpsGraph, ry, rh, 16, "Shows rolling FPS line in HUD.")) m_SettingsDirty = true;
        ry += rh + gap;

        if (DrawHairlineToggle("##tgl_keys", "Keybind Hints", m_ShowKeyHints, ry, rh, 18, "Shows bottom keycap bar during play.")) m_SettingsDirty = true;
        ry += rh + gap;

        if (DrawHairlineToggle("##tgl_motion", "Reduced Motion", m_ReducedMotion, ry, rh, 20, "Disables transition slides.")) m_SettingsDirty = true;
        ry += rh + gap;
    }

    dl->PopClipRect();

    float contentTotalH = ry;
    float maxScroll = std::max(0.0f, contentTotalH - listH);
    m_SettingsScrollY = std::clamp(m_SettingsScrollY, 0.0f, maxScroll);

    ImGui::EndChild();
    ImGui::PopStyleColor();

    float sbX = leftPad + contentW + 10.0f * s;
    dl->AddLine(ImVec2(sbX, listTop), ImVec2(sbX, listBot), WithAlpha(kColHairline, alpha * 0.55f), 2.0f * s);
    if (maxScroll > 1.0f) {
        float thumbH = std::max(28.0f * s, listH * (listH / contentTotalH));
        float thumbY = listTop + (m_SettingsScrollY / maxScroll) * (listH - thumbH);
        dl->AddRectFilled(ImVec2(sbX - 2.0f * s, thumbY), ImVec2(sbX + 2.0f * s, thumbY + thumbH),
                          WithAlpha(kColTextSecondary, alpha), 2.0f * s);
    }

    dl->AddLine(ImVec2(leftPad, listBot + 10.0f * s), ImVec2(rightEdge, listBot + 10.0f * s), WithAlpha(kColHairline, alpha), 1.0f);
    const char* hint = m_HoveredHint.empty() ? "Changes apply live." : m_HoveredHint.c_str();
    DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.82f * s, leftPad, listBot + 42.0f * s, WithAlpha(kColTextMuted, alpha), hint);

    auto DrawFootBtn = [&](const char* id, const char* label, float x, float w, bool primary, bool danger) -> bool {
        ImVec2 bMin(x, listBot + 22.0f * s);
        ImVec2 bMax(x + w, listBot + 58.0f * s);
        ImGui::SetCursorScreenPos(bMin);
        bool clicked = ImGui::InvisibleButton(id, ImVec2(w, 36.0f * s));
        bool hovered = ImGui::IsItemHovered();
        ImU32 bg = primary ? theme.accent : (danger ? (hovered ? kColDangerBg : kColRowGlass) : (hovered ? kColRowHover : kColRowGlass));
        dl->AddRectFilled(bMin, bMax, WithAlpha(bg, alpha), 4.0f * s);
        dl->AddRect(bMin, bMax, WithAlpha(primary ? theme.accentLine : (danger ? kColDanger : kColHairline), alpha), 4.0f * s, 0, 1.0f);
        DrawTextCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.86f * s, bMin, bMax, WithAlpha(kColTextPrimary, alpha), label);
        return clicked;
    };

    float cursorR = rightEdge;
    if (DrawFootBtn("##btn_back", "Back", cursorR - 112.0f * s, 112.0f * s, true, false)) {
        if (m_SettingsDirty) PersistNow("Settings saved");
        state = returnState;
    }
    cursorR -= 122.0f * s;

    if (m_SettingsDirty && DrawFootBtn("##btn_revert", "Revert", cursorR - 96.0f * s, 96.0f * s, false, true)) {
        RestoreSnapshot(settings, settingsChanged);
    }
    if (m_SettingsDirty) cursorR -= 106.0f * s;

    const char* resetLbl = (m_ActiveTab == SettingsTab::Interface) ? "Reset UI"
                         : (m_ActiveTab == SettingsTab::Camera) ? "Reset Cam" : "Reset High";
    if (DrawFootBtn("##btn_reset", resetLbl, cursorR - 112.0f * s, 112.0f * s, false, false)) {
        if (m_ActiveTab == SettingsTab::Interface) {
            m_AccentIndex = 0; m_UseAutoScale = true; m_UserUiScale = 1.0f;
            m_CompactHud = false; m_ShowFpsGraph = true; m_ShowKeyHints = true; m_ReducedMotion = false;
            ApplyImGuiStyle();
            PersistNow("Interface reset");
        } else if (m_ActiveTab == SettingsTab::Camera && cameraCfg) {
            *cameraCfg = CameraSettings{};
            ShowToast("Camera settings reset");
        } else {
            settings.ApplyPreset(GraphicsPreset::High);
            settingsChanged = true;
            PersistNow("Graphics reset to High");
        }
    }
}

void UI::DrawHUD(float fps, const char* animName, const char* camModeName, float s,
                 const ShooterHudState* shooter) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    const float pad = 16.0f * s;
    const char* camLbl = (camModeName && *camModeName) ? camModeName : "3P";
    std::string animLbl = FormatAnimLabel(animName);

    // Floating world health bars above alive test NPCs
    if (shooter && !shooter->npcMarkers.empty()) {
        for (const auto& m : shooter->npcMarkers) {
            if (m.distance > 90.0f) continue;
            glm::vec4 clip = shooter->viewProj * glm::vec4(m.worldPos, 1.0f);
            if (clip.w <= 0.1f) continue;
            glm::vec3 ndc = glm::vec3(clip) / clip.w;
            if (ndc.x < -1.05f || ndc.x > 1.05f || ndc.y < -1.05f || ndc.y > 1.05f || ndc.z < -1.0f || ndc.z > 1.0f) continue;

            float sx = vp->Pos.x + (ndc.x * 0.5f + 0.5f) * vp->Size.x;
            float sy = vp->Pos.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * vp->Size.y;
            float bw = glm::clamp(74.0f * (16.0f / std::max(6.0f, m.distance)), 34.0f, 74.0f) * s;
            float bh = 6.0f * s;
            ImVec2 bMin(sx - bw * 0.5f, sy - bh * 0.5f);
            ImVec2 bMax(sx + bw * 0.5f, sy + bh * 0.5f);
            dl->AddRectFilled(ImVec2(bMin.x - 1.0f, bMin.y - 1.0f), ImVec2(bMax.x + 1.0f, bMax.y + 1.0f),
                              IM_COL32(8, 10, 14, 190), 2.0f * s);
            ImU32 hpCol = m.hitFlash ? IM_COL32(255, 255, 255, 255)
                        : (m.hpRatio > 0.5f ? IM_COL32(74, 222, 128, 240)
                        : (m.hpRatio > 0.25f ? IM_COL32(251, 191, 36, 240) : IM_COL32(248, 113, 113, 245)));
            if (m.hpRatio > 0.0f) {
                dl->AddRectFilled(bMin, ImVec2(bMin.x + bw * m.hpRatio, bMax.y), hpCol, 2.0f * s);
            }
        }
    }

    {
        char fpsBuf[24];
        std::snprintf(fpsBuf, sizeof(fpsBuf), "%.0f", fps);
        bool showGraph = m_ShowFpsGraph && !m_CompactHud;
        float w = showGraph ? 176.0f * s : (m_CompactHud ? 84.0f * s : 108.0f * s);
        float h = m_CompactHud ? 32.0f * s : 38.0f * s;
        ImVec2 pMin(vp->Pos.x + pad, vp->Pos.y + pad);
        ImVec2 pMax(pMin.x + w, pMin.y + h);

        dl->AddRectFilled(pMin, pMax, WithAlpha(kColCardGlass, 0.72f), 4.0f * s);
        dl->AddRect(pMin, pMax, WithAlpha(kColHairline, 0.85f), 4.0f * s, 0, 1.0f);

        float midY = (pMin.y + pMax.y) * 0.5f;
        dl->AddCircleFilled(ImVec2(pMin.x + 12.0f * s, midY), 3.2f * s, FpsColor(fps));
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.92f * s, pMin.x + 22.0f * s, midY, kColTextPrimary, fpsBuf);
        DrawTextVCentered(dl, m_FontMono, m_BaseMonoPx * 0.72f * s, pMin.x + 52.0f * s, midY + 1.0f * s, kColTextMuted, "fps");

        if (showGraph) {
            DrawSparkline(dl, ImVec2(pMin.x + 84.0f * s, pMin.y + 8.0f * s), ImVec2(pMax.x - 10.0f * s, pMax.y - 8.0f * s),
                          m_FpsHistory, m_FpsHistoryHead, m_FpsHistoryCount, kFpsHistorySize,
                          FpsColor(fps), 0.0f, 0.9f, s * 0.85f);
        }
    }

    {
        std::string txt = animLbl + "  ·  " + camLbl;
        ImVec2 sz = MeasureText(m_FontSemiBold, m_BaseBodyPx * 0.84f * s, txt.c_str());
        float h = m_CompactHud ? 32.0f * s : 36.0f * s;
        float w = sz.x + 32.0f * s;
        ImVec2 pMax(vp->Pos.x + vp->Size.x - pad, vp->Pos.y + pad + h);
        ImVec2 pMin(pMax.x - w, vp->Pos.y + pad);

        dl->AddRectFilled(pMin, pMax, WithAlpha(kColCardGlass, 0.72f), 4.0f * s);
        dl->AddRect(pMin, pMax, WithAlpha(kColHairline, 0.85f), 4.0f * s, 0, 1.0f);
        float midY = (pMin.y + pMax.y) * 0.5f;
        dl->AddRectFilled(ImVec2(pMin.x + 8.0f * s, midY - 6.0f * s), ImVec2(pMin.x + 11.0f * s, midY + 6.0f * s), theme.accentHover, 1.0f);
        DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.84f * s, pMin.x + 18.0f * s, midY, kColTextPrimary, txt.c_str());
    }

    // Weapon HUD card (bottom-right)
    if (shooter) {
        const float w = 210.0f * s;
        const float h = shooter->weaponEquipped ? 68.0f * s : 44.0f * s;
        ImVec2 pMax(vp->Pos.x + vp->Size.x - pad, vp->Pos.y + vp->Size.y - pad);
        ImVec2 pMin(pMax.x - w, pMax.y - h);
        dl->AddRectFilled(pMin, pMax, WithAlpha(kColCardGlass, 0.78f), 5.0f * s);
        dl->AddRect(pMin, pMax, WithAlpha(shooter->weaponEquipped ? theme.accentLine : kColHairline, 0.75f), 5.0f * s, 0, 1.0f);

        if (shooter->weaponEquipped) {
            char modeBuf[32];
            std::snprintf(modeBuf, sizeof(modeBuf), "%s  ·  %s",
                          shooter->weaponName, shooter->automatic ? "AUTO" : "SEMI");
            DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.80f * s, pMin.x + 14.0f * s, pMin.y + 18.0f * s,
                              kColTextSecondary, modeBuf);

            char killBuf[24];
            std::snprintf(killBuf, sizeof(killBuf), "K %d", shooter->kills);
            DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.82f * s, pMax.x - 14.0f * s, pMin.y + 18.0f * s,
                          theme.accentLine, killBuf);

            if (shooter->reloading) {
                DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.90f * s, pMin.x + 14.0f * s, pMax.y - 24.0f * s,
                                  kColWarn, "RELOADING...");
                ImVec2 barMin(pMin.x + 14.0f * s, pMax.y - 10.0f * s);
                ImVec2 barMax(pMax.x - 14.0f * s, pMax.y - 6.0f * s);
                dl->AddRectFilled(barMin, barMax, kColTrack, 2.0f * s);
                dl->AddRectFilled(barMin, ImVec2(barMin.x + (barMax.x - barMin.x) * glm::clamp(shooter->reloadProgress, 0.0f, 1.0f), barMax.y),
                                  kColWarn, 2.0f * s);
            } else {
                char ammoBuf[32];
                std::snprintf(ammoBuf, sizeof(ammoBuf), "%d / %d", shooter->ammo, shooter->magSize);
                ImU32 ammoCol = shooter->ammo <= 6 ? kColDanger : kColTextPrimary;
                DrawTextVCentered(dl, m_FontTitle, m_BaseTitlePx * 0.44f * s, pMin.x + 14.0f * s, pMax.y - 22.0f * s,
                                  ammoCol, ammoBuf);
                const char* shLbl = (shooter->cameraCfg && !shooter->cameraCfg->rightShoulder) ? "L-SH" : "R-SH";
                DrawTextRight(dl, m_FontMono, m_BaseMonoPx * 0.78f * s, pMax.x - 14.0f * s, pMax.y - 22.0f * s,
                              shooter->aiming ? kColGood : kColTextMuted, shooter->aiming ? "AIM" : shLbl);
            }
        } else {
            DrawTextVCentered(dl, m_FontBody, m_BaseBodyPx * 0.84f * s, pMin.x + 14.0f * s, (pMin.y + pMax.y) * 0.5f,
                              kColTextMuted, "Press [1] Equip AK-74");
        }
    }

    if (m_ShowKeyHints) {
        const float barH = 32.0f * s;
        const bool gunOn = (shooter && shooter->weaponEquipped);
        const float barW = (gunOn ? 630.0f : 362.0f) * s;
        ImVec2 bMin(vp->Pos.x + (vp->Size.x - barW) * 0.5f, vp->Pos.y + vp->Size.y - pad - barH);
        ImVec2 bMax(bMin.x + barW, bMin.y + barH);

        dl->AddRectFilled(bMin, bMax, WithAlpha(kColCardGlass, 0.62f), 4.0f * s);
        dl->AddRect(bMin, bMax, WithAlpha(kColHairline, 0.7f), 4.0f * s, 0, 1.0f);

        float kx = bMin.x + 12.0f * s;
        float ky = (bMin.y + bMax.y) * 0.5f;
        DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "1", "AK-74", 0.9f, s);
        if (gunOn) {
            DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "RMB", "Aim", 0.9f, s);
            DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "LMB", "Fire", 0.9f, s);
            DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "Q", "Side", 0.9f, s);
            DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "R", "Reload", 0.9f, s);
            DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "B", "Mode", 0.9f, s);
        }
        DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "V", "Cam", 0.9f, s);
        DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "F8", "Dev", 0.9f, s);
        DrawKeycap(dl, m_FontMono, m_BaseMonoPx * 0.86f * s, kx, ky, "ESC", "Pause", 0.9f, s);
    }

    // Center Crosshair & Hit Marker
    ImVec2 c(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f);
    if (shooter && shooter->weaponEquipped) {
        float moveSpread = glm::clamp(shooter->moveSpeed / 6.5f, 0.0f, 1.0f) * 8.0f;
        float aimTight   = shooter->aimBlend;
        float gap = glm::mix(11.0f + moveSpread, 5.0f, aimTight) * s;
        float len = glm::mix(7.5f, 6.0f, aimTight) * s;
        ImU32 chOutline = IM_COL32(0, 0, 0, 165);
        ImU32 chCol     = shooter->aiming ? IM_COL32(255, 255, 255, 245) : IM_COL32(235, 240, 248, 220);

        auto crossLine = [&](ImVec2 a, ImVec2 b) {
            dl->AddLine(a, b, chOutline, 3.0f * s);
            dl->AddLine(a, b, chCol, 1.5f * s);
        };
        crossLine(ImVec2(c.x - gap - len, c.y), ImVec2(c.x - gap, c.y));
        crossLine(ImVec2(c.x + gap, c.y), ImVec2(c.x + gap + len, c.y));
        crossLine(ImVec2(c.x, c.y - gap - len), ImVec2(c.x, c.y - gap));
        crossLine(ImVec2(c.x, c.y + gap), ImVec2(c.x, c.y + gap + len));
        dl->AddCircleFilled(c, 1.8f * s, chCol);

        // Hit marker X on NPC hit / headshot / kill
        if (shooter->hitMarkerTimer > 0.0f) {
            float ha = glm::clamp(shooter->hitMarkerTimer / 0.16f, 0.0f, 1.0f);
            ImU32 hmCol = shooter->hitMarkerHeadshot
                ? WithAlpha(IM_COL32(255, 65, 65, 255), ha)
                : WithAlpha(IM_COL32(255, 255, 255, 255), ha);
            float i0 = 4.0f * s;
            float i1 = 12.0f * s;
            dl->AddLine(ImVec2(c.x - i1, c.y - i1), ImVec2(c.x - i0, c.y - i0), hmCol, 2.2f * s);
            dl->AddLine(ImVec2(c.x + i1, c.y - i1), ImVec2(c.x + i0, c.y - i0), hmCol, 2.2f * s);
            dl->AddLine(ImVec2(c.x - i1, c.y + i1), ImVec2(c.x - i0, c.y + i0), hmCol, 2.2f * s);
            dl->AddLine(ImVec2(c.x + i1, c.y + i1), ImVec2(c.x + i0, c.y + i0), hmCol, 2.2f * s);
        }
    } else if (std::strcmp(camLbl, "1P") == 0) {
        dl->AddCircleFilled(c, 3.0f * s, WithAlpha(kColBackdrop, 0.45f));
        dl->AddCircleFilled(c, 1.8f * s, WithAlpha(kColTextPrimary, 0.85f));
    }
}

void UI::DrawToast(float s) {
    if (m_ToastTimer <= 0.0f || m_ToastText.empty()) return;

    float tNorm   = m_ToastTimer / m_ToastDuration;
    float fadeIn  = std::min(1.0f, (m_ToastDuration - m_ToastTimer) * 8.0f);
    float fadeOut = std::min(1.0f, tNorm * 4.5f);
    float alpha   = std::min(fadeIn, fadeOut);
    float lift    = (1.0f - fadeIn) * 10.0f * s;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ThemePalette& theme = kThemes[std::clamp(m_AccentIndex, 0, kThemeCount - 1)];

    ImVec2 sz = MeasureText(m_FontSemiBold, m_BaseBodyPx * 0.86f * s, m_ToastText.c_str());
    float w = sz.x + 36.0f * s;
    float h = 36.0f * s;
    ImVec2 pMax(vp->Pos.x + vp->Size.x - 24.0f * s, vp->Pos.y + vp->Size.y - 24.0f * s + lift);
    ImVec2 pMin(pMax.x - w, pMax.y - h);

    dl->AddRectFilled(pMin, pMax, WithAlpha(kColCardGlass, 0.96f * alpha), 4.0f * s);
    dl->AddRect(pMin, pMax, WithAlpha(theme.accentLine, 0.55f * alpha), 4.0f * s, 0, 1.0f);
    DrawTextVCentered(dl, m_FontSemiBold, m_BaseBodyPx * 0.86f * s, pMin.x + 16.0f * s, (pMin.y + pMax.y) * 0.5f,
                      WithAlpha(kColTextPrimary, alpha), m_ToastText.c_str());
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