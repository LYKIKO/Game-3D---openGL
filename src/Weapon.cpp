// src/Weapon.cpp
#include "Weapon.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/config.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {
glm::mat4 ToGlm(const aiMatrix4x4& m) {
    glm::mat4 r;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            r[col][row] = m[row][col];
    return r;
}

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

void PushLine(std::vector<DevDebugVertex>& out, const glm::vec3& a, const glm::vec3& b, const glm::vec4& col) {
    out.push_back({ a, col });
    out.push_back({ b, col });
}

void ApplyAkMaterial(const std::string& matName, WeaponMesh& out) {
    std::string lower = ToLower(matName);
    if (lower.find("wood") != std::string::npos) {
        out.albedo = glm::vec3(0.42f, 0.21f, 0.09f);
        out.roughness = 0.56f;
        out.metallic = 0.02f;
    } else if (lower.find("material.012") != std::string::npos || lower.find("bak") != std::string::npos) {
        out.albedo = glm::vec3(0.56f, 0.22f, 0.07f);
        out.roughness = 0.44f;
        out.metallic = 0.06f;
    } else if (lower.find("glass") != std::string::npos) {
        out.albedo = glm::vec3(0.05f, 0.07f, 0.09f);
        out.roughness = 0.10f;
        out.metallic = 0.20f;
    } else {
        out.albedo = glm::vec3(0.15f, 0.16f, 0.18f);
        out.roughness = 0.36f;
        out.metallic = 0.88f;
    }
}

glm::mat3 BuildBasisFromForward(const glm::vec3& forwardDir) {
    glm::vec3 f = glm::length(forwardDir) > 1e-5f ? glm::normalize(forwardDir) : glm::vec3(0.0f, 0.0f, -1.0f);
    glm::vec3 zAxis = -f; // Local +Z points back toward stock
    glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
    if (std::abs(glm::dot(zAxis, worldUp)) > 0.96f) worldUp = glm::vec3(0.0f, 0.0f, 1.0f);
    glm::vec3 xAxis = glm::normalize(glm::cross(worldUp, zAxis));
    glm::vec3 yAxis = glm::normalize(glm::cross(zAxis, xAxis));
    return glm::mat3(xAxis, yAxis, zAxis);
}
} // namespace

void Weapon::BuildProceduralGunshotWav() {
    constexpr uint32_t sampleRate = 22050;
    constexpr float duration = 0.22f;
    const uint32_t numSamples = static_cast<uint32_t>(sampleRate * duration);
    const uint32_t dataBytes = numSamples * 2;
    const uint32_t fileBytes = 44 + dataBytes;

    m_GunshotWav.resize(fileBytes);
    auto writeU32 = [&](size_t off, uint32_t v) {
        m_GunshotWav[off + 0] = static_cast<unsigned char>(v & 0xFF);
        m_GunshotWav[off + 1] = static_cast<unsigned char>((v >> 8) & 0xFF);
        m_GunshotWav[off + 2] = static_cast<unsigned char>((v >> 16) & 0xFF);
        m_GunshotWav[off + 3] = static_cast<unsigned char>((v >> 24) & 0xFF);
    };
    auto writeU16 = [&](size_t off, uint16_t v) {
        m_GunshotWav[off + 0] = static_cast<unsigned char>(v & 0xFF);
        m_GunshotWav[off + 1] = static_cast<unsigned char>((v >> 8) & 0xFF);
    };

    const char riff[4] = { 'R', 'I', 'F', 'F' };
    const char wave[4] = { 'W', 'A', 'V', 'E' };
    const char fmt[4]  = { 'f', 'm', 't', ' ' };
    const char data[4] = { 'd', 'a', 't', 'a' };
    std::copy(riff, riff + 4, m_GunshotWav.begin() + 0);
    writeU32(4, fileBytes - 8);
    std::copy(wave, wave + 4, m_GunshotWav.begin() + 8);
    std::copy(fmt, fmt + 4, m_GunshotWav.begin() + 12);
    writeU32(16, 16);
    writeU16(20, 1);
    writeU16(22, 1);
    writeU32(24, sampleRate);
    writeU32(28, sampleRate * 2);
    writeU16(32, 2);
    writeU16(34, 16);
    std::copy(data, data + 4, m_GunshotWav.begin() + 36);
    writeU32(40, dataBytes);

    std::mt19937 rng(74074);
    std::uniform_real_distribution<float> uni(-1.0f, 1.0f);
    float lp = 0.0f;
    for (uint32_t i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(sampleRate);
        float noise = uni(rng);
        float cutoff = 0.14f + 0.75f * std::exp(-t * 28.0f);
        lp += cutoff * (noise - lp);

        float crackEnv = std::exp(-t * 58.0f);
        float bodyEnv  = std::exp(-t * 17.0f);
        float thumpFreq = 165.0f * std::exp(-t * 18.0f) + 52.0f;
        float thump = std::sin(2.0f * 3.14159265f * thumpFreq * t) * std::exp(-t * 32.0f);

        float sample = (noise * crackEnv * 0.65f + lp * bodyEnv * 0.70f + thump * 0.55f);
        sample = std::tanh(sample * 1.45f) * 0.78f;

        int16_t pcm = static_cast<int16_t>(std::clamp(sample * 32767.0f, -32768.0f, 32767.0f));
        writeU16(44 + i * 2, static_cast<uint16_t>(pcm));
    }
}

bool Weapon::Load(const std::string& fbxPath) {
    Destroy();
    BuildProceduralGunshotWav();

    Assimp::Importer importer;
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
    const aiScene* scene = importer.ReadFile(
        fbxPath,
        aiProcess_Triangulate | aiProcess_GenSmoothNormals
    );
    if (!scene || !scene->mRootNode) {
        std::cerr << "[WEAPON] Failed to load '" << fbxPath << "': " << importer.GetErrorString() << "\n";
        return false;
    }

    const std::unordered_set<std::string> keepNodes = {
        "AK-74_body",
        "AK-74_wooden_stock",
        "AK-74_grip.001",
        "side_rail",
        "AK-74_wooden_furniture",
        "AK-74_bak_mag30"
    };

    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        glm::vec2 uv;
    };

    glm::vec3 totalMin(1e9f), totalMax(-1e9f);
    glm::vec3 gripMin(1e9f), gripMax(-1e9f);       bool hasGrip = false;
    glm::vec3 hguardMin(1e9f), hguardMax(-1e9f);   bool hasHguard = false;
    glm::vec3 bodyMin(1e9f), bodyMax(-1e9f);       bool hasBody = false;

    std::function<void(const aiNode*, const glm::mat4&)> walk = [&](const aiNode* node, const glm::mat4& parent) {
        glm::mat4 global = parent * ToGlm(node->mTransformation);
        std::string nodeName = node->mName.C_Str();
        if (keepNodes.count(nodeName)) {
            glm::mat3 normalMat = glm::transpose(glm::inverse(glm::mat3(global)));
            for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
                const aiMesh* m = scene->mMeshes[node->mMeshes[i]];
                if (!m || m->mNumVertices == 0 || m->mNumFaces == 0) continue;

                std::vector<Vertex> verts(m->mNumVertices);
                for (unsigned int v = 0; v < m->mNumVertices; ++v) {
                    glm::vec4 wp = global * glm::vec4(m->mVertices[v].x, m->mVertices[v].y, m->mVertices[v].z, 1.0f);
                    glm::vec3 p(wp);
                    verts[v].pos = p;
                    totalMin = glm::min(totalMin, p);
                    totalMax = glm::max(totalMax, p);

                    if (nodeName == "AK-74_grip.001") {
                        gripMin = glm::min(gripMin, p); gripMax = glm::max(gripMax, p); hasGrip = true;
                    } else if (nodeName == "AK-74_wooden_furniture") {
                        hguardMin = glm::min(hguardMin, p); hguardMax = glm::max(hguardMax, p); hasHguard = true;
                    } else if (nodeName == "AK-74_body") {
                        bodyMin = glm::min(bodyMin, p); bodyMax = glm::max(bodyMax, p); hasBody = true;
                    }

                    glm::vec3 n = m->HasNormals()
                        ? glm::vec3(m->mNormals[v].x, m->mNormals[v].y, m->mNormals[v].z)
                        : glm::vec3(0.0f, 1.0f, 0.0f);
                    verts[v].normal = glm::length(normalMat * n) > 1e-6f ? glm::normalize(normalMat * n) : glm::vec3(0, 1, 0);
                    verts[v].uv = m->mTextureCoords[0]
                        ? glm::vec2(m->mTextureCoords[0][v].x, m->mTextureCoords[0][v].y)
                        : glm::vec2(0.0f);
                }

                std::vector<unsigned int> indices;
                indices.reserve(static_cast<size_t>(m->mNumFaces) * 3);
                for (unsigned int f = 0; f < m->mNumFaces; ++f) {
                    for (unsigned int j = 0; j < m->mFaces[f].mNumIndices; ++j) {
                        indices.push_back(m->mFaces[f].mIndices[j]);
                    }
                }

                WeaponMesh wm;
                wm.indexCount = static_cast<GLsizei>(indices.size());
                if (scene->HasMaterials() && m->mMaterialIndex < scene->mNumMaterials) {
                    aiString matName;
                    scene->mMaterials[m->mMaterialIndex]->Get(AI_MATKEY_NAME, matName);
                    ApplyAkMaterial(matName.C_Str(), wm);
                }

                glGenVertexArrays(1, &wm.VAO);
                glGenBuffers(1, &wm.VBO);
                glGenBuffers(1, &wm.EBO);

                glBindVertexArray(wm.VAO);
                glBindBuffer(GL_ARRAY_BUFFER, wm.VBO);
                glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(Vertex), verts.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, wm.EBO);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
                glEnableVertexAttribArray(1);
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));
                glEnableVertexAttribArray(2);
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, uv));
                glBindVertexArray(0);

                m_Meshes.push_back(wm);
            }
        }
        for (unsigned int c = 0; c < node->mNumChildren; ++c) {
            walk(node->mChildren[c], global);
        }
    };

    walk(scene->mRootNode, glm::mat4(1.0f));
    m_Loaded = !m_Meshes.empty();

    if (m_Loaded) {
        if (hasGrip) {
            // Exact upper-middle palm grip position on the pistol grip
            m_RawGripPos = glm::vec3(
                0.5f * (gripMin.x + gripMax.x),
                glm::mix(gripMin.y, gripMax.y, 0.58f),
                glm::mix(gripMin.z, gripMax.z, 0.52f)
            );
        }
        if (hasHguard) {
            // Lower wooden handguard cradle where the left palm rests
            m_RawHandguardPos = glm::vec3(
                0.5f * (hguardMin.x + hguardMax.x),
                glm::mix(hguardMin.y, hguardMax.y, 0.16f),
                0.5f * (hguardMin.z + hguardMax.z)
            );
        }
        if (hasBody) {
            // Barrel muzzle tip aligned cleanly with bore axis
            m_RawMuzzlePos = glm::vec3(
                0.0f,
                glm::mix(bodyMin.y, bodyMax.y, 0.69f),
                bodyMin.z
            );
        }
        m_RawGripSpan = std::max(5.0f, glm::length(m_RawHandguardPos - m_RawGripPos));
        std::cout << "[WEAPON] Loaded AK-74 from '" << fbxPath << "' (" << m_Meshes.size()
                  << " parts, rawGripSpan=" << m_RawGripSpan
                  << ", totalLen=" << (totalMax.z - totalMin.z) * modelScale << " m)\n";
    } else {
        std::cerr << "[WEAPON] No matching AK-74 nodes found in '" << fbxPath << "'.\n";
    }
    return m_Loaded;
}

void Weapon::AutoFitToHandSpan(float handSpanMeters) {
    if (m_RawGripSpan <= 1.0f || handSpanMeters <= 0.12f) return;
    modelScale = glm::clamp(handSpanMeters / m_RawGripSpan, 0.0085f, 0.0135f);
    std::cout << "[WEAPON] Auto-fit AK-74 scale=" << modelScale
              << " (handSpan=" << handSpanMeters << " m, rawGripSpan=" << m_RawGripSpan << " cm)\n";
}

void Weapon::Destroy() {
    for (auto& m : m_Meshes) {
        glDeleteVertexArrays(1, &m.VAO);
        glDeleteBuffers(1, &m.VBO);
        glDeleteBuffers(1, &m.EBO);
    }
    m_Meshes.clear();
    m_Tracers.clear();
    m_Sparks.clear();
    m_Loaded = false;
    m_HasSmoothedXform = false;
}

void Weapon::ToggleEquip() {
    equipped = !equipped;
    m_HasSmoothedXform = false;
    if (!equipped) {
        reloading = false;
        reloadTimer = 0.0f;
    }
}

void Weapon::ToggleFireMode() {
    spec.automatic = !spec.automatic;
}

void Weapon::StartReload() {
    if (!equipped || reloading || ammoInMag >= spec.magSize) return;
    reloading = true;
    reloadTimer = spec.reloadTime;
}

void Weapon::Update(float dt) {
    if (fireCooldown > 0.0f) fireCooldown = std::max(0.0f, fireCooldown - dt);
    if (muzzleFlashTimer > 0.0f) muzzleFlashTimer = std::max(0.0f, muzzleFlashTimer - dt);
    if (hitMarkerTimer > 0.0f) hitMarkerTimer = std::max(0.0f, hitMarkerTimer - dt);
    kickBack *= std::exp(-18.0f * dt);
    if (kickBack < 0.0005f) kickBack = 0.0f;

    if (reloading) {
        reloadTimer -= dt;
        if (reloadTimer <= 0.0f) {
            reloading = false;
            reloadTimer = 0.0f;
            ammoInMag = spec.magSize;
        }
    }

    for (auto it = m_Tracers.begin(); it != m_Tracers.end();) {
        it->life -= dt;
        if (it->life <= 0.0f) it = m_Tracers.erase(it);
        else ++it;
    }
    for (auto it = m_Sparks.begin(); it != m_Sparks.end();) {
        it->life -= dt;
        if (it->life <= 0.0f) it = m_Sparks.erase(it);
        else ++it;
    }
}

glm::mat4 Weapon::ComputeWorldMatrix(float dt, const glm::vec3& charPos, float charYawDeg, float charHeight,
                                     const HandGripWorld& hands, bool isAiming,
                                     const glm::vec3& aimTarget, float aimBlend) {
    float yawRad = glm::radians(charYawDeg);
    glm::vec3 charFwd(std::sin(yawRad), 0.0f, std::cos(yawRad));
    glm::vec3 charRight = glm::cross(charFwd, glm::vec3(0.0f, 1.0f, 0.0f));

    // 1. Anchor pistol grip directly in Remy's right palm
    glm::vec3 targetGripPos = hands.hasRight
        ? hands.rightGrip
        : (charPos + glm::vec3(0.0f, charHeight * 0.72f, 0.0f) + charRight * 0.16f + charFwd * 0.22f);

    // 2. Compute exact two-hand rifle direction (right pistol grip -> left handguard palm)
    glm::vec3 handDir = charFwd;
    bool validTwoHand = false;
    if (hands.hasRight && hands.hasLeft) {
        glm::vec3 v = hands.leftHandguard - hands.rightGrip;
        float d = glm::length(v);
        if (d > 0.14f && d < 0.70f) {
            handDir = v / d;
            validTwoHand = true;
        }
    }

    // 3. When aiming/firing, smoothly blend the two-hand direction with the exact crosshair ray
    glm::vec3 targetDir = handDir;
    if (isAiming || aimBlend > 0.02f) {
        glm::vec3 toTarget = aimTarget - targetGripPos;
        if (glm::length(toTarget) > 0.8f) {
            glm::vec3 aimDir = glm::normalize(toTarget);
            float blend = validTwoHand ? (isAiming ? 0.65f : aimBlend * 0.65f) : (isAiming ? 0.92f : aimBlend * 0.92f);
            targetDir = glm::normalize(glm::mix(handDir, aimDir, blend));
        }
    } else if (!validTwoHand) {
        targetDir = charFwd;
    }

    // 4. Exact rotation aligning raw (m_RawGripPos -> m_RawHandguardPos) to world targetDir, keeping sights upright (+Y)
    glm::vec3 rawGripToHguard = glm::normalize(m_RawHandguardPos - m_RawGripPos);
    glm::mat3 rawBasis   = BuildBasisFromForward(rawGripToHguard);
    glm::mat3 worldBasis = BuildBasisFromForward(targetDir);
    glm::mat3 rotMat     = worldBasis * glm::transpose(rawBasis);
    glm::quat targetRot  = glm::normalize(glm::quat_cast(rotMat));

    // 5. Frame-independent smoothing so weapon transitions between idle/aim/fire/walk/run seamlessly
    if (!m_HasSmoothedXform || dt <= 0.0f) {
        m_SmoothedPos = targetGripPos;
        m_SmoothedRot = targetRot;
        m_HasSmoothedXform = true;
    } else {
        float posAlpha = 1.0f - std::exp(-28.0f * dt);
        float rotAlpha = 1.0f - std::exp(-22.0f * dt);
        m_SmoothedPos = glm::mix(m_SmoothedPos, targetGripPos, posAlpha);
        glm::quat q1 = targetRot;
        if (glm::dot(m_SmoothedRot, q1) < 0.0f) q1 = -q1;
        m_SmoothedRot = glm::normalize(glm::slerp(m_SmoothedRot, q1, rotAlpha));
    }

    // 6. Apply snappy visual recoil kickback along the rifle's barrel axis (+Z backward toward shoulder)
    glm::mat4 rot = glm::mat4_cast(m_SmoothedRot);
    glm::vec3 backAxis = glm::normalize(glm::vec3(rot[2]));
    glm::vec3 upAxis   = glm::normalize(glm::vec3(rot[1]));
    glm::vec3 finalPos = m_SmoothedPos + backAxis * kickBack + upAxis * (kickBack * 0.16f);

    glm::mat4 model = glm::translate(glm::mat4(1.0f), finalPos) * rot;
    // Slight upward muzzle climb on firing
    model = glm::rotate(model, glm::radians(kickBack * 75.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    model = glm::scale(model, glm::vec3(modelScale));
    // Shift raw mesh so m_RawGripPos sits EXACTLY at Remy's right palm
    model = glm::translate(model, -m_RawGripPos);
    return model;
}

glm::vec3 Weapon::GetMuzzleWorldPos(const glm::mat4& weaponWorldMat) const {
    return glm::vec3(weaponWorldMat * glm::vec4(m_RawMuzzlePos, 1.0f));
}

bool Weapon::CanFire(bool triggerHeld, bool triggerJustPressed) const {
    if (!equipped || reloading || fireCooldown > 0.0f || ammoInMag <= 0) return false;
    return spec.automatic ? triggerHeld : triggerJustPressed;
}

void Weapon::OnFired(const glm::vec3& muzzlePos, const glm::vec3& hitPos,
                     const glm::vec3& hitNormal, bool hitNpc, bool isHeadshot, bool killedNpc) {
    --ammoInMag;
    fireCooldown = 60.0f / std::max(60.0f, spec.fireRateRpm);
    muzzleFlashTimer = 0.048f;
    kickBack = 0.048f;

    BulletTracer tr;
    tr.start = muzzlePos;
    tr.end = hitPos;
    tr.life = tr.maxLife = 0.095f;
    tr.hitNpc = hitNpc;
    m_Tracers.push_back(tr);

    ImpactSpark sp;
    sp.pos = hitPos;
    sp.normal = glm::length(hitNormal) > 0.01f ? glm::normalize(hitNormal) : glm::vec3(0.0f, 1.0f, 0.0f);
    sp.life = sp.maxLife = hitNpc ? 0.28f : 0.18f;
    sp.isBlood = hitNpc;
    m_Sparks.push_back(sp);

    if (hitNpc) {
        hitMarkerTimer = killedNpc ? 0.26f : 0.16f;
        hitMarkerHeadshot = isHeadshot || killedNpc;
        if (killedNpc) ++kills;
    }

    PlayGunshotSound();

    if (ammoInMag <= 0) {
        StartReload();
    }
}

void Weapon::PlayGunshotSound() const {
#ifdef _WIN32
    if (!m_GunshotWav.empty()) {
        PlaySoundA(reinterpret_cast<LPCSTR>(m_GunshotWav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
#endif
}

void Weapon::Draw(GLuint staticShader, const glm::mat4& worldMat) const {
    if (!equipped || !m_Loaded) return;
    glUniformMatrix4fv(glGetUniformLocation(staticShader, "uModel"), 1, GL_FALSE, glm::value_ptr(worldMat));
    glUniform1i(glGetUniformLocation(staticShader, "uUseAlbedoMap"), 0);
    glUniform1i(glGetUniformLocation(staticShader, "uUseOpacityMap"), 0);
    glUniform4f(glGetUniformLocation(staticShader, "uColorTint"), 1.0f, 1.0f, 1.0f, 1.0f);
    glUniform1f(glGetUniformLocation(staticShader, "uAlphaCutoff"), 0.0f);
    glUniform1f(glGetUniformLocation(staticShader, "uEmissive"), 0.0f);

    GLint locAlbedo = glGetUniformLocation(staticShader, "uAlbedo");
    GLint locRough  = glGetUniformLocation(staticShader, "uRoughness");
    GLint locMetal  = glGetUniformLocation(staticShader, "uMetallic");

    for (const auto& m : m_Meshes) {
        glUniform3fv(locAlbedo, 1, glm::value_ptr(m.albedo));
        glUniform1f(locRough, m.roughness);
        glUniform1f(locMetal, m.metallic);
        glBindVertexArray(m.VAO);
        glDrawElements(GL_TRIANGLES, m.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
}

void Weapon::DrawDepth(GLuint shadowShader, const glm::mat4& worldMat) const {
    if (!equipped || !m_Loaded) return;
    glUniform1i(glGetUniformLocation(shadowShader, "uUseSkinning"), 0);
    glUniformMatrix4fv(glGetUniformLocation(shadowShader, "uModel"), 1, GL_FALSE, glm::value_ptr(worldMat));
    for (const auto& m : m_Meshes) {
        glBindVertexArray(m.VAO);
        glDrawElements(GL_TRIANGLES, m.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
}

void Weapon::BuildFxLines(std::vector<DevDebugVertex>& outLines, const glm::mat4& weaponWorldMat) const {
    if (equipped && muzzleFlashTimer > 0.0f) {
        float a = glm::clamp(muzzleFlashTimer / 0.048f, 0.0f, 1.0f);
        glm::vec3 m = GetMuzzleWorldPos(weaponWorldMat);
        glm::vec3 fwd = glm::normalize(-glm::vec3(weaponWorldMat[2]));
        glm::vec3 right = glm::normalize(glm::vec3(weaponWorldMat[0]));
        glm::vec3 up = glm::normalize(glm::vec3(weaponWorldMat[1]));
        glm::vec4 core(1.0f, 0.92f, 0.55f, a);
        glm::vec4 outer(1.0f, 0.50f, 0.12f, a * 0.9f);
        float s = 0.16f + 0.09f * a;
        PushLine(outLines, m, m + fwd * (s * 2.0f), core);
        PushLine(outLines, m - right * s, m + right * s, outer);
        PushLine(outLines, m - up * s, m + up * s, outer);
        PushLine(outLines, m - (right + up) * (s * 0.7f), m + (right + up) * (s * 0.7f), core);
        PushLine(outLines, m - (right - up) * (s * 0.7f), m + (right - up) * (s * 0.7f), core);
    }

    for (const auto& tr : m_Tracers) {
        float a = glm::clamp(tr.life / tr.maxLife, 0.0f, 1.0f);
        glm::vec3 dir = tr.end - tr.start;
        float len = glm::length(dir);
        if (len < 0.01f) continue;
        glm::vec3 headStart = tr.start + dir * (1.0f - a) * 0.45f;
        glm::vec4 col = tr.hitNpc
            ? glm::vec4(1.0f, 0.65f, 0.25f, a)
            : glm::vec4(1.0f, 0.88f, 0.45f, a * 0.95f);
        PushLine(outLines, headStart, tr.end, col);
    }

    for (const auto& sp : m_Sparks) {
        float a = glm::clamp(sp.life / sp.maxLife, 0.0f, 1.0f);
        float r = (1.0f - a) * 0.42f + 0.08f;
        glm::vec4 col = sp.isBlood
            ? glm::vec4(1.0f, 0.18f, 0.16f, a)
            : glm::vec4(1.0f, 0.78f, 0.30f, a);
        glm::vec3 n = sp.normal;
        glm::vec3 t1 = std::abs(n.y) < 0.9f ? glm::normalize(glm::cross(n, glm::vec3(0, 1, 0))) : glm::vec3(1, 0, 0);
        glm::vec3 t2 = glm::normalize(glm::cross(n, t1));
        PushLine(outLines, sp.pos, sp.pos + (n + t1 * 0.6f) * r, col);
        PushLine(outLines, sp.pos, sp.pos + (n - t1 * 0.6f) * r, col);
        PushLine(outLines, sp.pos, sp.pos + (n + t2 * 0.6f) * r, col);
        PushLine(outLines, sp.pos, sp.pos + (n - t2 * 0.6f) * r, col);
    }
}
