// src/Character.cpp
#include "Character.h"
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/config.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace fs = std::filesystem;

static glm::mat4 ToGlm(const aiMatrix4x4& m) {
    glm::mat4 r;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            r[col][row] = m[row][col];
    return r;
}

static BonePose DecomposeTRS(const glm::mat4& m) {
    BonePose pose;
    pose.position = glm::vec3(m[3]);
    glm::vec3 x(m[0]), y(m[1]), z(m[2]);
    pose.scale.x = glm::length(x);
    pose.scale.y = glm::length(y);
    pose.scale.z = glm::length(z);
    if (pose.scale.x > 1e-6f) x /= pose.scale.x; else x = glm::vec3(1, 0, 0);
    if (pose.scale.y > 1e-6f) y /= pose.scale.y; else y = glm::vec3(0, 1, 0);
    if (pose.scale.z > 1e-6f) z /= pose.scale.z; else z = glm::vec3(0, 0, 1);
    glm::mat3 rotMat(x, y, z);
    if (glm::determinant(rotMat) < 0.0f) {
        pose.scale.x = -pose.scale.x;
        rotMat[0] = -rotMat[0];
    }
    pose.rotation = glm::normalize(glm::quat_cast(rotMat));
    return pose;
}

static std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static std::string BaseName(const std::string& p) {
    size_t slash = p.find_last_of("/\\");
    return slash != std::string::npos ? p.substr(slash + 1) : p;
}

static bool IsHeadBone(const std::string& normName) {
    std::string lower = ToLower(normName);
    if (lower == "ear" || lower == "leftear" || lower == "rightear") return true;
    static const char* const kTokens[] = {
        "head", "eye", "jaw", "teeth", "tooth", "tongue",
        "hair", "brow", "lash", "face", "nose", "lip",
        "cheek", "chin", "skull", "scalp", "mouth"
    };
    for (const char* tok : kTokens) {
        if (lower.find(tok) != std::string::npos) return true;
    }
    return false;
}

void Character::ReadNodeHierarchy(AssimpNodeData& dest, const aiNode* src) {
    dest.name = src->mName.C_Str();
    dest.normalizedName = NormalizeBoneName(dest.name);
    dest.transformation = ToGlm(src->mTransformation);
    dest.restPose = DecomposeTRS(dest.transformation);
    if (dest.normalizedName == "Hips") {
        m_HipsRestLen = glm::length(dest.restPose.position);
    }
    dest.children.reserve(src->mNumChildren);
    for (unsigned int i = 0; i < src->mNumChildren; ++i) {
        AssimpNodeData child;
        ReadNodeHierarchy(child, src->mChildren[i]);
        dest.children.push_back(std::move(child));
    }
}

bool Character::LoadModel(const std::string& path) {
    m_ModelDir = fs::path(path).parent_path().string();
    m_BoneCounter = 0;
    boneInfoMap.clear();
    std::fill_n(headBoneMask, Animator::MAX_BONES, 0);
    m_BoundsMin = glm::vec3(1e9f);
    m_BoundsMax = glm::vec3(-1e9f);
    m_HasBounds = false;
    m_HipsRestLen = 0.0f;
    m_BindPositions.clear();

    stbi_set_flip_vertically_on_load(false);

    Assimp::Importer importer;
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);

    const aiScene* scene = importer.ReadFile(
        path,
        aiProcess_Triangulate |
        aiProcess_GenSmoothNormals |
        aiProcess_FlipUVs |
        aiProcess_LimitBoneWeights
    );
    if (!scene || !scene->mRootNode || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE)) {
        std::cerr << "[MODEL] Failed to load '" << path << "': " << importer.GetErrorString() << "\n";
        return false;
    }

    std::cout << "[MODEL] Opened '" << path << "' | meshes=" << scene->mNumMeshes
              << " materials=" << scene->mNumMaterials
              << " embeddedTextures=" << scene->mNumTextures
              << " embeddedAnims=" << scene->mNumAnimations << "\n";

    ReadNodeHierarchy(m_RootNode, scene->mRootNode);
    m_GlobalInverse = glm::inverse(m_RootNode.transformation);

    ProcessNode(scene->mRootNode, scene);

    if (m_HasBounds) {
        float rawHeight = m_BoundsMax.y - m_BoundsMin.y;
        constexpr float TARGET_HEIGHT = 1.78f;
        if (rawHeight > 0.01f) {
            autoScale = TARGET_HEIGHT / rawHeight;
        } else {
            autoScale = 0.01f;
        }
        characterHeight = rawHeight * autoScale;
        groundOffsetY = -m_BoundsMin.y * autoScale;

        std::cout << "[MODEL] Raw height=" << rawHeight << " | autoScale=" << autoScale
                  << " | charHeight=" << characterHeight
                  << " | groundOffsetY=" << groundOffsetY << "\n";
    }

    ComputeHitbox();

    animator.SetSkeleton(&m_RootNode, &boneInfoMap, m_GlobalInverse);

    if (scene->mNumAnimations > 0) {
        AnimationClip clip;
        if (clip.LoadFromSceneAnim(scene->mAnimations[0], "embedded_idle", boneInfoMap, m_HipsRestLen)) {
            m_Clips[AnimState::Idle] = std::move(clip);
            animator.Play(&m_Clips[AnimState::Idle], true, 1.0f);
        }
    }

    int headBoneCount = 0;
    for (int i = 0; i < m_BoneCounter; ++i) headBoneCount += headBoneMask[i];

    std::cout << "[MODEL] Loaded Remy with " << m_Meshes.size() << " meshes, "
              << m_BoneCounter << " bones (" << headBoneCount << " head/face masked in 1P), "
              << m_OwnedTextures.size() << " textures.\n";
    return true;
}

void Character::ProcessNode(const aiNode* node, const aiScene* scene) {
    for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
        m_Meshes.push_back(ProcessMesh(scene->mMeshes[node->mMeshes[i]], scene));
    }
    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        ProcessNode(node->mChildren[i], scene);
    }
}

GLuint Character::UploadRGBA(const unsigned char* rgba, int w, int h) {
    GLuint texID = 0;
    glGenTextures(1, &texID);
    glBindTexture(GL_TEXTURE_2D, texID);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    m_OwnedTextures.push_back(texID);
    return texID;
}

GLuint Character::CreateTextureFromMemory(const unsigned char* data, int sizeBytes, const std::string& cacheKey) {
    auto it = m_TextureCache.find(cacheKey);
    if (it != m_TextureCache.end()) return it->second;

    int w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load_from_memory(data, sizeBytes, &w, &h, &channels, 4);
    if (!pixels) {
        std::cerr << "[TEXTURE] Failed to decode embedded texture '" << cacheKey << "': "
                  << stbi_failure_reason() << "\n";
        return 0;
    }
    GLuint texID = UploadRGBA(pixels, w, h);
    stbi_image_free(pixels);
    m_TextureCache[cacheKey] = texID;
    std::cout << "[TEXTURE] Loaded embedded texture '" << cacheKey << "' (" << w << "x" << h << ")\n";
    return texID;
}

GLuint Character::CreateTextureFromTexels(const aiTexel* texels, int width, int height, const std::string& cacheKey) {
    auto it = m_TextureCache.find(cacheKey);
    if (it != m_TextureCache.end()) return it->second;

    std::vector<unsigned char> rgba(static_cast<size_t>(width) * height * 4);
    for (int i = 0; i < width * height; ++i) {
        rgba[i * 4 + 0] = texels[i].r;
        rgba[i * 4 + 1] = texels[i].g;
        rgba[i * 4 + 2] = texels[i].b;
        rgba[i * 4 + 3] = texels[i].a;
    }
    GLuint texID = UploadRGBA(rgba.data(), width, height);
    m_TextureCache[cacheKey] = texID;
    std::cout << "[TEXTURE] Loaded raw embedded texture '" << cacheKey << "' (" << width << "x" << height << ")\n";
    return texID;
}

GLuint Character::CreateTextureFromFile(const std::string& filePath) {
    std::string normKey = ToLower(filePath);
    auto it = m_TextureCache.find(normKey);
    if (it != m_TextureCache.end()) return it->second;

    int w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load(filePath.c_str(), &w, &h, &channels, 4);
    if (!pixels) return 0;

    GLuint texID = UploadRGBA(pixels, w, h);
    stbi_image_free(pixels);
    m_TextureCache[normKey] = texID;
    std::cout << "[TEXTURE] Loaded external texture '" << filePath << "' (" << w << "x" << h << ")\n";
    return texID;
}

GLuint Character::LoadMaterialTexture(const aiMaterial* mat, const aiScene* scene, bool& outLoaded) {
    outLoaded = false;
    if (!mat) return 0;

    aiString texPath;
    bool foundPath = (mat->GetTexture(aiTextureType_BASE_COLOR, 0, &texPath) == AI_SUCCESS) ||
                     (mat->GetTexture(aiTextureType_DIFFUSE, 0, &texPath) == AI_SUCCESS);

    if (!foundPath || texPath.length == 0) {
        return 0;
    }

    std::string rawPath = texPath.C_Str();
    std::string base = BaseName(rawPath);

    const aiTexture* embedded = scene->GetEmbeddedTexture(rawPath.c_str());

    if (!embedded && !rawPath.empty() && rawPath[0] == '*') {
        int idx = std::atoi(rawPath.c_str() + 1);
        if (idx >= 0 && idx < static_cast<int>(scene->mNumTextures)) {
            embedded = scene->mTextures[idx];
        }
    }

    if (!embedded && scene->mNumTextures > 0) {
        std::string targetBase = ToLower(base);
        for (unsigned int i = 0; i < scene->mNumTextures; ++i) {
            std::string embName = ToLower(BaseName(scene->mTextures[i]->mFilename.C_Str()));
            if (!embName.empty() && embName == targetBase) {
                embedded = scene->mTextures[i];
                break;
            }
        }
    }

    if (embedded) {
        std::string cacheKey = std::string("emb:") + rawPath;
        GLuint id = (embedded->mHeight == 0)
            ? CreateTextureFromMemory(reinterpret_cast<const unsigned char*>(embedded->pcData),
                                      static_cast<int>(embedded->mWidth), cacheKey)
            : CreateTextureFromTexels(embedded->pcData,
                                      static_cast<int>(embedded->mWidth),
                                      static_cast<int>(embedded->mHeight), cacheKey);
        if (id != 0) {
            outLoaded = true;
            return id;
        }
    }

    std::vector<fs::path> candidates;
    candidates.push_back(fs::path(rawPath));
    candidates.push_back(fs::path(m_ModelDir) / rawPath);
    candidates.push_back(fs::path(m_ModelDir) / base);
    candidates.push_back(fs::path(m_ModelDir) / "Remy.fbm" / base);
    candidates.push_back(fs::path(m_ModelDir) / "textures" / base);

    if (fs::exists(m_ModelDir) && fs::is_directory(m_ModelDir)) {
        for (const auto& entry : fs::directory_iterator(m_ModelDir)) {
            if (entry.is_directory()) {
                std::string ext = ToLower(entry.path().extension().string());
                if (ext == ".fbm") {
                    candidates.push_back(entry.path() / base);
                }
            }
        }
    }

    for (const auto& p : candidates) {
        std::error_code ec;
        if (fs::exists(p, ec) && fs::is_regular_file(p, ec)) {
            GLuint id = CreateTextureFromFile(p.string());
            if (id != 0) {
                outLoaded = true;
                return id;
            }
        }
    }

    std::cerr << "[TEXTURE] Missing texture referenced by Remy material: '" << rawPath << "'\n";
    return 0;
}

SkinnedMesh Character::ProcessMesh(const aiMesh* mesh, const aiScene* scene) {
    std::vector<SkinnedVertex> vertices(mesh->mNumVertices);
    for (unsigned int i = 0; i < mesh->mNumVertices; ++i) {
        glm::vec3 pos(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z);
        vertices[i].position = pos;
        m_BoundsMin = glm::min(m_BoundsMin, pos);
        m_BoundsMax = glm::max(m_BoundsMax, pos);
        m_HasBounds = true;
        m_BindPositions.push_back(pos);

        vertices[i].normal = mesh->HasNormals()
            ? glm::vec3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z)
            : glm::vec3(0.0f, 1.0f, 0.0f);
        vertices[i].texCoords = mesh->mTextureCoords[0]
            ? glm::vec2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y)
            : glm::vec2(0.0f);
    }

    ExtractBoneWeights(vertices, mesh);

    for (auto& v : vertices) {
        float sum = v.weights[0] + v.weights[1] + v.weights[2] + v.weights[3];
        if (sum > 1e-6f) {
            float inv = 1.0f / sum;
            for (int k = 0; k < 4; ++k) v.weights[k] *= inv;
        }
    }

    std::vector<unsigned int> indices;
    indices.reserve(static_cast<size_t>(mesh->mNumFaces) * 3);
    for (unsigned int i = 0; i < mesh->mNumFaces; ++i) {
        for (unsigned int j = 0; j < mesh->mFaces[i].mNumIndices; ++j) {
            indices.push_back(mesh->mFaces[i].mIndices[j]);
        }
    }

    SkinnedMesh out;
    out.indexCount = static_cast<GLsizei>(indices.size());

    if (scene->HasMaterials() && mesh->mMaterialIndex < scene->mNumMaterials) {
        aiMaterial* mat = scene->mMaterials[mesh->mMaterialIndex];
        out.albedoTexture = LoadMaterialTexture(mat, scene, out.hasTexture);
        if (out.hasTexture) {
            out.albedoColor = glm::vec3(1.0f);
        } else {
            aiColor4D diff(0.78f, 0.72f, 0.66f, 1.0f);
            if (mat->Get(AI_MATKEY_COLOR_DIFFUSE, diff) == AI_SUCCESS) {
                glm::vec3 c(diff.r, diff.g, diff.b);
                out.albedoColor = glm::length(c) > 0.05f ? c : glm::vec3(0.78f, 0.72f, 0.66f);
            }
        }
    }

    glGenVertexArrays(1, &out.VAO);
    glGenBuffers(1, &out.VBO);
    glGenBuffers(1, &out.EBO);

    glBindVertexArray(out.VAO);
    glBindBuffer(GL_ARRAY_BUFFER, out.VBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(SkinnedVertex), vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out.EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, position));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, normal));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, texCoords));
    glEnableVertexAttribArray(3);
    glVertexAttribIPointer(3, 4, GL_INT, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, boneIDs));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, weights));

    glBindVertexArray(0);
    return out;
}

void Character::ExtractBoneWeights(std::vector<SkinnedVertex>& vertices, const aiMesh* mesh) {
    for (unsigned int boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex) {
        std::string rawName = mesh->mBones[boneIndex]->mName.C_Str();
        std::string normName = NormalizeBoneName(rawName);
        int boneID = -1;

        auto it = boneInfoMap.find(normName);
        if (it == boneInfoMap.end()) {
            if (m_BoneCounter >= Animator::MAX_BONES) continue;
            boneID = m_BoneCounter++;
            boneInfoMap[normName] = { boneID, ToGlm(mesh->mBones[boneIndex]->mOffsetMatrix), rawName };
            headBoneMask[boneID] = IsHeadBone(normName) ? 1 : 0;
        } else {
            boneID = it->second.id;
        }

        const aiVertexWeight* weights = mesh->mBones[boneIndex]->mWeights;
        for (unsigned int w = 0; w < mesh->mBones[boneIndex]->mNumWeights; ++w) {
            float wt = weights[w].mWeight;
            if (wt <= 0.0f) continue;
            unsigned int vId = weights[w].mVertexId;
            if (vId >= vertices.size()) continue;
            SkinnedVertex& v = vertices[vId];
            for (int k = 0; k < 4; ++k) {
                if (v.boneIDs[k] < 0) {
                    v.boneIDs[k] = boneID;
                    v.weights[k] = wt;
                    break;
                }
            }
        }
    }
}

bool Character::LoadAnimations() {
    fs::path animDir = fs::path(m_ModelDir) / "animation";
    if (!fs::exists(animDir) || !fs::is_directory(animDir)) {
        std::cerr << "[ANIMATION] Directory not found: " << animDir.string() << "\n";
        return false;
    }

    std::vector<fs::path> fbxFiles;
    for (const auto& entry : fs::directory_iterator(animDir)) {
        if (entry.is_regular_file() && ToLower(entry.path().extension().string()) == ".fbx") {
            fbxFiles.push_back(entry.path());
            std::cout << "[ANIMATION] Found file: " << entry.path().filename().string() << "\n";
        }
    }

    auto findFile = [&](const std::vector<std::string>& exactAliases,
                        const std::vector<std::string>& excludeAliases) -> std::string {
        auto isExcluded = [&](const std::string& lowerStem) {
            for (const auto& ex : excludeAliases) {
                if (lowerStem.find(ex) != std::string::npos) return true;
            }
            return false;
        };
        for (const auto& alias : exactAliases) {
            for (const auto& f : fbxFiles) {
                std::string stem = ToLower(f.stem().string());
                if (!isExcluded(stem) && stem == alias) return f.string();
            }
        }
        for (const auto& alias : exactAliases) {
            for (const auto& f : fbxFiles) {
                std::string stem = ToLower(f.stem().string());
                if (!isExcluded(stem) && stem.find(alias) != std::string::npos) return f.string();
            }
        }
        return "";
    };

    struct AnimSpec {
        AnimState state;
        const char* label;
        std::vector<std::string> aliases;
        std::vector<std::string> excludes;
    };
    const std::vector<AnimSpec> specs = {
        { AnimState::SwimIdle, "swim_idle", { "swim_idle", "swim idle", "swimidle", "treading water", "treading" }, {} },
        { AnimState::Swimming, "Swimming",  { "swimming", "swim" }, { "idle" } },
        { AnimState::Idle,      "idle",       { "idle" }, { "swim", "rifle" } },
        { AnimState::Walk,      "walk",       { "walk", "walking" }, { "swim", "rifle" } },
        { AnimState::Run,       "run",        { "run", "running", "fast run", "sprint" }, { "swim", "rifle" } },
        { AnimState::Jump,      "jump",       { "jump", "jumping" }, { "swim", "rifle" } },
        { AnimState::RifleIdle, "rifle_idle", { "rifle_idle", "rifle idle" }, {} },
        { AnimState::RifleAim,  "rifle_aim",  { "rifle_aim", "rifle aim" }, {} },
        { AnimState::RifleFire, "rifle_fire", { "rifle_fire", "rifle fire" }, {} },
    };

    bool anyLoaded = false;
    for (const auto& spec : specs) {
        std::string file = findFile(spec.aliases, spec.excludes);
        if (file.empty()) {
            std::cerr << "[ANIMATION] No FBX matched state '" << spec.label << "' in " << animDir.string() << "\n";
            continue;
        }
        AnimationClip clip;
        if (clip.LoadFromFBX(file, spec.label, boneInfoMap, m_HipsRestLen)) {
            m_Clips[spec.state] = std::move(clip);
            anyLoaded = true;
        }
    }

    auto idleIt = m_Clips.find(AnimState::Idle);
    if (idleIt != m_Clips.end()) {
        animator.Play(&idleIt->second, true, 1.0f);
        currentState = AnimState::Idle;
    } else {
        std::cerr << "[ANIMATION] WARNING: No Idle clip loaded — character will keep previous pose when stopping.\n";
        if (!m_Clips.empty()) {
            animator.Play(&m_Clips.begin()->second, true, 1.0f);
            currentState = m_Clips.begin()->first;
        }
    }

    return anyLoaded;
}

void Character::SetState(AnimState state, bool restartIfSame) {
    auto it = m_Clips.find(state);
    if (it == m_Clips.end()) {
        currentState = state;
        return;
    }

    AnimationClip* targetClip = &it->second;
    if (state == currentState && animator.GetActiveClip() == targetClip) {
        if (restartIfSame) animator.RestartCurrent();
        return;
    }

    currentState = state;
    bool loop = (state != AnimState::Jump && state != AnimState::RifleFire);
    float speed = (state == AnimState::Run) ? 1.15f : 1.0f;
    float fadeDuration = 0.16f;
    if (state == AnimState::Idle || state == AnimState::SwimIdle) fadeDuration = 0.14f;
    else if (state == AnimState::RifleFire) fadeDuration = 0.05f;
    else if (state == AnimState::RifleAim || state == AnimState::RifleIdle) fadeDuration = 0.12f;
    animator.CrossFadeTo(targetClip, fadeDuration, loop, speed);
}

AnimationClip* Character::GetClip(AnimState state) {
    auto it = m_Clips.find(state);
    return (it != m_Clips.end()) ? &it->second : nullptr;
}

bool Character::GetRightHandWorldMatrix(glm::mat4& outWorldMat) const {
    if (!animator.hasRightHandMat) return false;
    glm::mat4 model = glm::translate(glm::mat4(1.0f), position + glm::vec3(0.0f, groundOffsetY, 0.0f));
    model = glm::rotate(model, glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f));
    model = glm::scale(model, glm::vec3(autoScale));
    outWorldMat = model * animator.rightHandModelMat;
    return true;
}

bool Character::GetHandGripWorld(HandGripWorld& out) const {
    out = HandGripWorld{};
    if (!animator.hasRightHandMat) return false;

    glm::mat4 model = glm::translate(glm::mat4(1.0f), position + glm::vec3(0.0f, groundOffsetY, 0.0f));
    model = glm::rotate(model, glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f));
    model = glm::scale(model, glm::vec3(autoScale));

    out.rightHandMat = model * animator.rightHandModelMat;
    glm::vec3 rWrist = glm::vec3(model * glm::vec4(animator.rightHandModelPos, 1.0f));
    if (animator.hasRightPalm) {
        glm::vec3 rMid = glm::vec3(model * glm::vec4(animator.rightPalmModelPos, 1.0f));
        out.rightGrip = glm::mix(rWrist, rMid, 0.55f);
    } else {
        out.rightGrip = rWrist;
    }
    out.hasRight = true;

    if (animator.hasLeftHand) {
        glm::vec3 lWrist = glm::vec3(model * glm::vec4(animator.leftHandModelPos, 1.0f));
        if (animator.hasLeftPalm) {
            glm::vec3 lMid = glm::vec3(model * glm::vec4(animator.leftPalmModelPos, 1.0f));
            out.leftHandguard = glm::mix(lWrist, lMid, 0.55f);
        } else {
            out.leftHandguard = lWrist;
        }
        out.hasLeft = true;
    }
    return true;
}

void Character::Update(float dt) {
    animator.Update(dt);
}

// Fits the collision capsule to the actual mesh instead of a hard-coded box:
//  * height  = real model height (after autoScale)
//  * radius  = half of the widest XZ extent of the legs / pelvis / lower torso band. The band stops
//              below the shoulders, so a T-pose arm span never inflates the hitbox.
//  * offset  = where that band is centred relative to the model origin.
void Character::ComputeHitbox() {
    hitbox = CharacterHitbox();
    hitbox.height = std::max(characterHeight, 0.5f);

    const float rawH = m_BoundsMax.y - m_BoundsMin.y;
    if (!m_HasBounds || rawH <= 1e-4f || m_BindPositions.empty()) {
        m_BindPositions.clear();
        m_BindPositions.shrink_to_fit();
        return;
    }

    const float lo = m_BoundsMin.y + rawH * 0.08f; // skip the soles
    const float hi = m_BoundsMin.y + rawH * 0.62f; // stop below the arms
    std::vector<float> xs, zs;
    xs.reserve(m_BindPositions.size() / 2);
    zs.reserve(m_BindPositions.size() / 2);
    for (const glm::vec3& p : m_BindPositions) {
        if (p.y >= lo && p.y <= hi) {
            xs.push_back(p.x);
            zs.push_back(p.z);
        }
    }

    float radius = 0.30f;
    glm::vec2 offset(0.0f);
    if (xs.size() >= 16) {
        std::sort(xs.begin(), xs.end());
        std::sort(zs.begin(), zs.end());
        const size_t trim = xs.size() / 100; // ignore 1% outliers on each side
        const size_t i0 = trim, i1 = xs.size() - 1 - trim;
        const float minX = xs[i0], maxX = xs[i1];
        const float minZ = zs[i0], maxZ = zs[i1];
        const float halfW = 0.5f * (maxX - minX) * autoScale;
        const float halfD = 0.5f * (maxZ - minZ) * autoScale;
        radius = std::max(halfW, halfD) + 0.02f; // small skin so clothes/shoes never poke through walls
        offset = glm::vec2(0.5f * (minX + maxX), 0.5f * (minZ + maxZ)) * autoScale;
        if (glm::length(offset) < 0.04f) offset = glm::vec2(0.0f); // origin already centred: avoid yaw wobble
        std::cout << "[HITBOX] band halfWidth=" << halfW << " halfDepth=" << halfD << "\n";
    }

    hitbox.height = std::max(characterHeight, 0.5f);
    hitbox.radius = glm::clamp(radius, 0.15f, std::min(0.60f, hitbox.height * 0.5f));
    hitbox.centerOffset = offset;
    std::cout << "[HITBOX] capsule radius=" << hitbox.radius << " height=" << hitbox.height
              << " offset=(" << offset.x << ", " << offset.y << ")\n";

    m_BindPositions.clear();
    m_BindPositions.shrink_to_fit();
}

glm::vec3 Character::GetHitboxBase() const {
    const glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 off = glm::vec3(rot * glm::vec4(hitbox.centerOffset.x, 0.0f, hitbox.centerOffset.y, 0.0f));
    return position + off;
}

void Character::SetPositionFromHitboxBase(const glm::vec3& base) {
    const glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 off = glm::vec3(rot * glm::vec4(hitbox.centerOffset.x, 0.0f, hitbox.centerOffset.y, 0.0f));
    position = base - off;
}

glm::vec3 Character::GetHeadWorldPos() const {
    if (animator.hasHeadPos) {
        glm::mat4 model = glm::translate(glm::mat4(1.0f), position + glm::vec3(0.0f, groundOffsetY, 0.0f));
        model = glm::rotate(model, glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::scale(model, glm::vec3(autoScale));
        return glm::vec3(model * glm::vec4(animator.headModelPos, 1.0f));
    }
    return position + glm::vec3(0.0f, characterHeight * 0.91f, 0.0f);
}

void Character::Draw(GLuint shaderProgram) const {
    GLint locAlbedo = glGetUniformLocation(shaderProgram, "uAlbedo");
    GLint locUseMap = glGetUniformLocation(shaderProgram, "uUseAlbedoMap");
    GLint locMap    = glGetUniformLocation(shaderProgram, "uAlbedoMap");
    GLint locRough  = glGetUniformLocation(shaderProgram, "uRoughness");
    GLint locMetal  = glGetUniformLocation(shaderProgram, "uMetallic");

    glUniform1i(locMap, 1);

    for (const auto& m : m_Meshes) {
        glUniform3fv(locAlbedo, 1, glm::value_ptr(m.albedoColor));
        glUniform1f(locRough, m.roughness);
        glUniform1f(locMetal, m.metallic);
        glUniform1i(locUseMap, m.hasTexture ? 1 : 0);

        if (m.hasTexture) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, m.albedoTexture);
        }

        glBindVertexArray(m.VAO);
        glDrawElements(GL_TRIANGLES, m.indexCount, GL_UNSIGNED_INT, nullptr);
    }

    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
}

void Character::DrawDepth() const {
    for (const auto& m : m_Meshes) {
        glBindVertexArray(m.VAO);
        glDrawElements(GL_TRIANGLES, m.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
}

void Character::Destroy() {
    for (auto& m : m_Meshes) {
        glDeleteVertexArrays(1, &m.VAO);
        glDeleteBuffers(1, &m.VBO);
        glDeleteBuffers(1, &m.EBO);
    }
    m_Meshes.clear();

    if (!m_OwnedTextures.empty()) {
        glDeleteTextures(static_cast<GLsizei>(m_OwnedTextures.size()), m_OwnedTextures.data());
        m_OwnedTextures.clear();
    }
    m_TextureCache.clear();
}