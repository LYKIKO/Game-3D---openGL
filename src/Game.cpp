// src/Game.cpp
#include "Game.h"
#include "imgui.h"
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <cmath>
#include <algorithm>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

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

    m_DevMode.world = &m_World;
    m_DevMode.Init(m_Settings);
    m_SaveSystem.LoadAll(m_DevMode, m_Remy, m_Camera);

    // Load AK-74 weapon from model/weapon/AK-74_pack.fbx and auto-fit scale to Remy's rifle_aim palm span
    if (!m_Weapon.Load("model/weapon/AK-74_pack.fbx")) {
        std::cerr << "[WARN] AK-74 weapon failed to load. Ensure model/weapon/AK-74_pack.fbx exists.\n";
    } else if (AnimationClip* aimClip = m_Remy.GetClip(AnimState::RifleAim)) {
        Animator probe;
        probe.SetSkeleton(m_Remy.GetRootNode(), &m_Remy.boneInfoMap, m_Remy.GetGlobalInverse());
        probe.Play(aimClip, true, 1.0f);
        probe.Update(0.0f);
        if (probe.hasRightHandMat && probe.hasLeftHand) {
            glm::vec3 rGrip = probe.hasRightPalm
                ? glm::mix(probe.rightHandModelPos, probe.rightPalmModelPos, 0.55f)
                : probe.rightHandModelPos;
            glm::vec3 lGrip = probe.hasLeftPalm
                ? glm::mix(probe.leftHandModelPos, probe.leftPalmModelPos, 0.55f)
                : probe.leftHandModelPos;
            float spanMeters = glm::length(lGrip - rGrip) * m_Remy.autoScale;
            m_Weapon.AutoFitToHandSpan(spanMeters);
        }
    }

    // Wire camera wall/object and terrain collision callbacks
    m_Camera.SetCollisionCallbacks(
        [this](const glm::vec3& origin, const glm::vec3& dir, float maxDist, float& outT) {
            glm::vec3 hit(0.0f), n(0.0f);
            return m_DevMode.RaycastColliders(origin, dir, maxDist, outT, hit, n);
        },
        [this](float x, float z) {
            return m_World.HeightAt(x, z);
        }
    );

    // Spawn test shooting NPCs in front of the player
    m_NPCs.Init(m_Remy, m_World, m_Remy.position, m_Remy.yaw);

    m_SaveSystem.autoSaveEnabled = true;
    m_SaveSystem.SetAutoSaveInterval(60.0f);

    UpdateCursorMode();
    return true;
}

float Game::RandSigned() {
    m_RecoilRng ^= m_RecoilRng << 13;
    m_RecoilRng ^= m_RecoilRng >> 17;
    m_RecoilRng ^= m_RecoilRng << 5;
    float u = static_cast<float>(m_RecoilRng & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    return u * 2.0f - 1.0f;
}

bool Game::RaycastScene(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                        float& outT, glm::vec3& outHit, glm::vec3& outNormal,
                        int& outNpcIdx, bool& outHeadshot) const {
    glm::vec3 nDir = glm::length(dir) > 1e-6f ? glm::normalize(dir) : glm::vec3(0.0f, 0.0f, -1.0f);
    float bestT = maxDist;
    bool hit = false;
    glm::vec3 bestHit = origin + nDir * maxDist;
    glm::vec3 bestNormal(0.0f, 1.0f, 0.0f);
    int bestNpc = -1;
    bool bestHead = false;

    // 1. Static colliders (walls / trees / objects)
    float colT = 0.0f;
    glm::vec3 colHit(0.0f), colN(0.0f);
    if (m_DevMode.RaycastColliders(origin, nDir, bestT, colT, colHit, colN) && colT < bestT) {
        bestT = colT;
        bestHit = colHit;
        bestNormal = colN;
        hit = true;
    }

    // 2. Terrain heightfield
    glm::vec3 terrHit(0.0f);
    if (m_World.Raycast(origin, nDir, bestT, terrHit)) {
        float terrT = glm::length(terrHit - origin);
        if (terrT < bestT) {
            bestT = terrT;
            bestHit = terrHit;
            bestNormal = m_World.NormalAt(terrHit.x, terrHit.z);
            hit = true;
        }
    }

    // 3. NPCs (head sphere + body spheres)
    float npcT = 0.0f;
    glm::vec3 npcHit(0.0f), npcN(0.0f);
    bool npcHead = false;
    int npcIdx = m_NPCs.RaycastNPCs(origin, nDir, bestT, m_Remy, npcT, npcHit, npcN, npcHead);
    if (npcIdx >= 0 && npcT < bestT) {
        bestT = npcT;
        bestHit = npcHit;
        bestNormal = npcN;
        bestNpc = npcIdx;
        bestHead = npcHead;
        hit = true;
    }

    outT = bestT;
    outHit = bestHit;
    outNormal = bestNormal;
    outNpcIdx = bestNpc;
    outHeadshot = bestHead;
    return hit;
}

void Game::FireWeapon() {
    glm::vec3 camOrigin = m_Camera.GetAimRayOrigin();
    glm::vec3 camDir = m_Camera.GetAimRayDir();

    const bool isCrouching = (m_Remy.currentState == AnimState::Crouch);
    const float crouchSpreadMul = isCrouching ? 0.60f : 1.0f; // 40% less spread when crouched
    const float crouchRecoilMul = isCrouching ? 0.60f : 1.0f; // 40% less recoil & shake when crouched

    // Small hipfire or tight aim spread synced with center crosshair
    float spreadDeg = (m_Camera.IsAiming() ? m_Weapon.spec.spreadAimDeg : m_Weapon.spec.spreadHipDeg) * crouchSpreadMul;
    glm::vec3 right = glm::normalize(glm::cross(camDir, glm::vec3(0.0f, 1.0f, 0.0f)));
    if (!std::isfinite(right.x)) right = glm::vec3(1.0f, 0.0f, 0.0f);
    glm::vec3 up = glm::normalize(glm::cross(right, camDir));

    float sx = std::tan(glm::radians(spreadDeg * RandSigned()));
    float sy = std::tan(glm::radians(spreadDeg * RandSigned()));
    glm::vec3 shotDir = glm::normalize(camDir + right * sx + up * sy);

    float hitT = m_Weapon.spec.maxRange;
    glm::vec3 hitPos = camOrigin + shotDir * hitT;
    glm::vec3 hitNormal(0.0f, 1.0f, 0.0f);
    int npcIdx = -1;
    bool isHeadshot = false;
    RaycastScene(camOrigin, shotDir, m_Weapon.spec.maxRange, hitT, hitPos, hitNormal, npcIdx, isHeadshot);

    bool killed = false;
    if (npcIdx >= 0) {
        float dmg = m_Weapon.spec.damage * (isHeadshot ? m_Weapon.spec.headshotMult : 1.0f);
        killed = m_NPCs.ApplyDamage(npcIdx, dmg);
    }

    glm::vec3 muzzlePos = m_Weapon.GetMuzzleWorldPos(m_WeaponWorldMat);
    m_Weapon.OnFired(muzzlePos, hitPos, hitNormal, npcIdx >= 0, isHeadshot, killed);

    // Apply vertical + horizontal recoil & subtle camera shake (reduced when aiming and/or crouching)
    float pitchKick = m_Weapon.spec.recoilPitchDeg * (0.85f + 0.30f * std::abs(RandSigned()));
    float yawKick   = m_Weapon.spec.recoilYawDeg * RandSigned();
    float aimRecMul = (m_Camera.IsAiming() ? 0.80f : 1.0f) * crouchRecoilMul;
    m_Camera.AddRecoil(pitchKick * aimRecMul, yawKick * aimRecMul, m_Weapon.spec.shakeAmount * aimRecMul);

    m_FireAnimTimer = 0.24f;
    if (AnimationClip* fireClip = m_Remy.GetClip(AnimState::RifleFire)) {
        m_Remy.animator.SetUpperBodyLayer(fireClip, 1.0f, false, 1.0f, m_Camera.GetEffectivePitch(), true);
    }
}

#ifdef _WIN32
static void SetMciVolume(const char* alias, float normVol, int& lastMciVol) {
    float clamped = glm::clamp(normVol, 0.0f, 1.0f);
    int mciVol = static_cast<int>(std::lround(std::pow(clamped, 1.5f) * 1000.0f));
    mciVol = glm::clamp(mciVol, 0, 1000);
    if (mciVol == lastMciVol) return;
    lastMciVol = mciVol;
    std::string cmd = std::string("setaudio ") + alias + " volume to " + std::to_string(mciVol);
    mciSendStringA(cmd.c_str(), nullptr, 0, nullptr);
}
#endif

void Game::StopMovementSound(bool closeDevices) {
#ifdef _WIN32
    for (auto& ch : m_MoveChannels) {
        if (ch.playing) {
            mciSendStringA((std::string("stop ") + ch.alias).c_str(), nullptr, 0, nullptr);
            ch.playing = false;
        }
        ch.volume = 0.0f;
        if (closeDevices) {
            mciSendStringA((std::string("close ") + ch.alias).c_str(), nullptr, 0, nullptr);
            ch.loadedClip.clear();
            ch.lastMciVol = -1;
        } else if (!ch.loadedClip.empty()) {
            SetMciVolume(ch.alias, 0.0f, ch.lastMciVol);
        }
    }
#else
    (void)closeDevices;
#endif
}

void Game::UpdateMovementSound(float dt, bool shouldPlay, bool isRunning, bool fastFade) {
#ifdef _WIN32
    if (shouldPlay) {
        const bool isGrass = m_World.GrassAt(m_Remy.position.x, m_Remy.position.z) > 0.35f;
        const std::string base = "model/sound/";
        std::string desiredClip;
        if (isRunning) desiredClip = base + (isGrass ? "run_grass.mp3"  : "run_dirt.mp3");
        else           desiredClip = base + (isGrass ? "walk_grass.mp3" : "walk_dirt.mp3");

        MoveChannel& active = m_MoveChannels[m_ActiveMoveChannel];
        if (desiredClip != active.loadedClip) {
            const int otherIdx = 1 - m_ActiveMoveChannel;
            MoveChannel& other = m_MoveChannels[otherIdx];

            if (other.loadedClip == desiredClip) {
                m_ActiveMoveChannel = otherIdx;
            } else if (std::filesystem::exists(desiredClip)) {
                if (other.playing) {
                    mciSendStringA((std::string("stop ") + other.alias).c_str(), nullptr, 0, nullptr);
                    other.playing = false;
                }
                mciSendStringA((std::string("close ") + other.alias).c_str(), nullptr, 0, nullptr);
                other.loadedClip.clear();
                other.volume = 0.0f;
                other.lastMciVol = -1;

                std::string absPath = std::filesystem::absolute(desiredClip).string();
                std::string openCmd = std::string("open \"") + absPath + "\" type mpegvideo alias " + other.alias;
                if (mciSendStringA(openCmd.c_str(), nullptr, 0, nullptr) == 0) {
                    other.loadedClip = desiredClip;
                    SetMciVolume(other.alias, 0.0f, other.lastMciVol);
                    m_ActiveMoveChannel = otherIdx;
                }
            }
        }

        MoveChannel& cur = m_MoveChannels[m_ActiveMoveChannel];
        if (!cur.loadedClip.empty() && !cur.playing) {
            SetMciVolume(cur.alias, cur.volume, cur.lastMciVol);
            std::string playCmd = std::string("play ") + cur.alias + " from 0 repeat";
            if (mciSendStringA(playCmd.c_str(), nullptr, 0, nullptr) == 0) {
                cur.playing = true;
            }
        }

        m_MoveFadeOutRate = isRunning ? (1.0f / 0.30f) : (1.0f / 0.22f);
    }

    const float fadeInRate = 1.0f / 0.09f;
    const float fadeOutRate = fastFade ? (1.0f / 0.09f) : m_MoveFadeOutRate;
    const float activeTarget = shouldPlay ? (isRunning ? 1.0f : 0.78f) : 0.0f;

    for (int i = 0; i < 2; ++i) {
        MoveChannel& ch = m_MoveChannels[i];
        if (!ch.playing) {
            ch.volume = 0.0f;
            continue;
        }

        const bool isActive = (i == m_ActiveMoveChannel);
        const float target = isActive ? activeTarget : 0.0f;
        const float rate = (target > ch.volume) ? fadeInRate : fadeOutRate;

        if (ch.volume < target) {
            ch.volume = std::min(target, ch.volume + rate * dt);
        } else if (ch.volume > target) {
            ch.volume = std::max(target, ch.volume - rate * dt);
        }

        SetMciVolume(ch.alias, ch.volume, ch.lastMciVol);

        if (target == 0.0f && ch.volume <= 0.001f) {
            mciSendStringA((std::string("stop ") + ch.alias).c_str(), nullptr, 0, nullptr);
            ch.playing = false;
            ch.volume = 0.0f;
        }
    }
#else
    (void)dt;
    (void)shouldPlay;
    (void)isRunning;
    (void)fastFade;
#endif
}

void Game::PlayJumpSound() {
#ifdef _WIN32
    const bool isGrass = m_World.GrassAt(m_Remy.position.x, m_Remy.position.z) > 0.35f;
    std::string clip = std::string("model/sound/") + (isGrass ? "jump_grass.mp3" : "jump.mp3");
    if (!std::filesystem::exists(clip)) return;

    std::string absPath = std::filesystem::absolute(clip).string();
    mciSendStringA("close jump_snd", nullptr, 0, nullptr);
    std::string openCmd = "open \"" + absPath + "\" type mpegvideo alias jump_snd";
    if (mciSendStringA(openCmd.c_str(), nullptr, 0, nullptr) == 0) {
        mciSendStringA("play jump_snd from 0", nullptr, 0, nullptr);
    }
#endif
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
    bool f8Down = (glfwGetKey(m_Window, GLFW_KEY_F8) == GLFW_PRESS);
    if (f8Down && !m_F8WasPressed && m_State == GameState::Playing) {
        m_DevMode.Toggle(m_Camera, m_Remy);
        UpdateCursorMode();
    }
    m_F8WasPressed = f8Down;

    // F9 toggles Fly / No-Clip mode
    bool f9Down = (glfwGetKey(m_Window, GLFW_KEY_F9) == GLFW_PRESS);
    if (f9Down && !m_F9WasPressed && m_State == GameState::Playing && !m_DevMode.active) {
        m_Noclip = !m_Noclip;
        m_Remy.velocity = glm::vec3(0.0f);
        m_Remy.isGrounded = false;
        std::cout << "[GAME] Noclip Fly: " << (m_Noclip ? "ON" : "OFF") << "\n";
    }
    m_F9WasPressed = f9Down;

    bool esc = (glfwGetKey(m_Window, GLFW_KEY_ESCAPE) == GLFW_PRESS);
    if (esc && !m_EscWasPressed) {
        if (m_DevMode.active) {
            m_DevMode.Toggle(m_Camera, m_Remy);
            m_EscWasPressed = true;
            UpdateCursorMode();
            return;
        } else if (m_State == GameState::Playing) {
            m_State = GameState::Paused;
            StopMovementSound();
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
        StopMovementSound();
        m_Camera.SetAiming(false);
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
        StopMovementSound();
        m_Camera.SetAiming(false);
        m_Remy.velocity.x = 0.0f;
        m_Remy.velocity.z = 0.0f;
        if (m_Remy.isGrounded) {
            m_Remy.SetState(m_Remy.inWater ? AnimState::SwimIdle : AnimState::Idle);
        }
        return;
    }

    // 3D Fly / No-Clip controls (WASD = camera direction, Space = Up, Ctrl/C = Down, Shift = Boost)
    if (m_Noclip) {
        StopMovementSound();
        m_Camera.SetAiming(false);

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

        glm::vec3 lookDir = m_Camera.GetAimRayDir();
        glm::vec3 right = m_Camera.GetRightXZ();
        glm::vec3 flyDir(0.0f);

        if (glfwGetKey(m_Window, GLFW_KEY_W) == GLFW_PRESS) flyDir += lookDir;
        if (glfwGetKey(m_Window, GLFW_KEY_S) == GLFW_PRESS) flyDir -= lookDir;
        if (glfwGetKey(m_Window, GLFW_KEY_A) == GLFW_PRESS) flyDir -= right;
        if (glfwGetKey(m_Window, GLFW_KEY_D) == GLFW_PRESS) flyDir += right;
        if (glfwGetKey(m_Window, GLFW_KEY_SPACE) == GLFW_PRESS) flyDir.y += 1.0f;
        if (glfwGetKey(m_Window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
            glfwGetKey(m_Window, GLFW_KEY_C) == GLFW_PRESS) flyDir.y -= 1.0f;

        bool fastFly = (glfwGetKey(m_Window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS);
        float flySpeed = fastFly ? 25.0f : 10.0f;

        if (glm::length(flyDir) > 0.01f) {
            m_Remy.velocity = glm::normalize(flyDir) * flySpeed;
            float targetYaw = m_Camera.IsFirstPerson()
                ? m_Camera.yaw
                : glm::degrees(std::atan2(flyDir.x, flyDir.z));
            if (glm::length(glm::vec2(flyDir.x, flyDir.z)) > 0.05f || m_Camera.IsFirstPerson()) {
                float deltaYaw = ShortestAngleDeg(m_Remy.yaw, targetYaw);
                m_Remy.yaw += deltaYaw * glm::clamp(dt * 12.0f, 0.0f, 1.0f);
                m_Remy.yaw = std::fmod(m_Remy.yaw, 360.0f);
                if (m_Remy.yaw < 0.0f) m_Remy.yaw += 360.0f;
            }
        } else {
            m_Remy.velocity = glm::vec3(0.0f);
        }

        m_Remy.SetState(AnimState::Idle);
        return;
    }

    // Weapon hotkeys: 1 = equip/unequip AK-74, Q = switch shoulder, R = reload, B = fire mode
    bool key1 = (glfwGetKey(m_Window, GLFW_KEY_1) == GLFW_PRESS);
    if (key1 && !m_Key1WasPressed) {
        m_Weapon.ToggleEquip();
        if (!m_Weapon.equipped) m_Camera.SetAiming(false);
    }
    m_Key1WasPressed = key1;

    bool qDown = (glfwGetKey(m_Window, GLFW_KEY_Q) == GLFW_PRESS);
    if (qDown && !m_QWasPressed) {
        m_Camera.ToggleShoulder();
    }
    m_QWasPressed = qDown;

    bool rDown = (glfwGetKey(m_Window, GLFW_KEY_R) == GLFW_PRESS);
    if (rDown && !m_RWasPressed) {
        bool wasReloading = m_Weapon.reloading;
        m_Weapon.StartReload();
        if (!wasReloading && m_Weapon.reloading) {
            if (AnimationClip* reloadClip = m_Remy.GetClip(AnimState::RifleReload)) {
                float clipSec = (reloadClip->ticksPerSecond > 0.0f)
                    ? (reloadClip->duration / reloadClip->ticksPerSecond) : m_Weapon.spec.reloadTime;
                float speed = glm::clamp(clipSec / std::max(0.1f, m_Weapon.spec.reloadTime), 0.5f, 2.5f);
                m_Remy.animator.SetUpperBodyLayer(reloadClip, 1.0f, false, speed, 0.0f, true);
            }
        }
    }
    m_RWasPressed = rDown;

    bool bDown = (glfwGetKey(m_Window, GLFW_KEY_B) == GLFW_PRESS);
    if (bDown && !m_BWasPressed) {
        m_Weapon.ToggleFireMode();
    }
    m_BWasPressed = bDown;

    // Right Mouse Button = Over-the-Shoulder Aiming (when weapon equipped and not reloading)
    bool rmbHeld = (glfwGetMouseButton(m_Window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS);
    bool aiming = m_Weapon.equipped && rmbHeld && !m_Weapon.reloading;
    m_Camera.SetAiming(aiming);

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

    // Hold Left Ctrl or C to crouch when grounded and not swimming
    bool isCrouching = m_Remy.isGrounded && !m_Remy.inWater &&
        (glfwGetKey(m_Window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
         glfwGetKey(m_Window, GLFW_KEY_C) == GLFW_PRESS);

    bool running = (glfwGetKey(m_Window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) && !aiming && !isCrouching;
    float targetSpeed = isCrouching ? 1.35f : (aiming ? 2.1f : (running ? 6.5f : 2.8f));

    if (m_Camera.IsFirstPerson() || aiming || m_FireAnimTimer > 0.0f) {
        float targetYaw = m_Camera.yaw;
        float deltaYaw = ShortestAngleDeg(m_Remy.yaw, targetYaw);
        m_Remy.yaw += m_Camera.IsFirstPerson() ? deltaYaw : deltaYaw * glm::clamp(dt * 18.0f, 0.0f, 1.0f);
        m_Remy.yaw = std::fmod(m_Remy.yaw, 360.0f);
        if (m_Remy.yaw < 0.0f) m_Remy.yaw += 360.0f;
    }

    if (glm::length(moveDir) > 0.01f) {
        moveDir = glm::normalize(moveDir);
        float accelAlpha = 1.0f - std::exp(-14.0f * dt);
        m_Remy.velocity.x = glm::mix(m_Remy.velocity.x, moveDir.x * targetSpeed, accelAlpha);
        m_Remy.velocity.z = glm::mix(m_Remy.velocity.z, moveDir.z * targetSpeed, accelAlpha);

        if (!m_Camera.IsFirstPerson() && !aiming && m_FireAnimTimer <= 0.0f) {
            float targetYaw = glm::degrees(std::atan2(moveDir.x, moveDir.z));
            float deltaYaw = ShortestAngleDeg(m_Remy.yaw, targetYaw);
            m_Remy.yaw += deltaYaw * glm::clamp(dt * 12.0f, 0.0f, 1.0f);
            m_Remy.yaw = std::fmod(m_Remy.yaw, 360.0f);
            if (m_Remy.yaw < 0.0f) m_Remy.yaw += 360.0f;
        }

        if (m_Remy.isGrounded) {
            if (m_Remy.inWater) {
                m_Remy.SetState(AnimState::Swimming);
            } else if (isCrouching) {
                m_Remy.SetState(AnimState::Crouch);
            } else {
                // Legs always run clean locomotion; upper-body layer handles rifle carry/aim/fire/reload smoothly
                m_Remy.SetState(running ? AnimState::Run : AnimState::Walk);
            }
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
            if (m_Remy.inWater) {
                m_Remy.SetState(AnimState::SwimIdle);
            } else if (isCrouching) {
                m_Remy.SetState(AnimState::Crouch);
            } else {
                m_Remy.SetState(AnimState::Idle);
            }
        }
    }

    // Left Mouse Button = Shoot (auto or single-shot)
    bool lmbHeld = (glfwGetMouseButton(m_Window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
    bool lmbJust = lmbHeld && !m_LmbWasPressed;
    m_LmbWasPressed = lmbHeld;
    if (m_Weapon.CanFire(lmbHeld, lmbJust)) {
        FireWeapon();
    }

    if (glfwGetKey(m_Window, GLFW_KEY_SPACE) == GLFW_PRESS && m_Remy.isGrounded && !m_Remy.inWater) {
        m_Remy.velocity.y = 6.2f;
        m_Remy.isGrounded = false;
        m_Remy.SetState(AnimState::Jump);
        PlayJumpSound();
    }
}

void Game::UpdatePhysics(float dt) {
    if (m_Noclip) {
        m_Remy.position += m_Remy.velocity * dt;
        m_Remy.isGrounded = false;
        return;
    }

    m_DevMode.RefreshColliders();

    const float radius = m_Remy.hitbox.radius;
    const float height = m_Remy.hitbox.height;

    m_Remy.velocity.y = std::max(m_Remy.velocity.y - 16.0f * dt, -40.0f);

    const glm::vec3 frameMove = m_Remy.velocity * dt;
    const float maxStep = std::max(0.05f, radius * 0.4f);
    const int steps = glm::clamp(static_cast<int>(std::ceil(glm::length(frameMove) / maxStep)), 1, 24);
    const glm::vec3 stepMove = frameMove / static_cast<float>(steps);

    const bool wasGrounded = m_Remy.isGrounded;
    auto clampToGround = [&](bool& grounded) {
        const float gy = m_World.HeightAt(m_Remy.position.x, m_Remy.position.z);
        const bool snapDown = wasGrounded && m_Remy.velocity.y <= 0.0f && (m_Remy.position.y - gy) < 0.45f;
        if (m_Remy.position.y <= gy || snapDown) {
            m_Remy.position.y = gy;
            if (m_Remy.velocity.y < 0.0f) m_Remy.velocity.y = 0.0f;
            grounded = true;
        }
    };

    const float kMaxSlope = 1.3f;
    auto tooSteep = [&](const glm::vec3& from, float nx, float nz) {
        const float g = m_World.HeightAt(nx, nz);
        const float run = std::hypot(nx - from.x, nz - from.z);
        return g > from.y + 0.05f && (g - from.y) > run * kMaxSlope;
    };

    bool grounded = false;
    for (int i = 0; i < steps; ++i) {
        const glm::vec3 prev = m_Remy.position;
        m_Remy.position += stepMove;
        if (tooSteep(prev, m_Remy.position.x, m_Remy.position.z)) {
            if (!tooSteep(prev, m_Remy.position.x, prev.z)) {
                m_Remy.position.z = prev.z;
            } else if (!tooSteep(prev, prev.x, m_Remy.position.z)) {
                m_Remy.position.x = prev.x;
            } else {
                m_Remy.position.x = prev.x;
                m_Remy.position.z = prev.z;
            }
        }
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

        if (m_FireAnimTimer > 0.0f) m_FireAnimTimer = std::max(0.0f, m_FireAnimTimer - dt);
        m_Weapon.Update(dt);

        if (m_DevMode.active && m_State == GameState::Playing) {
            StopMovementSound();
            m_Remy.Update(dt);
            m_DevMode.Update(m_Window, dt, winW, winH, m_Remy, m_Settings);
            m_SaveSystem.UpdateAutoSave(dt, m_DevMode, m_Remy, m_Camera);
        } else if (m_State == GameState::Playing) {
            UpdatePhysics(dt);
            m_NPCs.Update(dt, m_World, &m_DevMode, m_Remy);

            // Smooth upper-body rifle layer keeps both hands gripping AK-74 across idle, walk, run, crouch, aim, fire & reload
            if (m_Weapon.equipped && !m_Remy.inWater) {
                const bool reloadingNow = m_Weapon.reloading;
                const bool firingNow = (m_FireAnimTimer > 0.0f) && !reloadingNow;
                const bool aimingNow = m_Camera.IsAiming() && !reloadingNow;

                AnimationClip* upperClip = reloadingNow
                    ? m_Remy.GetClip(AnimState::RifleReload)
                    : (firingNow
                        ? m_Remy.GetClip(AnimState::RifleFire)
                        : (aimingNow ? m_Remy.GetClip(AnimState::RifleAim)
                                     : m_Remy.GetClip(AnimState::RifleIdle)));

                bool loopUpper = (!firingNow && !reloadingNow);
                float upperSpeed = 1.0f;
                if (reloadingNow && upperClip && upperClip->ticksPerSecond > 0.0f && m_Weapon.spec.reloadTime > 0.1f) {
                    float clipSec = upperClip->duration / upperClip->ticksPerSecond;
                    upperSpeed = glm::clamp(clipSec / m_Weapon.spec.reloadTime, 0.5f, 2.5f);
                }

                // Keep spine pitch tied to camera only while aiming/firing so Walk/Run/Crouch stay stable
                float aimPitch = (aimingNow || firingNow) ? m_Camera.GetEffectivePitch() : 0.0f;
                m_Remy.animator.SetUpperBodyLayer(upperClip, 1.0f, loopUpper, upperSpeed, aimPitch, false);
            } else {
                m_Remy.animator.ClearUpperBodyLayer();
            }

            // Update skeleton FIRST so head/hand bone matrices are fresh for this frame
            m_Remy.Update(dt);
            float hSpeed = glm::length(glm::vec2(m_Remy.velocity.x, m_Remy.velocity.z));

            const bool movingOnGround =
                !m_Noclip &&
                m_CursorLocked &&
                m_Remy.isGrounded &&
                !m_Remy.inWater &&
                hSpeed > 0.5f &&
                (m_Remy.currentState == AnimState::Walk || m_Remy.currentState == AnimState::Run);
            const bool fastFade = (m_Noclip || !m_Remy.isGrounded || m_Remy.inWater);
            UpdateMovementSound(dt, movingOnGround, m_Remy.currentState == AnimState::Run, fastFade);

            // Update camera using fresh head position
            float headY = m_Remy.GetHeadWorldPos().y;
            m_Camera.Update(m_Remy.position, m_Remy.characterHeight,
                            headY, m_Remy.animator.hasHeadPos,
                            hSpeed, m_Remy.isGrounded, dt);

            // Compute exact 3D aim point under the center crosshair
            float aimT = m_Weapon.spec.maxRange;
            glm::vec3 aimN(0.0f, 1.0f, 0.0f);
            int aimNpc = -1;
            bool aimHead = false;
            RaycastScene(m_Camera.GetAimRayOrigin(), m_Camera.GetAimRayDir(),
                         m_Weapon.spec.maxRange, aimT, m_AimWorldPoint, aimN, aimNpc, aimHead);

            // Read fresh hand matrices AFTER m_Remy.Update(dt) to eliminate 1-frame lag/jitter
            HandGripWorld hands;
            m_Remy.GetHandGripWorld(hands);

            // Only pull weapon barrel toward crosshair when actively aiming or firing (not during reload/run/crouch carry)
            const bool lockAimTarget = !m_Weapon.reloading && (m_Camera.IsAiming() || m_FireAnimTimer > 0.0f);
            const float effectiveAimBlend = lockAimTarget ? m_Camera.GetAimBlend() : 0.0f;

            m_WeaponWorldMat = m_Weapon.ComputeWorldMatrix(
                dt, m_Remy.position, m_Remy.yaw, m_Remy.characterHeight,
                hands,
                lockAimTarget,
                m_AimWorldPoint,
                effectiveAimBlend
            );

            m_SaveSystem.UpdateAutoSave(dt, m_DevMode, m_Remy, m_Camera);
        } else if (m_State == GameState::MainMenu) {
            StopMovementSound();
            m_Remy.SetState(AnimState::Idle);
            m_Remy.Update(dt);
            float headY = m_Remy.GetHeadWorldPos().y;
            m_Camera.Update(m_Remy.position, m_Remy.characterHeight,
                            headY, m_Remy.animator.hasHeadPos,
                            0.0f, true, dt);
        } else {
            StopMovementSound();
        }

        m_TerrainSaveTimer += dt;
        if (m_TerrainSaveTimer >= 60.0f) {
            m_TerrainSaveTimer = 0.0f;
            if (m_World.modified) m_World.Save("terrain.dat");
        }

        m_Renderer.RenderScene(m_Remy, m_World, m_Camera, m_Settings, &m_DevMode,
                               &m_Weapon, &m_WeaponWorldMat, &m_NPCs);

        const char* animNames[] = { "Idle", "Walk", "Run", "Jump", "Crouch", "SwimIdle", "Swimming",
                                    "Rifle Idle", "Rifle Aim", "Rifle Fire", "Rifle Reload" };
        int animIdx = glm::clamp(static_cast<int>(m_Remy.currentState), 0, 10);
        const char* curAnim = m_Noclip ? "Noclip Fly" : animNames[animIdx];
        float fps = dt > 0.0001f ? 1.0f / dt : 0.0f;

        ShooterHudState shooter;
        shooter.weaponEquipped = m_Weapon.equipped;
        shooter.aiming = m_Camera.IsAiming();
        shooter.aimBlend = m_Camera.GetAimBlend();
        shooter.reloading = m_Weapon.reloading;
        shooter.reloadProgress = m_Weapon.reloading
            ? 1.0f - (m_Weapon.reloadTimer / std::max(0.1f, m_Weapon.spec.reloadTime)) : 0.0f;
        shooter.automatic = m_Weapon.spec.automatic;
        shooter.ammo = m_Weapon.ammoInMag;
        shooter.magSize = m_Weapon.spec.magSize;
        shooter.kills = m_Weapon.kills;
        shooter.hitMarkerTimer = m_Weapon.hitMarkerTimer;
        shooter.hitMarkerHeadshot = m_Weapon.hitMarkerHeadshot;
        shooter.moveSpeed = glm::length(glm::vec2(m_Remy.velocity.x, m_Remy.velocity.z));
        shooter.weaponName = m_Weapon.spec.name.c_str();
        shooter.cameraCfg = &m_Camera.cfg;
        {
            float aspect = static_cast<float>(std::max(1, winW)) / static_cast<float>(std::max(1, winH));
            glm::mat4 proj = glm::perspective(glm::radians(m_Camera.fov), aspect, m_Camera.nearPlane,
                                              std::max(100.0f, m_Settings.renderDistance));
            shooter.viewProj = proj * m_Camera.GetViewMatrix();
            m_NPCs.BuildHudMarkers(shooter.npcMarkers, m_Camera.position, m_Remy);
        }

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
                      fps, curAnim, m_Camera.GetModeName(), &shooter);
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

    m_SaveSystem.SaveAll(m_DevMode, m_Remy, m_Camera);

    if (m_World.modified) m_World.Save("terrain.dat");
    m_DevMode.Shutdown();
    m_Settings.Save("config.ini");
    m_UI.Shutdown();
    m_Renderer.Shutdown();
    m_Weapon.Destroy();
    m_Remy.Destroy();
    m_World.Destroy();

#ifdef _WIN32
    StopMovementSound(true);
    mciSendStringA("stop jump_snd", nullptr, 0, nullptr);
    mciSendStringA("close jump_snd", nullptr, 0, nullptr);
#endif
}