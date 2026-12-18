// src/UI.cpp
#include "UI.h"
#include "Game.h"
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"

bool UI::Init(GLFWwindow* window) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.FrameRounding = 5.0f;

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 460");
    return true;
}

void UI::BeginFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void UI::Draw(GameState& state, GameState returnState, Settings& settings,
              bool& quitRequested, bool& settingsChanged,
              float fps, const char* animName, const char* camModeName) {
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();

    if (state == GameState::Playing) {
        
        ImGui::SetNextWindowPos(ImVec2(14, 14), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.35f);
        ImGui::Begin("HUD", nullptr,
                     ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::Text("FPS: %.0f  |  State: %s  |  Cam: %s  |  V: Cam  |  F8: Dev Mode  |  ESC: Pause",
            fps, animName, camModeName);
        ImGui::End();
        return;
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_Always);

    if (state == GameState::MainMenu) {
        ImGui::Begin("Remy 3D", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize);
        if (ImGui::Button("PLAY", ImVec2(-1, 38))) state = GameState::Playing;
        if (ImGui::Button("SETTINGS", ImVec2(-1, 38))) state = GameState::SettingsMenu;
        if (ImGui::Button("QUIT", ImVec2(-1, 38))) quitRequested = true;
        ImGui::End();
    } else if (state == GameState::Paused) {
        ImGui::Begin("Paused", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize);
        if (ImGui::Button("RESUME", ImVec2(-1, 38))) state = GameState::Playing;
        if (ImGui::Button("SETTINGS", ImVec2(-1, 38))) state = GameState::SettingsMenu;
        if (ImGui::Button("MAIN MENU", ImVec2(-1, 38))) state = GameState::MainMenu;
        if (ImGui::Button("QUIT GAME", ImVec2(-1, 38))) quitRequested = true;
        ImGui::End();
    } else if (state == GameState::SettingsMenu) {
        ImGui::Begin("Graphics Settings", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize);

        const char* presets[] = { "Low", "Medium", "High", "Ultra", "Cinematic", "Custom", "Auto" };
        int pIdx = static_cast<int>(settings.preset);
        if (ImGui::Combo("Preset", &pIdx, presets, IM_ARRAYSIZE(presets))) {
            settings.ApplyPreset(static_cast<GraphicsPreset>(pIdx));
            settingsChanged = true;
        }

        if (ImGui::SliderFloat("Render Scale", &settings.renderScale, 0.5f, 2.0f, "%.2fx")) {
            settings.preset = GraphicsPreset::Custom;
            settingsChanged = true;
        }
        const int shadowOptions[] = { 1024, 2048, 4096 };
        const char* shadowLabels[] = { "1024", "2048", "4096" };
        int sIdx = settings.shadowResolution == 1024 ? 0 : (settings.shadowResolution == 4096 ? 2 : 1);
        if (ImGui::Combo("Shadow Res", &sIdx, shadowLabels, 3)) {
            settings.shadowResolution = shadowOptions[sIdx];
            settings.preset = GraphicsPreset::Custom;
            settingsChanged = true;
        }

        settingsChanged |= ImGui::Checkbox("Bloom", &settings.enableBloom);
        settingsChanged |= ImGui::Checkbox("V-Sync", &settings.enableVSync);
        ImGui::SliderFloat("Fog Density", &settings.fogDensity, 0.0f, 0.03f, "%.4f");
        ImGui::SliderInt("FPS Limit (0=Off)", &settings.fpsLimit, 0, 240);
        ImGui::TextDisabled("DLSS Available: %s", settings.dlssAvailable ? "Yes" : "No (Using Native/Scale)");

        ImGui::Spacing();
        if (ImGui::Button("BACK", ImVec2(-1, 36))) state = returnState;
        ImGui::End();
    }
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