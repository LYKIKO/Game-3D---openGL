// src/Game.h
#pragma once
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "Settings.h"
#include "Character.h"
#include "Camera.h"
#include "World.h"
#include "Renderer.h"
#include "DeveloperMode.h"
#include "SaveSystem.h"
#include "UI.h"

enum class GameState { MainMenu, Playing, Paused, SettingsMenu };

class Game {
public:
    Game(GLFWwindow* win, Settings& s);
    bool Initialize();
    void Run();
    void Shutdown();

private:
    GLFWwindow* m_Window;
    Settings& m_Settings;
    GameState m_State = GameState::MainMenu;
    GameState m_PrevState = GameState::MainMenu;

    Character m_Remy;
    Camera m_Camera;
    World m_World;
    Renderer m_Renderer;
    DeveloperMode m_DevMode;
    SaveSystem m_SaveSystem;
    UI m_UI;

    double m_LastMouseX = 0.0;
    double m_LastMouseY = 0.0;
    int m_SkipMouseFrames = 2;
    bool m_FirstMouse = true;
    bool m_EscWasPressed = false;
    bool m_VWasPressed = false;
    bool m_F8WasPressed = false;
    bool m_CursorLocked = false;
    bool m_QuitRequested = false;
    bool m_SettingsChanged = false;

    void UpdateCursorMode();
    void ProcessInput(float dt);
    void UpdatePhysics(float dt);
};