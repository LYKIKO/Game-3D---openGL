// src/NPC.cpp
#include "NPC.h"
#include "World.h"
#include "DeveloperMode.h"
#include "Collision.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
float ShortestAngleDeg(float from, float to) {
    float diff = std::fmod(to - from, 360.0f);
    if (diff > 180.0f) diff -= 360.0f;
    if (diff < -180.0f) diff += 360.0f;
    return diff;
}
} // namespace

float NPCManager::NextRand01() {
    // Simple deterministic xorshift32 for reliable patrol waypoints
    m_RngState ^= m_RngState << 13;
    m_RngState ^= m_RngState >> 17;
    m_RngState ^= m_RngState << 5;
    return static_cast<float>(m_RngState & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

void NPCManager::PickNewWaypoint(NPC& npc, const World& world) {
    float angle = NextRand01() * 6.2831853f;
    float dist = (0.35f + 0.65f * NextRand01()) * npc.patrolRadius;
    float halfBound = world.GetSize() * 0.45f;
    float tx = glm::clamp(npc.spawnPos.x + std::cos(angle) * dist, -halfBound, halfBound);
    float tz = glm::clamp(npc.spawnPos.z + std::sin(angle) * dist, -halfBound, halfBound);
    npc.walkTarget = glm::vec3(tx, world.HeightAt(tx, tz), tz);
}

void NPCManager::Init(Character& templateChar, const World& world, const glm::vec3& playerPos, float playerYawDeg) {
    npcs.clear();
    float rad = glm::radians(playerYawDeg);
    glm::vec3 fwd(std::sin(rad), 0.0f, std::cos(rad));
    glm::vec3 right = glm::cross(fwd, glm::vec3(0.0f, 1.0f, 0.0f));

    struct SpawnSpec {
        float forwardDist;
        float sideDist;
        float patrolR;
        float speed;
        glm::vec3 tint;
        const char* name;
    };
    const SpawnSpec specs[] = {
        { 14.0f, -4.5f, 9.0f,  1.85f, glm::vec3(1.00f, 0.56f, 0.46f), "Target A" },
        { 19.0f,  4.0f, 11.0f, 2.15f, glm::vec3(1.00f, 0.72f, 0.36f), "Target B" },
        { 26.0f, -1.0f, 13.0f, 2.40f, glm::vec3(0.95f, 0.46f, 0.52f), "Target C" },
        { 16.0f,  8.5f, 10.0f, 1.75f, glm::vec3(0.68f, 0.85f, 1.00f), "Target D" },
    };

    AnimationClip* walkClip = templateChar.GetClip(AnimState::Walk);
    AnimationClip* idleClip = templateChar.GetClip(AnimState::Idle);

    for (int i = 0; i < 4; ++i) {
        NPC npc;
        npc.id = i + 1;
        npc.label = specs[i].name;
        glm::vec3 p = playerPos + fwd * specs[i].forwardDist + right * specs[i].sideDist;
        p.y = world.HeightAt(p.x, p.z);
        npc.spawnPos = p;
        npc.position = p;
        npc.yaw = std::fmod(playerYawDeg + 180.0f + i * 35.0f, 360.0f);
        npc.patrolRadius = specs[i].patrolR;
        npc.walkSpeed = specs[i].speed;
        npc.baseTint = specs[i].tint;
        npc.hp = npc.maxHp = 100.0f;
        npc.alive = true;
        npc.respawnDelay = 4.0f;
        npc.walking = true;

        npc.animator.SetSkeleton(templateChar.GetRootNode(), &templateChar.boneInfoMap, templateChar.GetGlobalInverse());
        if (walkClip) {
            npc.animator.Play(walkClip, true, 0.90f + 0.15f * NextRand01());
        } else if (idleClip) {
            npc.animator.Play(idleClip, true, 1.0f);
        }

        PickNewWaypoint(npc, world);
        npcs.push_back(std::move(npc));
    }

    std::cout << "[NPC] Spawned " << npcs.size() << " test target NPCs.\n";
}

void NPCManager::Update(float dt, const World& world, const DeveloperMode* devMode, Character& templateChar) {
    AnimationClip* walkClip = templateChar.GetClip(AnimState::Walk);
    AnimationClip* idleClip = templateChar.GetClip(AnimState::Idle);

    for (auto& npc : npcs) {
        if (npc.hitFlashTimer > 0.0f) {
            npc.hitFlashTimer = std::max(0.0f, npc.hitFlashTimer - dt);
        }

        if (!npc.alive) {
            npc.respawnTimer -= dt;
            if (npc.respawnTimer <= 0.0f) {
                npc.alive = true;
                npc.hp = npc.maxHp;
                npc.position = npc.spawnPos;
                npc.position.y = world.HeightAt(npc.position.x, npc.position.z);
                npc.waitTimer = 0.0f;
                npc.walking = true;
                npc.hitFlashTimer = 0.0f;
                PickNewWaypoint(npc, world);
                if (walkClip) npc.animator.Play(walkClip, true, 1.0f);
            }
            continue;
        }

        if (npc.waitTimer > 0.0f) {
            npc.waitTimer -= dt;
            if (npc.walking) {
                npc.walking = false;
                if (idleClip) npc.animator.CrossFadeTo(idleClip, 0.18f, true, 1.0f);
            }
            if (npc.waitTimer <= 0.0f) {
                PickNewWaypoint(npc, world);
                npc.walking = true;
                if (walkClip) npc.animator.CrossFadeTo(walkClip, 0.18f, true, 1.0f);
            }
        } else {
            glm::vec3 toTarget(npc.walkTarget.x - npc.position.x, 0.0f, npc.walkTarget.z - npc.position.z);
            float dist = glm::length(toTarget);
            if (dist < 0.75f) {
                npc.waitTimer = 0.9f + 1.4f * NextRand01();
                npc.walking = false;
                if (idleClip) npc.animator.CrossFadeTo(idleClip, 0.18f, true, 1.0f);
            } else {
                glm::vec3 dir = toTarget / dist;
                float targetYaw = glm::degrees(std::atan2(dir.x, dir.z));
                float deltaYaw = ShortestAngleDeg(npc.yaw, targetYaw);
                npc.yaw += deltaYaw * glm::clamp(dt * 6.0f, 0.0f, 1.0f);
                npc.yaw = std::fmod(npc.yaw, 360.0f);
                if (npc.yaw < 0.0f) npc.yaw += 360.0f;

                glm::vec3 vel = dir * npc.walkSpeed;
                glm::vec3 prevPos = npc.position;
                npc.position += vel * dt;
                npc.position.y = world.HeightAt(npc.position.x, npc.position.z);

                if (devMode) {
                    bool grounded = true;
                    glm::vec3 colVel = vel;
                    devMode->ResolveCharacterCollision(npc.position, colVel, templateChar.hitbox.radius, templateChar.hitbox.height, grounded);
                    npc.position.y = world.HeightAt(npc.position.x, npc.position.z);
                }

                // If blocked by an obstacle, pick a fresh patrol target
                if (glm::length(glm::vec2(npc.position.x - prevPos.x, npc.position.z - prevPos.z)) < npc.walkSpeed * dt * 0.2f) {
                    PickNewWaypoint(npc, world);
                }

                if (!npc.walking) {
                    npc.walking = true;
                    if (walkClip) npc.animator.CrossFadeTo(walkClip, 0.16f, true, 1.0f);
                }
            }
        }

        npc.animator.Update(dt);
    }
}

int NPCManager::RaycastNPCs(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                            const Character& templateChar, float& outT, glm::vec3& outHit,
                            glm::vec3& outNormal, bool& outHeadshot) const {
    glm::vec3 nDir = glm::length(dir) > 1e-6f ? glm::normalize(dir) : glm::vec3(0.0f, 0.0f, -1.0f);
    float bestT = maxDist;
    int bestIdx = -1;
    bool bestHead = false;
    glm::vec3 bestNormal(0.0f, 1.0f, 0.0f);

    const float bodyR = std::max(0.32f, templateChar.hitbox.radius * 1.15f);
    const float headR = 0.20f;
    const float h = std::max(1.5f, templateChar.characterHeight);

    for (size_t i = 0; i < npcs.size(); ++i) {
        const NPC& npc = npcs[i];
        if (!npc.alive) continue;

        // Head sphere first (generous, responsive headshot feel)
        glm::vec3 headCenter = npc.position + glm::vec3(0.0f, h * 0.90f, 0.0f);
        float tHead = 0.0f;
        if (Collision::RayVsSphere(origin, nDir, bestT, headCenter, headR, tHead) && tHead < bestT) {
            bestT = tHead;
            bestIdx = static_cast<int>(i);
            bestHead = true;
            bestNormal = glm::normalize((origin + nDir * tHead) - headCenter);
            continue;
        }

        // Body sphere chain approximating torso + pelvis + legs
        const float bodyFractions[] = { 0.22f, 0.45f, 0.68f };
        for (float frac : bodyFractions) {
            glm::vec3 c = npc.position + glm::vec3(0.0f, h * frac, 0.0f);
            float tBody = 0.0f;
            if (Collision::RayVsSphere(origin, nDir, bestT, c, bodyR, tBody) && tBody < bestT) {
                bestT = tBody;
                bestIdx = static_cast<int>(i);
                bestHead = false;
                bestNormal = glm::normalize((origin + nDir * tBody) - c);
            }
        }
    }

    if (bestIdx >= 0) {
        outT = bestT;
        outHit = origin + nDir * bestT;
        outNormal = bestNormal;
        outHeadshot = bestHead;
    }
    return bestIdx;
}

bool NPCManager::ApplyDamage(int index, float damage) {
    if (index < 0 || index >= static_cast<int>(npcs.size())) return false;
    NPC& npc = npcs[index];
    if (!npc.alive) return false;

    npc.hp -= damage;
    npc.hitFlashTimer = 0.14f;
    if (npc.hp <= 0.0f) {
        npc.hp = 0.0f;
        npc.alive = false;
        npc.respawnTimer = npc.respawnDelay;
        return true;
    }
    return false;
}

void NPCManager::DrawShadowPass(GLuint shadowShader, const Character& templateChar) const {
    GLint locUseSkin = glGetUniformLocation(shadowShader, "uUseSkinning");
    GLint locBones   = glGetUniformLocation(shadowShader, "uBoneMatrices");
    GLint locModel   = glGetUniformLocation(shadowShader, "uModel");

    glUniform1i(locUseSkin, 1);
    for (const auto& npc : npcs) {
        if (!npc.alive) continue;
        glm::mat4 model = glm::translate(glm::mat4(1.0f), npc.position + glm::vec3(0.0f, templateChar.groundOffsetY, 0.0f));
        model = glm::rotate(model, glm::radians(npc.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::scale(model, glm::vec3(templateChar.autoScale));

        if (!npc.animator.finalBoneMatrices.empty()) {
            glUniformMatrix4fv(locBones, static_cast<GLsizei>(npc.animator.finalBoneMatrices.size()),
                               GL_FALSE, glm::value_ptr(npc.animator.finalBoneMatrices[0]));
        }
        glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(model));
        templateChar.DrawDepth();
    }
}

void NPCManager::DrawOpaquePass(GLuint skinnedShader, const Character& templateChar) const {
    GLint locModel    = glGetUniformLocation(skinnedShader, "uModel");
    GLint locBones    = glGetUniformLocation(skinnedShader, "uBoneMatrices");
    GLint locTint     = glGetUniformLocation(skinnedShader, "uColorTint");
    GLint locEmissive = glGetUniformLocation(skinnedShader, "uEmissive");
    GLint locHideHead = glGetUniformLocation(skinnedShader, "uHideHead");

    glUniform1i(locHideHead, 0); // Always render NPC heads, even in player 1P mode!

    for (const auto& npc : npcs) {
        if (!npc.alive) continue;
        glm::mat4 model = glm::translate(glm::mat4(1.0f), npc.position + glm::vec3(0.0f, templateChar.groundOffsetY, 0.0f));
        model = glm::rotate(model, glm::radians(npc.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::scale(model, glm::vec3(templateChar.autoScale));

        bool flash = npc.hitFlashTimer > 0.0f;
        glm::vec3 tint = flash ? glm::vec3(1.0f, 0.25f, 0.22f) : npc.baseTint;
        glUniform4f(locTint, tint.r, tint.g, tint.b, 1.0f);
        glUniform1f(locEmissive, flash ? 0.85f : 0.0f);
        glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(model));
        if (!npc.animator.finalBoneMatrices.empty()) {
            glUniformMatrix4fv(locBones, static_cast<GLsizei>(npc.animator.finalBoneMatrices.size()),
                               GL_FALSE, glm::value_ptr(npc.animator.finalBoneMatrices[0]));
        }
        templateChar.Draw(skinnedShader);
    }

    glUniform4f(locTint, 1.0f, 1.0f, 1.0f, 1.0f);
    glUniform1f(locEmissive, 0.0f);
}

void NPCManager::BuildHudMarkers(std::vector<NpcHudMarker>& out, const glm::vec3& camPos,
                                 const Character& templateChar) const {
    out.clear();
    const float h = std::max(1.5f, templateChar.characterHeight);
    for (const auto& npc : npcs) {
        if (!npc.alive) continue;
        glm::vec3 wp = npc.position + glm::vec3(0.0f, h + 0.28f, 0.0f);
        NpcHudMarker m;
        m.worldPos = wp;
        m.hpRatio = glm::clamp(npc.hp / std::max(1.0f, npc.maxHp), 0.0f, 1.0f);
        m.distance = glm::length(wp - camPos);
        m.hitFlash = npc.hitFlashTimer > 0.0f;
        out.push_back(m);
    }
}
