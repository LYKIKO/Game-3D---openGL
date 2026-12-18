// src/UI.h
#pragma once
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <string>
#include "Settings.h"

struct ImFont;
enum class GameState; // Forward declared from Game.h

class UI {
public:
    bool Init(GLFWwindow* window);
    void BeginFrame();
    void Draw(GameState& state, GameState returnState, Settings& settings,
              bool& quitRequested, bool& settingsChanged,
              float fps, const char* animName, const char* camModeName);
    void EndFrame();
    void Shutdown();

private:
    static constexpr int kFpsHistorySize = 96;
    static constexpr int kMaxAnimSlots   = 48;

    enum class SettingsTab {
        Graphics = 0,
        Performance = 1,
        Interface = 2
    };

    struct GraphicsSnapshot {
        int presetIndex      = 2;
        float renderScale    = 1.0f;
        int shadowResolution = 2048;
        bool enableBloom     = true;
        bool enableVSync     = true;
        float fogDensity     = 0.005f;
        int fpsLimit         = 0;
    };

    // Typography (loaded safely with fallback to ImGui default)
    ImFont* m_FontBody     = nullptr;
    ImFont* m_FontSemiBold = nullptr;
    ImFont* m_FontTitle    = nullptr;
    ImFont* m_FontMono     = nullptr;
    float m_BaseBodyPx     = 17.0f;
    float m_BaseSemiPx     = 18.0f;
    float m_BaseTitlePx    = 54.0f;
    float m_BaseMonoPx     = 14.0f;

    // State transition & motion tracking
    GameState m_LastState{};
    bool m_HasPrevState       = false;
    bool m_JustEnteredState   = true;
    float m_Clock             = 0.0f;
    float m_ScreenAnim        = 0.0f;
    float m_TabAnim           = 1.0f;
    float m_HoverAnims[kMaxAnimSlots] = {};

    // Menu navigation
    int m_MenuIndex           = 0;
    bool m_KeyboardNavActive  = false;
    float m_LastMouseX        = -1.0f;
    float m_LastMouseY        = -1.0f;

    // Settings panel state
    SettingsTab m_ActiveTab   = SettingsTab::Graphics;
    float m_SettingsScrollY   = 0.0f;
    GraphicsSnapshot m_Snapshot{};
    bool m_SettingsDirty      = false;
    std::string m_HoveredHint;

    // Dynamic UI preferences (self-contained so Settings.h needs no changes)
    int m_AccentIndex         = 0;     // 0=Blue, 1=Cyan, 2=Crimson, 3=Emerald
    bool m_UseAutoScale       = true;
    float m_UserUiScale       = 1.0f;
    bool m_CompactHud         = false;
    bool m_ShowFpsGraph       = true;
    bool m_ShowKeyHints       = true;
    bool m_ReducedMotion      = false;

    // Live FPS telemetry ring buffer
    float m_FpsHistory[kFpsHistorySize] = {};
    int m_FpsHistoryHead      = 0;
    int m_FpsHistoryCount     = 0;
    float m_FpsSampleAccum    = 0.0f;
    float m_AvgFps            = 0.0f;

    // Toast notification banner
    std::string m_ToastText;
    float m_ToastTimer        = 0.0f;
    float m_ToastDuration     = 2.2f;

    void LoadFonts();
    void ApplyImGuiStyle();
    void UpdateTelemetry(float fps, float dt);
    void ShowToast(const char* message, float duration = 2.2f);
    void CaptureSnapshot(const Settings& settings);
    void RestoreSnapshot(Settings& settings, bool& settingsChanged);
    float AnimateSlot(int slot, bool targetActive, float dt, float speed = 13.0f);
    float ComputeScale(float viewportHeight) const;

    void DrawMainMenu(GameState& state, bool& quitRequested,
                      float fps, const char* animName, float s, float dt);
    void DrawPausedMenu(GameState& state, bool& quitRequested,
                        float fps, const char* animName, const char* camModeName,
                        float s, float dt);
    void DrawSettingsMenu(GameState& state, GameState returnState, Settings& settings,
                          bool& settingsChanged, float fps, float s, float dt);
    void DrawHUD(float fps, const char* animName, const char* camModeName, float s);
    void DrawToast(float s);
};