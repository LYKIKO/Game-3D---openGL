// src/Renderer.h
#pragma once
#include <glad/glad.h>
#include <string>
#include <vector>
#include "Settings.h"
#include "Character.h"
#include "Camera.h"
#include "World.h"

class DeveloperMode;
class Weapon;
class NPCManager;

class Renderer {
public:
    bool Init(const Settings& settings);
    void Resize(int displayW, int displayH, float renderScale);
    void RebuildShadowMap(int resolution);
    void RenderScene(const Character& remy, const World& world, const Camera& camera,
                     const Settings& settings, DeveloperMode* devMode = nullptr,
                     const Weapon* weapon = nullptr, const glm::mat4* weaponWorldMat = nullptr,
                     const NPCManager* npcs = nullptr);
    void Shutdown();

private:
    GLuint m_SkinnedShader = 0;
    GLuint m_StaticShader  = 0;
    GLuint m_ShadowShader  = 0;
    GLuint m_PostShader    = 0;
    GLuint m_DebugShader   = 0;
    GLuint m_TerrainShader = 0;
    GLuint m_GrassShader   = 0;

    GLuint m_ShadowFBO = 0;
    GLuint m_ShadowMap = 0;
    int m_ShadowRes = 2048;

    GLuint m_HdrFBO = 0;
    GLuint m_HdrColorTex = 0;
    GLuint m_HdrDepthRBO = 0;
    int m_RenderW = 1280;
    int m_RenderH = 720;

    GLuint m_QuadVAO = 0;
    GLuint m_QuadVBO = 0;

    GLuint m_DebugVAO = 0;
    GLuint m_DebugVBO = 0;
    size_t m_DebugCapacity = 0;

    void CreateShadowFBO(int res);
    void CreateHdrFBO(int w, int h);
    void CreateQuad();
    void CreateDebugBuffer();
    void FlushDebugLines(const glm::mat4& viewProj,
                         const std::vector<struct DevDebugVertex>& verts,
                         bool depthTest);
    std::string ReadFile(const std::string& path);
    GLuint LoadShaderProgram(const std::string& vertPath, const std::string& fragPath);
};