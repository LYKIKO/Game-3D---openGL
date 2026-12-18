// src/UI.h
#pragma once
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "Settings.h"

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
};