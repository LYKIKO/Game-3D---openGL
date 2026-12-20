// src/Game.h
#pragma once
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <string>
#include "Settings.h"
#include "Character.h"
#include "Camera.h"
#include "World.h"
#include "Renderer.h"
#include "DeveloperMode.h"
#include "SaveSystem.h"
#include "UI.h"
#include "Weapon.h"
#include "NPC.h"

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
    Weapon m_Weapon;
    NPCManager m_NPCs;
    glm::mat4 m_WeaponWorldMat = glm::mat4(1.0f);
    glm::vec3 m_AimWorldPoint = glm::vec3(0.0f, 1.4f, -50.0f);
    unsigned int m_RecoilRng = 424242u;
    float m_FireAnimTimer = 0.0f;

    struct MoveChannel {
        const char* alias = "";
        std::string loadedClip;
        float volume = 0.0f;
        int lastMciVol = -1;
        bool playing = false;
    };
    MoveChannel m_MoveChannels[2] = { { "move_a", {}, 0.0f, -1, false }, { "move_b", {}, 0.0f, -1, false } };
    int m_ActiveMoveChannel = 0;
    float m_MoveFadeOutRate = 4.0f;

    double m_LastMouseX = 0.0;
    double m_LastMouseY = 0.0;
    int m_SkipMouseFrames = 2;
    bool m_FirstMouse = true;
    bool m_EscWasPressed = false;
    bool m_VWasPressed = false;
    bool m_F8WasPressed = false;
    bool m_Key1WasPressed = false;
    bool m_QWasPressed = false;
    bool m_RWasPressed = false;
    bool m_BWasPressed = false;
    bool m_LmbWasPressed = false;
    bool m_CursorLocked = false;
    bool m_QuitRequested = false;
    bool m_SettingsChanged = false;
    float m_TerrainSaveTimer = 0.0f;
    bool m_F9WasPressed = false;
    bool m_Noclip = false;

    void UpdateCursorMode();
    void ProcessInput(float dt);
    void UpdatePhysics(float dt);
    void UpdateMovementSound(float dt, bool shouldPlay, bool isRunning, bool fastFade);
    void StopMovementSound(bool closeDevices = false);
    void PlayJumpSound();
    bool RaycastScene(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                      float& outT, glm::vec3& outHit, glm::vec3& outNormal,
                      int& outNpcIdx, bool& outHeadshot) const;
    void FireWeapon();
    float RandSigned();
};