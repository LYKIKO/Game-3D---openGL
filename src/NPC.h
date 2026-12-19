// src/NPC.h
#pragma once
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include "Animation.h"
#include "Character.h"

class World;
class DeveloperMode;

struct NPC {
    int id = 0;
    std::string label;
    glm::vec3 spawnPos = glm::vec3(0.0f);
    glm::vec3 position = glm::vec3(0.0f);
    glm::vec3 walkTarget = glm::vec3(0.0f);
    float yaw = 0.0f;
    float walkSpeed = 2.0f;
    float patrolRadius = 11.0f;
    float waitTimer = 0.0f;
    float hp = 100.0f;
    float maxHp = 100.0f;
    bool alive = true;
    float respawnTimer = 0.0f;
    float respawnDelay = 4.0f;
    float hitFlashTimer = 0.0f;
    bool walking = false;
    glm::vec3 baseTint = glm::vec3(1.0f, 0.58f, 0.48f);
    Animator animator;
};

struct NpcHudMarker {
    glm::vec3 worldPos;
    float hpRatio = 1.0f;
    float distance = 0.0f;
    bool hitFlash = false;
};

class NPCManager {
public:
    std::vector<NPC> npcs;

    void Init(Character& templateChar, const World& world, const glm::vec3& playerPos, float playerYawDeg);
    void Update(float dt, const World& world, const DeveloperMode* devMode, Character& templateChar);

    // Returns index of closest alive NPC hit, or -1
    int RaycastNPCs(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                    const Character& templateChar, float& outT, glm::vec3& outHit,
                    glm::vec3& outNormal, bool& outHeadshot) const;

    // Applies damage to NPC[index]; returns true if killed
    bool ApplyDamage(int index, float damage);

    void DrawShadowPass(GLuint shadowShader, const Character& templateChar) const;
    void DrawOpaquePass(GLuint skinnedShader, const Character& templateChar) const;
    void BuildHudMarkers(std::vector<NpcHudMarker>& out, const glm::vec3& camPos,
                         const Character& templateChar) const;

private:
    unsigned int m_RngState = 1337u;
    float NextRand01();
    void PickNewWaypoint(NPC& npc, const World& world);
};
