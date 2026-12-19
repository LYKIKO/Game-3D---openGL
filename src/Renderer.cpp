// src/Renderer.cpp
#include "Renderer.h"
#include "DeveloperMode.h"
#include "Weapon.h"
#include "NPC.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <sstream>
#include <iostream>
#include <algorithm>
#include <vector>

bool Renderer::Init(const Settings& settings) {
    m_SkinnedShader = LoadShaderProgram("shaders/skinned.vert", "shaders/pbr.frag");
    m_StaticShader  = LoadShaderProgram("shaders/pbr.vert",     "shaders/pbr.frag");
    m_ShadowShader  = LoadShaderProgram("shaders/shadow.vert",  "shaders/shadow.frag");
    m_PostShader    = LoadShaderProgram("shaders/postprocess.vert", "shaders/postprocess.frag");
    m_DebugShader   = LoadShaderProgram("shaders/debug.vert",   "shaders/debug.frag");
    m_TerrainShader = LoadShaderProgram("shaders/terrain.vert", "shaders/terrain.frag");
    m_GrassShader   = LoadShaderProgram("shaders/grass.vert",   "shaders/grass.frag");

    if (!m_SkinnedShader || !m_StaticShader || !m_ShadowShader || !m_PostShader || !m_DebugShader ||
        !m_TerrainShader || !m_GrassShader) {
        std::cerr << "[RENDERER] One or more shaders failed to compile.\n";
        return false;
    }

    CreateQuad();
    CreateDebugBuffer();
    CreateShadowFBO(settings.shadowResolution);

    int rw = std::max(320, static_cast<int>(settings.displayWidth * settings.renderScale));
    int rh = std::max(180, static_cast<int>(settings.displayHeight * settings.renderScale));
    CreateHdrFBO(rw, rh);
    return true;
}

void Renderer::Resize(int displayW, int displayH, float renderScale) {
    int rw = std::max(320, static_cast<int>(displayW * renderScale));
    int rh = std::max(180, static_cast<int>(displayH * renderScale));
    if (rw != m_RenderW || rh != m_RenderH) {
        CreateHdrFBO(rw, rh);
    }
}

void Renderer::RebuildShadowMap(int resolution) {
    if (resolution != m_ShadowRes) {
        CreateShadowFBO(resolution);
    }
}

void Renderer::RenderScene(const Character& remy, const World& world, const Camera& camera,
                           const Settings& settings, DeveloperMode* devMode,
                           const Weapon* weapon, const glm::mat4* weaponWorldMat,
                           const NPCManager* npcs) {
    bool inDev = (devMode && devMode->active);

    glm::vec3 camPos    = inDev ? devMode->editorCamPos : camera.position;
    float camFov        = inDev ? devMode->editorFov    : camera.fov;
    float camNear       = inDev ? devMode->editorNear   : camera.nearPlane;
    glm::mat4 view      = inDev ? devMode->GetEditorViewMatrix() : camera.GetViewMatrix();

    glm::vec3 lightDir = devMode ? glm::normalize(devMode->env.sunDirection)
                                 : glm::normalize(glm::vec3(-0.45f, -0.85f, -0.35f));
    glm::vec3 lightColor = devMode ? (glm::vec3(devMode->env.sunColor) * devMode->env.sunColor.w)
                                   : glm::vec3(2.8f, 2.6f, 2.3f);
    glm::vec3 fogColor = devMode ? glm::vec3(devMode->env.fogColorDens)
                                 : glm::vec3(0.58f, 0.74f, 0.90f);

    glm::vec3 shadowCenter = inDev ? glm::vec3(0.0f) : remy.position;
    glm::vec3 lightPos = shadowCenter - lightDir * 45.0f;
    glm::mat4 lightProj = glm::ortho(-42.0f, 42.0f, -42.0f, 42.0f, 1.0f, 130.0f);
    glm::mat4 lightView = glm::lookAt(lightPos, shadowCenter, glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 lightSpace = lightProj * lightView;

    glm::mat4 remyModel = glm::translate(glm::mat4(1.0f), remy.position + glm::vec3(0.0f, remy.groundOffsetY, 0.0f));
    remyModel = glm::rotate(remyModel, glm::radians(remy.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
    remyModel = glm::scale(remyModel, glm::vec3(remy.autoScale));
    glm::mat4 worldModel = glm::mat4(1.0f);

    int drawCalls = 0;
    int triangles = 0;

    // 1. Shadow Pass
    glViewport(0, 0, m_ShadowRes, m_ShadowRes);
    glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFBO);
    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(m_ShadowShader);
    glUniformMatrix4fv(glGetUniformLocation(m_ShadowShader, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpace));
    glUniform1i(glGetUniformLocation(m_ShadowShader, "uUseAlbedoMap"), 0);
    glUniform1i(glGetUniformLocation(m_ShadowShader, "uUseOpacityMap"), 0);
    glUniform1f(glGetUniformLocation(m_ShadowShader, "uAlphaCutoff"), 0.0f);

    glUniform1i(glGetUniformLocation(m_ShadowShader, "uUseSkinning"), 0);
    glUniformMatrix4fv(glGetUniformLocation(m_ShadowShader, "uModel"), 1, GL_FALSE, glm::value_ptr(worldModel));
    world.Draw();

    glUniform1i(glGetUniformLocation(m_ShadowShader, "uUseSkinning"), 1);
    if (!remy.animator.finalBoneMatrices.empty()) {
        glUniformMatrix4fv(
            glGetUniformLocation(m_ShadowShader, "uBoneMatrices"),
            static_cast<GLsizei>(remy.animator.finalBoneMatrices.size()),
            GL_FALSE,
            glm::value_ptr(remy.animator.finalBoneMatrices[0])
        );
    }
    glUniformMatrix4fv(glGetUniformLocation(m_ShadowShader, "uModel"), 1, GL_FALSE, glm::value_ptr(remyModel));
    remy.DrawDepth();

    if (weapon && weaponWorldMat && weapon->equipped) {
        weapon->DrawDepth(m_ShadowShader, *weaponWorldMat);
    }
    if (npcs) {
        npcs->DrawShadowPass(m_ShadowShader, remy);
    }

    if (devMode) {
        devMode->DrawShadowPass(m_ShadowShader, drawCalls, triangles);
    }

    // 2. HDR Scene Pass
    glBindFramebuffer(GL_FRAMEBUFFER, m_HdrFBO);
    glViewport(0, 0, m_RenderW, m_RenderH);
    glClearColor(0.52f, 0.72f, 0.92f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (inDev && devMode->wireframe) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    }

    float aspect = static_cast<float>(m_RenderW) / static_cast<float>(std::max(1, m_RenderH));
    float farPlane = std::max(100.0f, settings.renderDistance);
    glm::mat4 proj = glm::perspective(glm::radians(camFov), aspect, camNear, farPlane);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_ShadowMap);

    // Draw sculpted terrain (grass / dirt / rock / snow blend)
    glUseProgram(m_TerrainShader);
    glUniformMatrix4fv(glGetUniformLocation(m_TerrainShader, "uView"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(m_TerrainShader, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniformMatrix4fv(glGetUniformLocation(m_TerrainShader, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpace));
    glUniform1i(glGetUniformLocation(m_TerrainShader, "uShadowMap"), 0);
    glUniform3fv(glGetUniformLocation(m_TerrainShader, "uCamPos"), 1, glm::value_ptr(camPos));
    glUniform3fv(glGetUniformLocation(m_TerrainShader, "uLightDir"), 1, glm::value_ptr(lightDir));
    glUniform3fv(glGetUniformLocation(m_TerrainShader, "uLightColor"), 1, glm::value_ptr(lightColor));
    glUniform3fv(glGetUniformLocation(m_TerrainShader, "uFogColor"), 1, glm::value_ptr(fogColor));
    glUniform1f(glGetUniformLocation(m_TerrainShader, "uFogDensity"), settings.fogDensity);
    world.Draw();
    ++drawCalls;

    // Draw animated grass (GPU instanced, per-vertex wind + blade height + player interaction)
    if (world.grass.enabled && !(inDev && devMode->wireframe)) {
        const GLboolean cullWasOn = glIsEnabled(GL_CULL_FACE);
        glDisable(GL_CULL_FACE);
        glUseProgram(m_GrassShader);
        glUniformMatrix4fv(glGetUniformLocation(m_GrassShader, "uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(m_GrassShader, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
        glUniformMatrix4fv(glGetUniformLocation(m_GrassShader, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpace));
        glUniform1i(glGetUniformLocation(m_GrassShader, "uShadowMap"), 0);
        glUniform1i(glGetUniformLocation(m_GrassShader, "uTerrainTex"), 4);
        glUniform1i(glGetUniformLocation(m_GrassShader, "uGrassWindTex"), 5);
        glUniform1f(glGetUniformLocation(m_GrassShader, "uTerrainSize"), world.GetSize());
        glUniform1f(glGetUniformLocation(m_GrassShader, "uTerrainRes"), world.GetResolution());
        glUniform3fv(glGetUniformLocation(m_GrassShader, "uCamPos"), 1, glm::value_ptr(camPos));
        glUniform3fv(glGetUniformLocation(m_GrassShader, "uPlayerPos"), 1, glm::value_ptr(remy.position));
        glUniform1f(glGetUniformLocation(m_GrassShader, "uTime"), static_cast<float>(glfwGetTime()));
        const float maxDist = 0.5f * World::kGrassPatchCells * World::kGrassCellSize - 1.0f;
        glUniform1f(glGetUniformLocation(m_GrassShader, "uDrawDist"), std::min(settings.renderDistance, maxDist));
        glUniform1f(glGetUniformLocation(m_GrassShader, "uCellSize"), World::kGrassCellSize);
        glUniform1i(glGetUniformLocation(m_GrassShader, "uPatchCells"), World::kGrassPatchCells);
        glUniform3fv(glGetUniformLocation(m_GrassShader, "uLightDir"), 1, glm::value_ptr(lightDir));
        glUniform3fv(glGetUniformLocation(m_GrassShader, "uLightColor"), 1, glm::value_ptr(lightColor));
        glUniform3fv(glGetUniformLocation(m_GrassShader, "uFogColor"), 1, glm::value_ptr(fogColor));
        glUniform1f(glGetUniformLocation(m_GrassShader, "uFogDensity"), settings.fogDensity);
        world.BindTerrainData(4);
        world.BindGrassWindData(5);
        glActiveTexture(GL_TEXTURE0);
        world.DrawGrass();
        ++drawCalls;
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        if (cullWasOn) glEnable(GL_CULL_FACE);
    }

    // Static shader state (used by placed objects below)
    glUseProgram(m_StaticShader);
    glUniformMatrix4fv(glGetUniformLocation(m_StaticShader, "uModel"), 1, GL_FALSE, glm::value_ptr(worldModel));
    glUniformMatrix4fv(glGetUniformLocation(m_StaticShader, "uView"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(m_StaticShader, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniformMatrix4fv(glGetUniformLocation(m_StaticShader, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpace));
    glUniform1i(glGetUniformLocation(m_StaticShader, "uShadowMap"), 0);
    glUniform1i(glGetUniformLocation(m_StaticShader, "uUseAlbedoMap"), 0);
    glUniform1i(glGetUniformLocation(m_StaticShader, "uUseOpacityMap"), 0);
    glUniform1i(glGetUniformLocation(m_StaticShader, "uHideHead"), 0);
    glUniform3fv(glGetUniformLocation(m_StaticShader, "uCamPos"), 1, glm::value_ptr(camPos));
    glUniform3fv(glGetUniformLocation(m_StaticShader, "uLightDir"), 1, glm::value_ptr(lightDir));
    glUniform3fv(glGetUniformLocation(m_StaticShader, "uLightColor"), 1, glm::value_ptr(lightColor));
    glUniform3f(glGetUniformLocation(m_StaticShader, "uAlbedo"), 0.24f, 0.44f, 0.18f);
    glUniform4f(glGetUniformLocation(m_StaticShader, "uColorTint"), 1.0f, 1.0f, 1.0f, 1.0f);
    glUniform1f(glGetUniformLocation(m_StaticShader, "uAlphaCutoff"), 0.0f);
    glUniform1f(glGetUniformLocation(m_StaticShader, "uEmissive"), 0.0f);
    glUniform1f(glGetUniformLocation(m_StaticShader, "uMetallic"), 0.0f);
    glUniform1f(glGetUniformLocation(m_StaticShader, "uRoughness"), 0.85f);
    glUniform3fv(glGetUniformLocation(m_StaticShader, "uFogColor"), 1, glm::value_ptr(fogColor));
    glUniform1f(glGetUniformLocation(m_StaticShader, "uFogDensity"), settings.fogDensity);

    // Draw opaque placed objects in world (visible both in F8 Dev Mode and in Gameplay!)
    if (devMode) {
        devMode->DrawOpaquePass(m_StaticShader, drawCalls, triangles);
    }

    // Draw Remy skinned character
    glUseProgram(m_SkinnedShader);
    glUniformMatrix4fv(glGetUniformLocation(m_SkinnedShader, "uModel"), 1, GL_FALSE, glm::value_ptr(remyModel));
    glUniformMatrix4fv(glGetUniformLocation(m_SkinnedShader, "uView"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(m_SkinnedShader, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniformMatrix4fv(glGetUniformLocation(m_SkinnedShader, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpace));
    glUniform1i(glGetUniformLocation(m_SkinnedShader, "uShadowMap"), 0);
    glUniform1i(glGetUniformLocation(m_SkinnedShader, "uUseOpacityMap"), 0);
    glUniform1i(glGetUniformLocation(m_SkinnedShader, "uHideHead"), (!inDev && camera.IsFirstPerson()) ? 1 : 0);
    glUniform4f(glGetUniformLocation(m_SkinnedShader, "uColorTint"), 1.0f, 1.0f, 1.0f, 1.0f);
    glUniform1f(glGetUniformLocation(m_SkinnedShader, "uAlphaCutoff"), 0.15f);
    glUniform1f(glGetUniformLocation(m_SkinnedShader, "uEmissive"), 0.0f);
    glUniform3fv(glGetUniformLocation(m_SkinnedShader, "uCamPos"), 1, glm::value_ptr(camPos));
    glUniform3fv(glGetUniformLocation(m_SkinnedShader, "uLightDir"), 1, glm::value_ptr(lightDir));
    glUniform3fv(glGetUniformLocation(m_SkinnedShader, "uLightColor"), 1, glm::value_ptr(lightColor));
    glUniform3fv(glGetUniformLocation(m_SkinnedShader, "uFogColor"), 1, glm::value_ptr(fogColor));
    glUniform1f(glGetUniformLocation(m_SkinnedShader, "uFogDensity"), settings.fogDensity);

    GLint headMaskLoc = glGetUniformLocation(m_SkinnedShader, "uHeadBoneMask");
    if (headMaskLoc >= 0) {
        glUniform1iv(headMaskLoc, Animator::MAX_BONES, remy.headBoneMask);
    }
    if (!remy.animator.finalBoneMatrices.empty()) {
        glUniformMatrix4fv(
            glGetUniformLocation(m_SkinnedShader, "uBoneMatrices"),
            static_cast<GLsizei>(remy.animator.finalBoneMatrices.size()),
            GL_FALSE,
            glm::value_ptr(remy.animator.finalBoneMatrices[0])
        );
    }
    remy.Draw(m_SkinnedShader);

    if (npcs) {
        npcs->DrawOpaquePass(m_SkinnedShader, remy);
    }

    if (weapon && weaponWorldMat && weapon->equipped) {
        glUseProgram(m_StaticShader);
        weapon->Draw(m_StaticShader, *weaponWorldMat);
        ++drawCalls;
    }

    // Draw semi-transparent placed objects & drag-drop ghost preview
    if (devMode) {
        glUseProgram(m_StaticShader);
        devMode->DrawTransparentPass(m_StaticShader, drawCalls, triangles);
        devMode->lastDrawCalls = drawCalls;
        devMode->lastTriangles = triangles;
    }

    // Restore polygon fill mode before debug lines, post-processing, and ImGui
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    // 2b. Weapon Tracers, Muzzle Flash, Impact Sparks (depth-tested)
    if (weapon && weaponWorldMat) {
        std::vector<DevDebugVertex> fxLines;
        weapon->BuildFxLines(fxLines, *weaponWorldMat);
        if (!fxLines.empty()) {
            FlushDebugLines(proj * view, fxLines, true);
        }
    }

    // 2c. 3D Debug Grid, AABBs, Placement Ring & Gizmos
    if (inDev) {
        std::vector<DevDebugVertex> depthLines;
        std::vector<DevDebugVertex> overlayLines;
        devMode->BuildDebugLines(depthLines, overlayLines, remy);
        glm::mat4 vp = proj * view;
        if (!depthLines.empty())   FlushDebugLines(vp, depthLines, true);
        if (!overlayLines.empty()) FlushDebugLines(vp, overlayLines, false);
    }

    // 3. Post-Process Pass to Default Backbuffer
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, settings.displayWidth, settings.displayHeight);
    glDisable(GL_DEPTH_TEST);

    glUseProgram(m_PostShader);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_HdrColorTex);
    glUniform1i(glGetUniformLocation(m_PostShader, "uScreenTex"), 0);
    glUniform1i(glGetUniformLocation(m_PostShader, "uEnableBloom"), settings.enableBloom ? 1 : 0);

    glBindVertexArray(m_QuadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::CreateDebugBuffer() {
    glGenVertexArrays(1, &m_DebugVAO);
    glGenBuffers(1, &m_DebugVBO);
    glBindVertexArray(m_DebugVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_DebugVBO);
    m_DebugCapacity = 4096;
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_DebugCapacity * sizeof(DevDebugVertex)), nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(DevDebugVertex), (void*)offsetof(DevDebugVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(DevDebugVertex), (void*)offsetof(DevDebugVertex, color));
    glBindVertexArray(0);
}

void Renderer::FlushDebugLines(const glm::mat4& viewProj,
                               const std::vector<DevDebugVertex>& verts,
                               bool depthTest) {
    if (verts.empty()) return;
    glBindBuffer(GL_ARRAY_BUFFER, m_DebugVBO);
    if (verts.size() > m_DebugCapacity) {
        m_DebugCapacity = verts.size() * 2;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_DebugCapacity * sizeof(DevDebugVertex)), nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(verts.size() * sizeof(DevDebugVertex)), verts.data());

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (depthTest) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);

    glUseProgram(m_DebugShader);
    glUniformMatrix4fv(glGetUniformLocation(m_DebugShader, "uViewProj"), 1, GL_FALSE, glm::value_ptr(viewProj));
    glBindVertexArray(m_DebugVAO);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(verts.size()));
    glBindVertexArray(0);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
}

void Renderer::CreateShadowFBO(int res) {
    if (m_ShadowFBO) glDeleteFramebuffers(1, &m_ShadowFBO);
    if (m_ShadowMap) glDeleteTextures(1, &m_ShadowMap);
    m_ShadowRes = res;

    glGenFramebuffers(1, &m_ShadowFBO);
    glGenTextures(1, &m_ShadowMap);
    glBindTexture(GL_TEXTURE_2D, m_ShadowMap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, res, res, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    float border[] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);

    glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_ShadowMap, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::CreateHdrFBO(int w, int h) {
    if (m_HdrFBO) glDeleteFramebuffers(1, &m_HdrFBO);
    if (m_HdrColorTex) glDeleteTextures(1, &m_HdrColorTex);
    if (m_HdrDepthRBO) glDeleteRenderbuffers(1, &m_HdrDepthRBO);

    m_RenderW = w;
    m_RenderH = h;

    glGenFramebuffers(1, &m_HdrFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, m_HdrFBO);

    glGenTextures(1, &m_HdrColorTex);
    glBindTexture(GL_TEXTURE_2D, m_HdrColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_HdrColorTex, 0);

    glGenRenderbuffers(1, &m_HdrDepthRBO);
    glBindRenderbuffer(GL_RENDERBUFFER, m_HdrDepthRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_HdrDepthRBO);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::CreateQuad() {
    float quad[] = {
        -1.0f,  1.0f, 0.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f
    };
    glGenVertexArrays(1, &m_QuadVAO);
    glGenBuffers(1, &m_QuadVBO);
    glBindVertexArray(m_QuadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_QuadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);
}

std::string Renderer::ReadFile(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        std::cerr << "[SHADER] Cannot open file: " << path << "\n";
        return "";
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

GLuint Renderer::LoadShaderProgram(const std::string& vertPath, const std::string& fragPath) {
    std::string vSrc = ReadFile(vertPath);
    std::string fSrc = ReadFile(fragPath);
    if (vSrc.empty() || fSrc.empty()) return 0;

    auto compile = [](GLenum type, const char* src, const std::string& name) -> GLuint {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024];
            glGetShaderInfoLog(s, 1024, nullptr, log);
            std::cerr << "[SHADER ERROR] " << name << ":\n" << log << "\n";
            glDeleteShader(s);
            return 0;
        }
        return s;
    };

    GLuint vs = compile(GL_VERTEX_SHADER, vSrc.c_str(), vertPath);
    GLuint fs = compile(GL_FRAGMENT_SHADER, fSrc.c_str(), fragPath);
    if (!vs || !fs) return 0;

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, 1024, nullptr, log);
        std::cerr << "[LINK ERROR] " << vertPath << " + " << fragPath << ":\n" << log << "\n";
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

void Renderer::Shutdown() {
    glDeleteProgram(m_SkinnedShader);
    glDeleteProgram(m_StaticShader);
    glDeleteProgram(m_ShadowShader);
    glDeleteProgram(m_PostShader);
    glDeleteProgram(m_DebugShader);
    glDeleteProgram(m_TerrainShader);
    glDeleteProgram(m_GrassShader);
    glDeleteFramebuffers(1, &m_ShadowFBO);
    glDeleteTextures(1, &m_ShadowMap);
    glDeleteFramebuffers(1, &m_HdrFBO);
    glDeleteTextures(1, &m_HdrColorTex);
    glDeleteRenderbuffers(1, &m_HdrDepthRBO);
    glDeleteVertexArrays(1, &m_QuadVAO);
    glDeleteBuffers(1, &m_QuadVBO);
    glDeleteVertexArrays(1, &m_DebugVAO);
    glDeleteBuffers(1, &m_DebugVBO);
}