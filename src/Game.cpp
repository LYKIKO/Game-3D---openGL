// src/Game.cpp
#include "Game.h"
#include "imgui.h"
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <cmath>
#include <algorithm>

static float ShortestAngleDeg(float from, float to) {
    float diff = std::fmod(to - from, 360.0f);
    if (diff > 180.0f) diff -= 360.0f;
    if (diff < -180.0f) diff += 360.0f;
    return diff;
}

Game::Game(GLFWwindow* win, Settings& s) : m_Window(win), m_Settings(s) {}

bool Game::Initialize() {
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_MULTISAMPLE);
    glfwSwapInterval(m_Settings.enableVSync ? 1 : 0);
    glfwSetInputMode(m_Window, GLFW_STICKY_KEYS, GLFW_FALSE);

    m_Settings.AutoDetectGPU();
    m_World.Init(500.0f);

    if (!m_Remy.LoadModel("model/Remy.fbx")) {
        std::cerr << "[WARN] Continuing without Remy mesh. Ensure model/Remy.fbx is present.\n";
    } else {
        m_Remy.LoadAnimations();
    }

    m_Remy.yaw = 180.0f;
    m_Camera.yaw = 180.0f;
    m_Camera.SnapTo(m_Remy.position, m_Remy.characterHeight);

    if (!m_Renderer.Init(m_Settings)) {
        std::cerr << "[FATAL] Renderer failed to initialize.\n";
        return false;
    }

    if (!m_UI.Init(m_Window)) {
        std::cerr << "[FATAL] UI failed to initialize.\n";
        return false;
    }

    // Load all model/obj/*.obj + model/obj/Texture/*.png,.jpg and saved scene
    m_DevMode.Init(m_Settings);

    // Load encrypted world objects & character position from data/
    m_SaveSystem.LoadAll(m_DevMode, m_Remy, m_Camera);

    // Auto-save every 1 minute (60 seconds)
    m_SaveSystem.autoSaveEnabled = true;
    m_SaveSystem.SetAutoSaveInterval(60.0f);

    UpdateCursorMode();
    return true;
}

void Game::UpdateCursorMode() {
    bool focused = (glfwGetWindowAttrib(m_Window, GLFW_FOCUSED) == GLFW_TRUE);
    bool shouldLock = (m_State == GameState::Playing) && !m_DevMode.active && focused;
    if (shouldLock == m_CursorLocked) return;

    m_CursorLocked = shouldLock;
    if (shouldLock) {
        glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(m_Window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
        }
    } else {
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(m_Window, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        }
        glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
    m_FirstMouse = true;
    m_SkipMouseFrames = 2;
}

void Game::ProcessInput(float dt) {
    // Press F8 during gameplay to toggle Developer Mode
    bool f8Down = (glfwGetKey(m_Window, GLFW_KEY_F8) == GLFW_PRESS);
    if (f8Down && !m_F8WasPressed && m_State == GameState::Playing) {
        m_DevMode.Toggle(m_Camera, m_Remy);
        UpdateCursorMode();
    }
    m_F8WasPressed = f8Down;

    bool esc = (glfwGetKey(m_Window, GLFW_KEY_ESCAPE) == GLFW_PRESS);
    if (esc && !m_EscWasPressed) {
        if (m_DevMode.active) {
            m_DevMode.Toggle(m_Camera, m_Remy);
            m_EscWasPressed = true;
            UpdateCursorMode();
            return;
        } else if (m_State == GameState::Playing) {
            m_State = GameState::Paused;
            m_Remy.velocity.x = 0.0f;
            m_Remy.velocity.z = 0.0f;
            if (m_Remy.isGrounded) {
                m_Remy.SetState(m_Remy.inWater ? AnimState::SwimIdle : AnimState::Idle);
            }
            m_EscWasPressed = true;
            UpdateCursorMode();
            return;
        } else if (m_State == GameState::Paused) {
            m_State = GameState::Playing;
            m_EscWasPressed = true;
            UpdateCursorMode();
            return;
        }
    }
    m_EscWasPressed = esc;

    if (m_DevMode.active) {
        UpdateCursorMode();
        m_Remy.velocity.x = 0.0f;
        m_Remy.velocity.z = 0.0f;
        if (m_Remy.isGrounded) {
            m_Remy.SetState(m_Remy.inWater ? AnimState::SwimIdle : AnimState::Idle);
        }
        return;
    }

    bool vDown = (glfwGetKey(m_Window, GLFW_KEY_V) == GLFW_PRESS);
    if (vDown && !m_VWasPressed && m_State == GameState::Playing) {
        m_Camera.CycleMode();
    }
    m_VWasPressed = vDown;

    UpdateCursorMode();
    if (m_State != GameState::Playing || !m_CursorLocked) {
        m_Remy.velocity.x = 0.0f;
        m_Remy.velocity.z = 0.0f;
        if (m_Remy.isGrounded) {
            m_Remy.SetState(m_Remy.inWater ? AnimState::SwimIdle : AnimState::Idle);
        }
        return;
    }

    double mx = 0.0, my = 0.0;
    glfwGetCursorPos(m_Window, &mx, &my);
    if (m_FirstMouse || m_SkipMouseFrames > 0) {
        m_LastMouseX = mx;
        m_LastMouseY = my;
        m_FirstMouse = false;
        if (m_SkipMouseFrames > 0) --m_SkipMouseFrames;
    } else {
        float dx = static_cast<float>(mx - m_LastMouseX);
        float dy = static_cast<float>(my - m_LastMouseY);
        m_LastMouseX = mx;
        m_LastMouseY = my;
        m_Camera.ProcessMouse(dx, dy);
    }

    glm::vec3 forward = m_Camera.GetForwardXZ();
    glm::vec3 right = m_Camera.GetRightXZ();
    glm::vec3 moveDir(0.0f);

    if (glfwGetKey(m_Window, GLFW_KEY_W) == GLFW_PRESS) moveDir += forward;
    if (glfwGetKey(m_Window, GLFW_KEY_S) == GLFW_PRESS) moveDir -= forward;
    if (glfwGetKey(m_Window, GLFW_KEY_A) == GLFW_PRESS) moveDir -= right;
    if (glfwGetKey(m_Window, GLFW_KEY_D) == GLFW_PRESS) moveDir += right;

    bool running = (glfwGetKey(m_Window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS);
    float targetSpeed = running ? 6.5f : 2.8f;

    if (m_Camera.IsFirstPerson()) {
        m_Remy.yaw = m_Camera.yaw;
    }

    if (glm::length(moveDir) > 0.01f) {
        moveDir = glm::normalize(moveDir);
        float accelAlpha = 1.0f - std::exp(-14.0f * dt);
        m_Remy.velocity.x = glm::mix(m_Remy.velocity.x, moveDir.x * targetSpeed, accelAlpha);
        m_Remy.velocity.z = glm::mix(m_Remy.velocity.z, moveDir.z * targetSpeed, accelAlpha);

        if (!m_Camera.IsFirstPerson()) {
            float targetYaw = glm::degrees(std::atan2(moveDir.x, moveDir.z));
            float deltaYaw = ShortestAngleDeg(m_Remy.yaw, targetYaw);
            m_Remy.yaw += deltaYaw * glm::clamp(dt * 12.0f, 0.0f, 1.0f);
            m_Remy.yaw = std::fmod(m_Remy.yaw, 360.0f);
            if (m_Remy.yaw < 0.0f) m_Remy.yaw += 360.0f;
        }

        if (m_Remy.isGrounded) {
            m_Remy.SetState(m_Remy.inWater ? AnimState::Swimming : (running ? AnimState::Run : AnimState::Walk));
        }
    } else {
        float stopAlpha = 1.0f - std::exp(-18.0f * dt);
        m_Remy.velocity.x = glm::mix(m_Remy.velocity.x, 0.0f, stopAlpha);
        m_Remy.velocity.z = glm::mix(m_Remy.velocity.z, 0.0f, stopAlpha);
        if (glm::length(glm::vec2(m_Remy.velocity.x, m_Remy.velocity.z)) < 0.05f) {
            m_Remy.velocity.x = 0.0f;
            m_Remy.velocity.z = 0.0f;
        }
        if (m_Remy.isGrounded) {
            m_Remy.SetState(m_Remy.inWater ? AnimState::SwimIdle : AnimState::Idle);
        }
    }

    if (glfwGetKey(m_Window, GLFW_KEY_SPACE) == GLFW_PRESS && m_Remy.isGrounded && !m_Remy.inWater) {
        m_Remy.velocity.y = 6.2f;
        m_Remy.isGrounded = false;
        m_Remy.SetState(AnimState::Jump);
    }
}

void Game::UpdatePhysics(float dt) {
    m_DevMode.RefreshColliders();

    const float radius = m_Remy.hitbox.radius;
    const float height = m_Remy.hitbox.height;

    // Gravity always applies; the ground plane / colliders cancel it again while standing.
    m_Remy.velocity.y = std::max(m_Remy.velocity.y - 16.0f * dt, -40.0f);

    // Sub-step so a fast move can never skip through a thin collider (each step < radius).
    const glm::vec3 frameMove = m_Remy.velocity * dt;
    const float maxStep = std::max(0.05f, radius * 0.4f);
    const int steps = glm::clamp(static_cast<int>(std::ceil(glm::length(frameMove) / maxStep)), 1, 24);
    const glm::vec3 stepMove = frameMove / static_cast<float>(steps);

    auto clampToGround = [&](bool& grounded) {
        if (m_Remy.position.y <= 0.0f) {
            m_Remy.position.y = 0.0f;
            if (m_Remy.velocity.y < 0.0f) m_Remy.velocity.y = 0.0f;
            grounded = true;
        }
    };

    bool grounded = false;
    for (int i = 0; i < steps; ++i) {
        m_Remy.position += stepMove;
        clampToGround(grounded);

        glm::vec3 base = m_Remy.GetHitboxBase();
        m_DevMode.ResolveCharacterCollision(base, m_Remy.velocity, radius, height, grounded);
        m_Remy.SetPositionFromHitboxBase(base);
        clampToGround(grounded);
    }
    m_Remy.isGrounded = grounded;
}

void Game::Run() {
    double lastFrame = glfwGetTime();
    while (!glfwWindowShouldClose(m_Window)) {
        double now = glfwGetTime();
        float dt = glm::clamp(static_cast<float>(now - lastFrame), 0.0001f, 0.05f);
        lastFrame = now;

        glfwPollEvents();
        ProcessInput(dt);

        int winW = m_Settings.displayWidth;
        int winH = m_Settings.displayHeight;
        glfwGetWindowSize(m_Window, &winW, &winH);

        if (m_DevMode.active && m_State == GameState::Playing) {
            m_Remy.Update(dt);
            m_DevMode.Update(m_Window, dt, winW, winH, m_Remy, m_Settings);
            m_SaveSystem.UpdateAutoSave(dt, m_DevMode, m_Remy, m_Camera);
        } else if (m_State == GameState::Playing) {
            UpdatePhysics(dt);
            m_Remy.Update(dt);
            float hSpeed = glm::length(glm::vec2(m_Remy.velocity.x, m_Remy.velocity.z));
            float headY = m_Remy.GetHeadWorldPos().y;
            m_Camera.Update(m_Remy.position, m_Remy.characterHeight,
                            headY, m_Remy.animator.hasHeadPos,
                            hSpeed, m_Remy.isGrounded, dt);
            m_SaveSystem.UpdateAutoSave(dt, m_DevMode, m_Remy, m_Camera);
        } else if (m_State == GameState::MainMenu) {
            m_Remy.SetState(AnimState::Idle);
            m_Remy.Update(dt);
            float headY = m_Remy.GetHeadWorldPos().y;
            m_Camera.Update(m_Remy.position, m_Remy.characterHeight,
                            headY, m_Remy.animator.hasHeadPos,
                            0.0f, true, dt);
        }

        m_Renderer.RenderScene(m_Remy, m_World, m_Camera, m_Settings, &m_DevMode);

        const char* animNames[] = { "Idle", "Walk", "Run", "Jump", "SwimIdle", "Swimming" };
        const char* curAnim = animNames[static_cast<int>(m_Remy.currentState)];
        float fps = dt > 0.0001f ? 1.0f / dt : 0.0f;

        GameState before = m_State;
        m_UI.BeginFrame();
        if (m_State == GameState::Playing && !m_DevMode.active) {
            float scroll = ImGui::GetIO().MouseWheel;
            if (scroll != 0.0f) {
                m_Camera.ProcessScroll(scroll);
            }
        }
        if (m_DevMode.active && m_State == GameState::Playing) {
            m_DevMode.DrawUI(winW, winH, fps, m_Remy, m_Settings, m_SettingsChanged);
        } else {
            m_UI.Draw(m_State, m_PrevState, m_Settings, m_QuitRequested, m_SettingsChanged,
                      fps, curAnim, m_Camera.GetModeName());
        }
        m_UI.EndFrame();

        if (m_State == GameState::SettingsMenu && before != GameState::SettingsMenu) {
            m_PrevState = before;
        }
        if (m_State != before) {
            UpdateCursorMode();
        }
        if (m_SettingsChanged) {
            m_SettingsChanged = false;
            glfwSwapInterval(m_Settings.enableVSync ? 1 : 0);
            m_Renderer.Resize(m_Settings.displayWidth, m_Settings.displayHeight, m_Settings.renderScale);
            m_Renderer.RebuildShadowMap(m_Settings.shadowResolution);
        }
        if (m_QuitRequested) {
            glfwSetWindowShouldClose(m_Window, GLFW_TRUE);
        }

        glfwSwapBuffers(m_Window);
    }
}

void Game::Shutdown() {
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(m_Window, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
    }
    glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

    // Save encrypted world objects & character position before shutting down
    m_SaveSystem.SaveAll(m_DevMode, m_Remy, m_Camera);

    m_DevMode.Shutdown();
    m_Settings.Save("config.ini");
    m_UI.Shutdown();
    m_Renderer.Shutdown();
    m_Remy.Destroy();
    m_World.Destroy();
}