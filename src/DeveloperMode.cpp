// src/DeveloperMode.cpp
#include "DeveloperMode.h"
#include "imgui.h"
#include "stb_image.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>

namespace fs = std::filesystem;

namespace {
constexpr float kPi = 3.14159265359f;

struct ObjVertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec2 uv;
};

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string NormalizeSlashes(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

std::string BaseName(const std::string& p) {
    std::string norm = NormalizeSlashes(p);
    size_t pos = norm.find_last_of('/');
    return pos != std::string::npos ? norm.substr(pos + 1) : norm;
}

bool IsImageExt(const std::string& extLower) {
    return extLower == ".png" || extLower == ".jpg" || extLower == ".jpeg" ||
           extLower == ".tga" || extLower == ".bmp";
}

glm::mat4 AssimpToGlm(const aiMatrix4x4& m) {
    glm::mat4 r;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            r[col][row] = m[row][col];
    return r;
}

bool ClosestLineParamToRay(const DevRay& ray, const glm::vec3& lineOrigin,
                           const glm::vec3& lineDir, float& outLineT, float& outDist) {
    glm::vec3 w0 = lineOrigin - ray.origin;
    float a = glm::dot(lineDir, lineDir);
    float b = glm::dot(lineDir, ray.dir);
    float c = glm::dot(ray.dir, ray.dir);
    float d = glm::dot(lineDir, w0);
    float e = glm::dot(ray.dir, w0);
    float denom = a * c - b * b;
    if (std::abs(denom) < 1e-6f) return false;

    outLineT = (b * e - c * d) / denom;
    float rayT = (a * e - b * d) / denom;
    if (rayT < 0.0f) return false;

    glm::vec3 pLine = lineOrigin + lineDir * outLineT;
    glm::vec3 pRay  = ray.origin + ray.dir * rayT;
    outDist = glm::length(pLine - pRay);
    return true;
}

void PushLine(std::vector<DevDebugVertex>& out, const glm::vec3& a, const glm::vec3& b, const glm::vec4& col) {
    out.push_back({ a, col });
    out.push_back({ b, col });
}

void PushBox(std::vector<DevDebugVertex>& out, const glm::vec3& mn, const glm::vec3& mx, const glm::vec4& col) {
    glm::vec3 c[8] = {
        { mn.x, mn.y, mn.z }, { mx.x, mn.y, mn.z },
        { mx.x, mn.y, mx.z }, { mn.x, mn.y, mx.z },
        { mn.x, mx.y, mn.z }, { mx.x, mx.y, mn.z },
        { mx.x, mx.y, mx.z }, { mn.x, mx.y, mx.z }
    };
    const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };
    for (auto& e : edges) PushLine(out, c[e[0]], c[e[1]], col);
}

void PushCircle(std::vector<DevDebugVertex>& out, const glm::vec3& center,
                const glm::vec3& axisU, const glm::vec3& axisV, float radius,
                const glm::vec4& col, int segments = 40) {
    for (int i = 0; i < segments; ++i) {
        float a0 = (static_cast<float>(i) / segments) * 2.0f * kPi;
        float a1 = (static_cast<float>(i + 1) / segments) * 2.0f * kPi;
        glm::vec3 p0 = center + (axisU * std::cos(a0) + axisV * std::sin(a0)) * radius;
        glm::vec3 p1 = center + (axisU * std::cos(a1) + axisV * std::sin(a1)) * radius;
        PushLine(out, p0, p1, col);
    }
}

void CountSubtreeMeshes(const aiNode* node, int& count) {
    count += static_cast<int>(node->mNumMeshes);
    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        CountSubtreeMeshes(node->mChildren[i], count);
    }
}

void CollectNodeTransformPairs(const aiNode* node, const glm::mat4& parent,
                               std::vector<std::pair<unsigned int, glm::mat4>>& out) {
    glm::mat4 world = parent * AssimpToGlm(node->mTransformation);
    for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
        out.push_back({ node->mMeshes[i], world });
    }
    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        CollectNodeTransformPairs(node->mChildren[i], world, out);
    }
}

void ApplyDevImGuiStyle() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 5.0f;
    s.ChildRounding = 5.0f;
    s.FrameRounding = 5.0f;
    s.GrabRounding = 4.0f;
    s.TabRounding = 5.0f;
    s.WindowBorderSize = 1.0f;
    s.FrameBorderSize = 0.0f;
    s.ItemSpacing = ImVec2(6.0f, 5.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.043f, 0.051f, 0.071f, 0.96f); // #0B0D12
    c[ImGuiCol_ChildBg]          = ImVec4(0.051f, 0.067f, 0.090f, 0.90f); // #0D1117
    c[ImGuiCol_PopupBg]          = ImVec4(0.055f, 0.070f, 0.098f, 0.98f);
    c[ImGuiCol_Border]           = ImVec4(0.16f, 0.21f, 0.30f, 0.70f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.09f, 0.11f, 0.16f, 1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.14f, 0.19f, 0.28f, 1.00f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.18f, 0.25f, 0.38f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.11f, 0.14f, 0.20f, 1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.17f, 0.31f, 0.58f, 1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.145f, 0.388f, 0.922f, 1.00f); // #2563EB
    c[ImGuiCol_Header]           = ImVec4(0.145f, 0.388f, 0.922f, 0.45f);
    c[ImGuiCol_HeaderHovered]    = ImVec4(0.184f, 0.420f, 1.000f, 0.65f);
    c[ImGuiCol_HeaderActive]     = ImVec4(0.231f, 0.510f, 0.965f, 0.85f);
    c[ImGuiCol_Tab]              = ImVec4(0.08f, 0.10f, 0.15f, 1.00f);
    c[ImGuiCol_TabHovered]       = ImVec4(0.18f, 0.42f, 1.00f, 0.80f);
    #if defined(IMGUI_VERSION_NUM) && IMGUI_VERSION_NUM >= 19090
        c[ImGuiCol_TabSelected]      = ImVec4(0.145f, 0.388f, 0.922f, 1.00f);
    #else
        c[ImGuiCol_TabActive]        = ImVec4(0.145f, 0.388f, 0.922f, 1.00f);
    #endif
    c[ImGuiCol_CheckMark]        = ImVec4(0.231f, 0.510f, 0.965f, 1.00f);
    c[ImGuiCol_SliderGrab]       = ImVec4(0.231f, 0.510f, 0.965f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.35f, 0.60f, 1.00f, 1.00f);
}

bool ActiveButton(const char* label, bool isActive, ImVec2 size = ImVec2(0, 28)) {
    if (isActive) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.145f, 0.388f, 0.922f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.231f, 0.510f, 0.965f, 1.0f));
    }
    bool pressed = ImGui::Button(label, size);
    if (isActive) {
        ImGui::PopStyleColor(2);
    }
    return pressed;
}
} // namespace

void DeveloperMode::Init(const Settings& settings) {
    env.fogColorDens.w = settings.fogDensity;
    ReloadAssets("model/obj");
    LoadScene("map_scene.txt");
}

void DeveloperMode::Shutdown() {
    ClearAssets();
}

void DeveloperMode::ClearAssets() {
    for (auto& m : m_MeshPool) {
        if (m.VAO) glDeleteVertexArrays(1, &m.VAO);
        if (m.VBO) glDeleteBuffers(1, &m.VBO);
        if (m.EBO) glDeleteBuffers(1, &m.EBO);
    }
    m_MeshPool.clear();

    if (!m_OwnedTextures.empty()) {
        glDeleteTextures(static_cast<GLsizei>(m_OwnedTextures.size()), m_OwnedTextures.data());
        m_OwnedTextures.clear();
    }
    m_TextureCache.clear();
    m_TextureEntries.clear();
    m_TexByLowerRel.clear();
    m_TexByLowerBase.clear();
    m_TexByLowerStem.clear();
    assets.clear();
    m_CollidersDirty = true;
}

void DeveloperMode::SetStatus(const std::string& msg, float duration) {
    m_StatusMessage = msg;
    m_StatusTimer = duration;
    std::cout << "[DEVMODE] " << msg << "\n";
}

void DeveloperMode::Toggle(const Camera& gameplayCam, Character& remy) {
    active = !active;
    m_DraggingAssetIdx = -1;
    m_HasGhostPos = false;
    m_GizmoDragging = false;
    m_RmbLooking = false;

    if (active) {
        editorCamPos = gameplayCam.position;
        editorYaw    = gameplayCam.yaw;
        editorPitch  = glm::clamp(gameplayCam.pitch, -80.0f, 80.0f);
        remy.velocity.x = 0.0f;
        remy.velocity.z = 0.0f;
        if (remy.isGrounded) {
            remy.SetState(remy.inWater ? AnimState::SwimIdle : AnimState::Idle);
        }
        SetStatus("Developer Mode ON (F8 to exit)");
    } else {
        SetStatus("Developer Mode OFF");
    }
}

void DeveloperMode::IndexTextures(const std::string& rootDir) {
    std::error_code ec;
    if (!fs::exists(rootDir, ec) || !fs::is_directory(rootDir, ec)) return;

    fs::path rootPath(rootDir);
    for (const auto& entry : fs::recursive_directory_iterator(rootPath, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string ext = ToLower(entry.path().extension().string());
        if (!IsImageExt(ext)) continue;

        std::string full = NormalizeSlashes(entry.path().string());
        std::string rel  = NormalizeSlashes(fs::relative(entry.path(), rootPath, ec).string());
        std::string base = entry.path().filename().string();
        std::string stem = entry.path().stem().string();

        m_TexByLowerRel[ToLower(rel)] = full;
        m_TexByLowerBase.try_emplace(ToLower(base), full);
        m_TexByLowerStem.try_emplace(ToLower(stem), full);

        bool hasAlpha = false;
        GLuint texID = LoadTextureCached(full, true, hasAlpha);
        if (texID != 0) {
            m_TextureEntries.push_back({ base, full, texID });
        }
    }

    std::sort(m_TextureEntries.begin(), m_TextureEntries.end(),
              [](const DevTextureEntry& a, const DevTextureEntry& b) { return a.name < b.name; });
}

GLuint DeveloperMode::LoadTextureCached(const std::string& path, bool srgb, bool& outHasAlpha) {
    outHasAlpha = false;
    if (path.empty()) return 0;

    std::string key = (srgb ? "S:" : "L:") + ToLower(NormalizeSlashes(path));
    auto it = m_TextureCache.find(key);
    if (it != m_TextureCache.end()) {
        return it->second;
    }

    stbi_set_flip_vertically_on_load(false);
    int w = 0, h = 0, origChannels = 0;
    unsigned char* pixels = stbi_load(path.c_str(), &w, &h, &origChannels, 4);
    if (!pixels) {
        std::cerr << "[DEVMODE] Failed to load texture '" << path << "': " << stbi_failure_reason() << "\n";
        return 0;
    }

    if (origChannels == 4) {
        outHasAlpha = true;
    }

    GLuint texID = 0;
    glGenTextures(1, &texID);
    glBindTexture(GL_TEXTURE_2D, texID);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    stbi_image_free(pixels);
    m_OwnedTextures.push_back(texID);
    m_TextureCache[key] = texID;
    return texID;
}

std::string DeveloperMode::ResolveTexturePath(const std::string& objDir, const std::string& rawPath) const {
    if (rawPath.empty()) return "";

    std::string norm = NormalizeSlashes(rawPath);
    std::string base = BaseName(norm);
    std::string lowerBase = ToLower(base);
    std::string lowerStem = ToLower(fs::path(base).stem().string());

    std::error_code ec;
    std::vector<fs::path> directCandidates = {
        fs::path(norm),
        fs::path(objDir) / norm,
        fs::path(objDir) / base,
        fs::path(objDir) / "Texture" / base,
        fs::path(objDir) / "Textures" / base,
        fs::path(objDir) / "texture" / base,
        fs::path(objDir) / "textures" / base
    };
    for (const auto& c : directCandidates) {
        if (fs::exists(c, ec) && fs::is_regular_file(c, ec)) {
            return NormalizeSlashes(c.string());
        }
    }

    // Fallback: case-insensitive filename lookup anywhere under the model root/
    auto itBase = m_TexByLowerBase.find(lowerBase);
    if (itBase != m_TexByLowerBase.end()) return itBase->second;

    // Fallback: match by stem (handles .mtl referencing .jpg when .png is in Texture/ or vice versa)
    auto itStem = m_TexByLowerStem.find(lowerStem);
    if (itStem != m_TexByLowerStem.end()) return itStem->second;

    return "";
}

std::string DeveloperMode::FindAutoOpacityPath(const std::string& albedoPath) const {
    if (albedoPath.empty()) return "";
    std::string stemLower = ToLower(fs::path(albedoPath).stem().string());
    const char* suffixes[] = { "_alpha", "_mask", "_opacity", "_a", "-alpha", "-mask" };
    for (const char* suf : suffixes) {
        auto it = m_TexByLowerStem.find(stemLower + suf);
        if (it != m_TexByLowerStem.end()) return it->second;
    }
    return "";
}

void DeveloperMode::LoadSingleModel(const std::string& rootDir, const std::string& modelPath) {
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(
        modelPath,
        aiProcess_Triangulate |
        aiProcess_GenSmoothNormals |
        aiProcess_FlipUVs
    );
    if (!scene || !scene->mRootNode || scene->mNumMeshes == 0) {
        std::cerr << "[DEVMODE] Failed to load model '" << modelPath << "': " << importer.GetErrorString() << "\n";
        return;
    }

    std::error_code ec;
    std::string objDir = fs::path(modelPath).parent_path().string();
    std::string relModel = NormalizeSlashes(fs::relative(fs::path(modelPath), fs::path(rootDir), ec).string());
    std::string modelStem = fs::path(modelPath).stem().string();

    // Load material textures, including embedded GLB/GLTF textures
    struct MatInfo {
        GLuint albedoTex = 0;
        GLuint opacityTex = 0;
        bool hasAlbedo = false;
        bool hasOpacity = false;
        glm::vec3 diffuseColor = glm::vec3(0.85f);
        float roughness = 0.78f;
        float metallic = 0.0f;
        std::string name;
    };

    std::vector<MatInfo> materials(scene->mNumMaterials);

    // GLB/GLTF commonly stores textures inside the model file (Assimp names them "*0", "*1", ...).
    // Decode both compressed embedded images and Assimp's uncompressed aiTexel images.
    auto loadEmbeddedTexture = [&](const std::string& embeddedRef, bool srgb, bool& outHasAlpha) -> GLuint {
        outHasAlpha = false;
        if (embeddedRef.size() < 2 || embeddedRef[0] != '*') return 0;

        char* endPtr = nullptr;
        long textureIndex = std::strtol(embeddedRef.c_str() + 1, &endPtr, 10);
        if (!endPtr || *endPtr != '\0' || textureIndex < 0 ||
            textureIndex >= static_cast<long>(scene->mNumTextures)) return 0;

        const aiTexture* embedded = scene->mTextures[textureIndex];
        if (!embedded || embedded->mWidth == 0) return 0;

        int width = 0, height = 0;
        std::vector<unsigned char> decoded;
        unsigned char* pixels = nullptr;

        if (embedded->mHeight == 0) {
            int channels = 0;
            pixels = stbi_load_from_memory(
                reinterpret_cast<const stbi_uc*>(embedded->pcData),
                static_cast<int>(embedded->mWidth), &width, &height, &channels, 4);
            outHasAlpha = (channels == 4);
        } else {
            width = static_cast<int>(embedded->mWidth);
            height = static_cast<int>(embedded->mHeight);
            decoded.resize(static_cast<size_t>(width) * height * 4);
            for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
                decoded[i * 4 + 0] = embedded->pcData[i].r;
                decoded[i * 4 + 1] = embedded->pcData[i].g;
                decoded[i * 4 + 2] = embedded->pcData[i].b;
                decoded[i * 4 + 3] = embedded->pcData[i].a;
                if (embedded->pcData[i].a < 255) outHasAlpha = true;
            }
            pixels = decoded.data();
        }

        if (!pixels || width <= 0 || height <= 0) {
            if (embedded->mHeight == 0 && pixels) stbi_image_free(pixels);
            return 0;
        }

        GLuint texID = 0;
        glGenTextures(1, &texID);
        glBindTexture(GL_TEXTURE_2D, texID);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8,
                     width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindTexture(GL_TEXTURE_2D, 0);

        if (embedded->mHeight == 0) stbi_image_free(pixels);
        m_OwnedTextures.push_back(texID);
        return texID;
    };
    for (unsigned int i = 0; i < scene->mNumMaterials; ++i) {
        aiMaterial* mat = scene->mMaterials[i];
        MatInfo& mi = materials[i];
        mi.name = mat->GetName().C_Str();

        aiColor4D diff(0.85f, 0.85f, 0.85f, 1.0f);
        if (mat->Get(AI_MATKEY_COLOR_DIFFUSE, diff) == AI_SUCCESS) {
            mi.diffuseColor = glm::vec3(diff.r, diff.g, diff.b);
            if (glm::length(mi.diffuseColor) < 0.02f) {
                mi.diffuseColor = glm::vec3(0.85f);
            }
        }

        aiString texPath;
        std::string resolvedAlbedo;
        if (mat->GetTexture(aiTextureType_BASE_COLOR, 0, &texPath) == AI_SUCCESS && texPath.length > 0) {
            resolvedAlbedo = ResolveTexturePath(objDir, texPath.C_Str());
        }
        if (resolvedAlbedo.empty() &&
            mat->GetTexture(aiTextureType_DIFFUSE, 0, &texPath) == AI_SUCCESS && texPath.length > 0) {
            resolvedAlbedo = ResolveTexturePath(objDir, texPath.C_Str());
        }
        if (resolvedAlbedo.empty() && !mi.name.empty()) {
            // Fallback: match MTL material name directly to a texture stem
            auto itStem = m_TexByLowerStem.find(ToLower(mi.name));
            if (itStem != m_TexByLowerStem.end()) resolvedAlbedo = itStem->second;
        }

        if (!resolvedAlbedo.empty()) {
            bool dummyAlpha = false;
            mi.albedoTex = LoadTextureCached(resolvedAlbedo, true, dummyAlpha);
            mi.hasAlbedo = (mi.albedoTex != 0);
            mi.diffuseColor = glm::vec3(1.0f); // Let texture define true albedo
        } else if (texPath.length > 0 && texPath.C_Str()[0] == '*') {
            bool embeddedAlpha = false;
            mi.albedoTex = loadEmbeddedTexture(texPath.C_Str(), true, embeddedAlpha);
            mi.hasAlbedo = (mi.albedoTex != 0);
            if (mi.hasAlbedo) mi.diffuseColor = glm::vec3(1.0f);
        }

        std::string resolvedOpacity;
        aiString opPath;
        if (mat->GetTexture(aiTextureType_OPACITY, 0, &opPath) == AI_SUCCESS && opPath.length > 0) {
            resolvedOpacity = ResolveTexturePath(objDir, opPath.C_Str());
        }
        if (resolvedOpacity.empty() && !resolvedAlbedo.empty()) {
            resolvedOpacity = FindAutoOpacityPath(resolvedAlbedo);
        }
        if (!resolvedOpacity.empty()) {
            bool dummyAlpha = false;
            mi.opacityTex = LoadTextureCached(resolvedOpacity, false, dummyAlpha);
            mi.hasOpacity = (mi.opacityTex != 0);
        } else if (opPath.length > 0 && opPath.C_Str()[0] == '*') {
            bool embeddedAlpha = false;
            mi.opacityTex = loadEmbeddedTexture(opPath.C_Str(), false, embeddedAlpha);
            mi.hasOpacity = (mi.opacityTex != 0);
        }
    }

    // Collect every node->mesh pair so transformed sub-objects stay aligned
    std::vector<std::pair<unsigned int, glm::mat4>> allPairs;
    CollectNodeTransformPairs(scene->mRootNode, glm::mat4(1.0f), allPairs);

    // Build GPU meshes into the shared pool once
    struct PoolRef {
        int poolIndex;
        glm::vec3 minB;
        glm::vec3 maxB;
        int triangles;
        GLuint previewTex;
        std::shared_ptr<std::vector<glm::vec3>> tris; // raw-space triangles (3 verts each) for collider fitting
    };

    auto uploadMesh = [&](unsigned int meshIdx, const glm::mat4& xform) -> PoolRef {
        const aiMesh* m = scene->mMeshes[meshIdx];
        glm::mat3 normalMat = glm::transpose(glm::inverse(glm::mat3(xform)));

        std::vector<ObjVertex> verts(m->mNumVertices);
        glm::vec3 mn(1e9f), mx(-1e9f);
        for (unsigned int v = 0; v < m->mNumVertices; ++v) {
            glm::vec4 wp = xform * glm::vec4(m->mVertices[v].x, m->mVertices[v].y, m->mVertices[v].z, 1.0f);
            verts[v].pos = glm::vec3(wp);
            mn = glm::min(mn, verts[v].pos);
            mx = glm::max(mx, verts[v].pos);

            glm::vec3 n = m->HasNormals()
                ? normalMat * glm::vec3(m->mNormals[v].x, m->mNormals[v].y, m->mNormals[v].z)
                : glm::vec3(0.0f, 1.0f, 0.0f);
            verts[v].normal = glm::length(n) > 1e-5f ? glm::normalize(n) : glm::vec3(0.0f, 1.0f, 0.0f);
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

        DevMesh dm;
        dm.indexCount = static_cast<GLsizei>(indices.size());
        if (m->mMaterialIndex < materials.size()) {
            const MatInfo& mi = materials[m->mMaterialIndex];
            dm.albedoTex     = mi.albedoTex;
            dm.opacityTex    = mi.opacityTex;
            dm.hasAlbedoTex  = mi.hasAlbedo;
            dm.hasOpacityTex = mi.hasOpacity;
            dm.diffuseColor  = mi.diffuseColor;
            dm.roughness     = mi.roughness;
            dm.metallic      = mi.metallic;
            dm.materialName  = mi.name;
        }

        glGenVertexArrays(1, &dm.VAO);
        glGenBuffers(1, &dm.VBO);
        glGenBuffers(1, &dm.EBO);

        glBindVertexArray(dm.VAO);
        glBindBuffer(GL_ARRAY_BUFFER, dm.VBO);
        glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(ObjVertex), verts.data(), GL_STATIC_DRAW);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, dm.EBO);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, normal));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, uv));
        glBindVertexArray(0);

        auto colTris = std::make_shared<std::vector<glm::vec3>>();
        colTris->reserve(static_cast<size_t>(m->mNumFaces) * 3);
        for (unsigned int f = 0; f < m->mNumFaces; ++f) {
            const aiFace& face = m->mFaces[f];
            if (face.mNumIndices != 3) continue;
            if (face.mIndices[0] >= verts.size() || face.mIndices[1] >= verts.size() ||
                face.mIndices[2] >= verts.size()) continue;
            colTris->push_back(verts[face.mIndices[0]].pos);
            colTris->push_back(verts[face.mIndices[1]].pos);
            colTris->push_back(verts[face.mIndices[2]].pos);
        }

        int poolIdx = static_cast<int>(m_MeshPool.size());
        m_MeshPool.push_back(dm);
        return { poolIdx, mn, mx, static_cast<int>(indices.size() / 3), dm.hasAlbedoTex ? dm.albedoTex : 0, colTris };
    };

    auto registerAsset = [&](const std::string& label, const std::vector<PoolRef>& refs) {
        if (refs.empty()) return;
        DevAsset asset;
        asset.name = label;
        asset.sourceFile = relModel;

        glm::vec3 mn(1e9f), mx(-1e9f);
        for (const auto& r : refs) {
            asset.meshIndices.push_back(r.poolIndex);
            mn = glm::min(mn, r.minB);
            mx = glm::max(mx, r.maxB);
            asset.triangleCount += r.triangles;
            if (!asset.previewTex && r.previewTex) asset.previewTex = r.previewTex;
        }
        asset.rawMin = mn;
        asset.rawMax = mx;

        // Collision boxes that follow the real geometry (trunk != canopy, hollow rooms stay hollow)
        {
            std::vector<glm::vec3> allTris;
            for (const auto& r : refs) {
                if (r.tris) allTris.insert(allTris.end(), r.tris->begin(), r.tris->end());
            }
            asset.colliders = Collision::BuildColliderBoxes(allTris, mn, mx);
        }
        // Bottom-center pivot so dragged objects sit cleanly on y = 0 directly under cursor
        asset.pivotShift = glm::vec3(-(mn.x + mx.x) * 0.5f, -mn.y, -(mn.z + mx.z) * 0.5f);

        float rawHeight = mx.y - mn.y;
        float rawMaxDim = std::max({ mx.x - mn.x, rawHeight, mx.z - mn.z });
        // Only auto-shrink giant exports (e.g., millimeter-scale meshes) so normal trees keep exact size
        asset.defaultScale = (rawMaxDim > 80.0f && rawMaxDim > 0.01f) ? (8.0f / rawMaxDim) : 1.0f;

        asset.boundsMin = (mn + asset.pivotShift) * asset.defaultScale;
        asset.boundsMax = (mx + asset.pivotShift) * asset.defaultScale;
        assets.push_back(std::move(asset));
    };

    // Determine if this OBJ contains multiple named object/group children (like trees9.obj)
    std::vector<const aiNode*> namedChildren;
    for (unsigned int i = 0; i < scene->mRootNode->mNumChildren; ++i) {
        int subCount = 0;
        CountSubtreeMeshes(scene->mRootNode->mChildren[i], subCount);
        if (subCount > 0) namedChildren.push_back(scene->mRootNode->mChildren[i]);
    }

    glm::mat4 rootXform = AssimpToGlm(scene->mRootNode->mTransformation);

    if (namedChildren.size() > 1) {
        std::vector<PoolRef> fullRefs;
        for (size_t c = 0; c < namedChildren.size(); ++c) {
            std::vector<std::pair<unsigned int, glm::mat4>> subPairs;
            CollectNodeTransformPairs(namedChildren[c], rootXform, subPairs);

            std::vector<PoolRef> childRefs;
            for (const auto& [meshIdx, xf] : subPairs) {
                PoolRef r = uploadMesh(meshIdx, xf);
                childRefs.push_back(r);
                fullRefs.push_back(r);
            }

            std::string childName = namedChildren[c]->mName.C_Str();
            if (childName.empty() || childName == "default") {
                childName = modelStem + "_Part" + std::to_string(c + 1);
            }
            registerAsset(childName, childRefs);
        }
        // Also expose the full combined OBJ file
        registerAsset("[Full] " + modelStem, fullRefs);
    } else if (scene->mRootNode->mNumMeshes > 1 && namedChildren.empty()) {
        // Meshes sit directly on root with distinct names
        std::vector<PoolRef> fullRefs;
        for (size_t i = 0; i < allPairs.size(); ++i) {
            PoolRef r = uploadMesh(allPairs[i].first, allPairs[i].second);
            fullRefs.push_back(r);
            std::string mName = scene->mMeshes[allPairs[i].first]->mName.C_Str();
            if (mName.empty()) mName = modelStem + "_" + std::to_string(i + 1);
            registerAsset(mName, { r });
        }
        registerAsset("[Full] " + modelStem, fullRefs);
    } else {
        // Single unified OBJ model
        std::vector<PoolRef> refs;
        for (const auto& [meshIdx, xf] : allPairs) {
            refs.push_back(uploadMesh(meshIdx, xf));
        }
        registerAsset(modelStem, refs);
    }

    std::cout << "[DEVMODE] Loaded model '" << relModel << "' (" << scene->mNumMeshes
              << " meshes, " << scene->mNumMaterials << " materials)\n";
}

void DeveloperMode::ReloadAssets(const std::string& modelRootDir) {
    ClearAssets();

    std::error_code ec;
    if (!fs::exists(modelRootDir, ec)) {
        fs::create_directories(fs::path(modelRootDir) / "Texture", ec);
        SetStatus("Created " + modelRootDir + " (add OBJ/FBX/GLB/GLTF models and textures)");
        return;
    }

    IndexTextures(modelRootDir);

    // Assimp-supported static model formats. Add formats here as needed.
    static const std::unordered_map<std::string, bool> supportedExtensions = {
        {".obj", true}, {".fbx", true}, {".glb", true}, {".gltf", true},
        {".dae", true}, {".3ds", true}, {".blend", true}, {".ply", true},
        {".stl", true}, {".x", true}, {".ase", true}, {".ifc", true},
        {".off", true}, {".md2", true}, {".md3", true}, {".md5mesh", true},
        {".ms3d", true}, {".lwo", true}, {".lws", true}, {".ac", true},
        {".cob", true}, {".3mf", true}, {".dxf", true}
    };

    std::vector<fs::path> modelFiles;
    for (fs::recursive_directory_iterator it(modelRootDir, fs::directory_options::skip_permission_denied, ec), end;
         it != end; it.increment(ec)) {
        if (ec) { ec.clear(); continue; }
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = ToLower(it->path().extension().string());
        if (supportedExtensions.find(ext) != supportedExtensions.end())
            modelFiles.push_back(it->path());
    }
    std::sort(modelFiles.begin(), modelFiles.end());

    for (const auto& path : modelFiles)
        LoadSingleModel(modelRootDir, path.string());

    // Re-link placed objects after reload using relative model path + imported sub-object name.
    for (auto& obj : objects) {
        obj.assetIndex = -1;
        for (size_t i = 0; i < assets.size(); ++i) {
            if (assets[i].sourceFile == obj.sourceFile && assets[i].name == obj.assetName) {
                obj.assetIndex = static_cast<int>(i);
                break;
            }
        }
    }

    SetStatus("Loaded " + std::to_string(assets.size()) + " object(s) from " +
              std::to_string(modelFiles.size()) + " model file(s) & " +
              std::to_string(m_TextureEntries.size()) + " texture(s)");
}

glm::vec3 DeveloperMode::GetEditorForward() const {
    float yr = glm::radians(editorYaw);
    float pr = glm::radians(editorPitch);
    return glm::normalize(glm::vec3(
        std::cos(pr) * std::sin(yr),
        std::sin(pr),
        std::cos(pr) * std::cos(yr)
    ));
}

glm::vec3 DeveloperMode::GetEditorRight() const {
    return glm::normalize(glm::cross(GetEditorForward(), glm::vec3(0.0f, 1.0f, 0.0f)));
}

glm::mat4 DeveloperMode::GetEditorViewMatrix() const {
    return glm::lookAt(editorCamPos, editorCamPos + GetEditorForward(), glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::mat4 DeveloperMode::BuildObjectModelMatrix(const DevObject& obj) const {
    glm::mat4 m = glm::translate(glm::mat4(1.0f), obj.position);
    m = glm::rotate(m, glm::radians(obj.rotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
    m = glm::rotate(m, glm::radians(obj.rotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
    m = glm::rotate(m, glm::radians(obj.rotation.z), glm::vec3(0.0f, 0.0f, 1.0f));
    if (obj.assetIndex >= 0 && obj.assetIndex < static_cast<int>(assets.size())) {
        const DevAsset& a = assets[obj.assetIndex];
        m = glm::scale(m, obj.scale * a.defaultScale);
        m = glm::translate(m, a.pivotShift);
    } else {
        m = glm::scale(m, obj.scale);
    }
    return m;
}

void DeveloperMode::GetObjectWorldAABB(const DevObject& obj, glm::vec3& outMin, glm::vec3& outMax) const {
    glm::vec3 localMin(-0.5f, 0.0f, -0.5f), localMax(0.5f, 1.0f, 0.5f);
    if (obj.assetIndex >= 0 && obj.assetIndex < static_cast<int>(assets.size())) {
        localMin = assets[obj.assetIndex].rawMin;
        localMax = assets[obj.assetIndex].rawMax;
    }
    glm::mat4 model = BuildObjectModelMatrix(obj);
    glm::vec3 mn(1e9f), mx(-1e9f);
    for (int ix = 0; ix < 2; ++ix)
        for (int iy = 0; iy < 2; ++iy)
            for (int iz = 0; iz < 2; ++iz) {
                glm::vec3 corner(
                    ix ? localMax.x : localMin.x,
                    iy ? localMax.y : localMin.y,
                    iz ? localMax.z : localMin.z
                );
                glm::vec3 wc = glm::vec3(model * glm::vec4(corner, 1.0f));
                mn = glm::min(mn, wc);
                mx = glm::max(mx, wc);
            }
    outMin = mn;
    outMax = mx;
}

bool DeveloperMode::IsPointInViewport(float mx, float my, int winW, int winH) const {
    return mx > m_LeftPanelWidth && mx < (winW - m_RightPanelWidth) &&
           my > m_TopBarHeight   && my < static_cast<float>(winH);
}

DevRay DeveloperMode::BuildRay(float mx, float my, int winW, int winH) const {
    float nx = (2.0f * mx) / std::max(1, winW) - 1.0f;
    float ny = 1.0f - (2.0f * my) / std::max(1, winH);
    float aspect = static_cast<float>(std::max(1, winW)) / static_cast<float>(std::max(1, winH));
    glm::mat4 proj = glm::perspective(glm::radians(editorFov), aspect, editorNear, 600.0f);
    glm::mat4 view = GetEditorViewMatrix();
    glm::mat4 invVP = glm::inverse(proj * view);

    glm::vec4 pNear = invVP * glm::vec4(nx, ny, -1.0f, 1.0f);
    glm::vec4 pFar  = invVP * glm::vec4(nx, ny,  1.0f, 1.0f);
    pNear /= pNear.w;
    pFar  /= pFar.w;
    return { glm::vec3(pNear), glm::normalize(glm::vec3(pFar - pNear)) };
}

bool DeveloperMode::IntersectRayPlaneY(const DevRay& ray, float planeY, glm::vec3& outHit) const {
    if (std::abs(ray.dir.y) < 1e-5f) return false;
    float t = (planeY - ray.origin.y) / ray.dir.y;
    if (t < 0.0f || t > 350.0f) return false;
    outHit = ray.origin + ray.dir * t;
    return true;
}

bool DeveloperMode::IntersectRayPlane(const DevRay& ray, const glm::vec3& planePos,
                                      const glm::vec3& planeNormal, glm::vec3& outHit) const {
    float denom = glm::dot(ray.dir, planeNormal);
    if (std::abs(denom) < 1e-5f) return false;
    float t = glm::dot(planePos - ray.origin, planeNormal) / denom;
    if (t < 0.0f || t > 500.0f) return false;
    outHit = ray.origin + ray.dir * t;
    return true;
}

bool DeveloperMode::IntersectRayAABB(const DevRay& ray, const glm::vec3& minB,
                                     const glm::vec3& maxB, float& outT) const {
    float tmin = 0.0f;
    float tmax = 1e9f;
    for (int i = 0; i < 3; ++i) {
        if (std::abs(ray.dir[i]) < 1e-6f) {
            if (ray.origin[i] < minB[i] || ray.origin[i] > maxB[i]) return false;
        } else {
            float invD = 1.0f / ray.dir[i];
            float t1 = (minB[i] - ray.origin[i]) * invD;
            float t2 = (maxB[i] - ray.origin[i]) * invD;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    outT = tmin;
    return true;
}

float DeveloperMode::GetGizmoScale(const glm::vec3& objPos) const {
    float d = glm::length(editorCamPos - objPos);
    return glm::clamp(d * 0.16f, 0.7f, 6.0f);
}

int DeveloperMode::PickGizmoAxis(const DevRay& ray, const DevObject& obj) const {
    if (tool == DevTool::Select) return -1;
    float gScale = GetGizmoScale(obj.position);
    const glm::vec3 axes[3] = { {1,0,0}, {0,1,0}, {0,0,1} };

    int bestAxis = -1;
    float bestDist = gScale * 0.20f;

    if (tool == DevTool::Move || tool == DevTool::Scale) {
        for (int i = 0; i < 3; ++i) {
            float lineT = 0.0f, dist = 0.0f;
            if (ClosestLineParamToRay(ray, obj.position, axes[i], lineT, dist)) {
                if (lineT >= -0.05f && lineT <= gScale * 1.25f && dist < bestDist) {
                    bestDist = dist;
                    bestAxis = i;
                }
            }
        }
    } else if (tool == DevTool::Rotate) {
        float radius = gScale * 0.95f;
        for (int i = 0; i < 3; ++i) {
            glm::vec3 hit;
            if (IntersectRayPlane(ray, obj.position, axes[i], hit)) {
                float radialErr = std::abs(glm::length(hit - obj.position) - radius);
                if (radialErr < gScale * 0.14f && radialErr < bestDist) {
                    bestDist = radialErr;
                    bestAxis = i;
                }
            }
        }
    }
    return bestAxis;
}

int DeveloperMode::PickObject(const DevRay& ray) const {
    int hitIdx = -1;
    float closestT = 1e9f;
    for (size_t i = 0; i < objects.size(); ++i) {
        glm::vec3 mn, mx;
        GetObjectWorldAABB(objects[i], mn, mx);
        float t = 0.0f;
        if (IntersectRayAABB(ray, mn, mx, t) && t < closestT) {
            closestT = t;
            hitIdx = static_cast<int>(i);
        }
    }
    return hitIdx;
}

int DeveloperMode::SpawnObject(int assetIdx, const glm::vec3& worldPos) {
    if (assetIdx < 0 || assetIdx >= static_cast<int>(assets.size())) return -1;
    const DevAsset& a = assets[assetIdx];

    DevObject obj;
    obj.id = m_NextObjectId++;
    obj.assetIndex = assetIdx;
    obj.name = a.name + "_" + std::to_string(obj.id);
    obj.assetName = a.name;
    obj.sourceFile = a.sourceFile;
    obj.position = worldPos;
    if (snapEnabled) {
        obj.position.x = std::round(obj.position.x * 2.0f) * 0.5f;
        obj.position.z = std::round(obj.position.z * 2.0f) * 0.5f;
    }
    obj.position.y = GroundY(obj.position.x, obj.position.z);

    objects.push_back(std::move(obj));
    selectedIndex = static_cast<int>(objects.size()) - 1;
    SetStatus("Spawned " + objects.back().name);
    return selectedIndex;
}

void DeveloperMode::DuplicateSelected() {
    if (selectedIndex < 0 || selectedIndex >= static_cast<int>(objects.size())) return;
    DevObject copy = objects[selectedIndex];
    copy.id = m_NextObjectId++;
    copy.name = copy.assetName + "_" + std::to_string(copy.id);
    copy.position.x += 1.5f;
    objects.push_back(std::move(copy));
    selectedIndex = static_cast<int>(objects.size()) - 1;
    SetStatus("Duplicated object");
}

void DeveloperMode::DeleteSelected() {
    if (selectedIndex < 0 || selectedIndex >= static_cast<int>(objects.size())) return;
    std::string removed = objects[selectedIndex].name;
    objects.erase(objects.begin() + selectedIndex);
    selectedIndex = objects.empty() ? -1 : std::min(selectedIndex, static_cast<int>(objects.size()) - 1);
    SetStatus("Deleted " + removed);
}

void DeveloperMode::DropSelectedToGround() {
    if (selectedIndex < 0 || selectedIndex >= static_cast<int>(objects.size())) return;
    glm::vec3 mn, mx;
    GetObjectWorldAABB(objects[selectedIndex], mn, mx);
    const glm::vec3 pos = objects[selectedIndex].position;
    objects[selectedIndex].position.y -= (mn.y - GroundY(pos.x, pos.z));
    SetStatus("Dropped to terrain");
}

void DeveloperMode::FocusSelected() {
    if (selectedIndex < 0 || selectedIndex >= static_cast<int>(objects.size())) return;
    glm::vec3 mn, mx;
    GetObjectWorldAABB(objects[selectedIndex], mn, mx);
    glm::vec3 center = (mn + mx) * 0.5f;
    float radius = std::max(2.0f, glm::length(mx - mn) * 0.65f);
    editorCamPos = center - GetEditorForward() * (radius * 2.2f);
}

void DeveloperMode::Update(GLFWwindow* win, float dt, int winW, int winH,
                           const Character& /*remy*/, Settings& settings) {
    if (!active) return;

    if (m_StatusTimer > 0.0f) m_StatusTimer -= dt;
    RefreshColliders();

    ImGuiIO& io = ImGui::GetIO();
    double mxD = 0.0, myD = 0.0;
    glfwGetCursorPos(win, &mxD, &myD);
    float mx = static_cast<float>(mxD);
    float my = static_cast<float>(myD);
    bool inViewport = IsPointInViewport(mx, my, winW, winH);
    DevRay ray = BuildRay(mx, my, winW, winH);
    m_HasHoverHit = inViewport && IntersectTerrain(ray, m_HoverHitPos);

    // 1. Free-fly Editor Camera while holding Right Mouse Button
    bool rmbDown = (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS);
    if (rmbDown && (m_RmbLooking || inViewport)) {
        if (!m_RmbLooking) {
            m_RmbLooking = true;
            m_LastMouseX = mxD;
            m_LastMouseY = myD;
        } else {
            float dx = static_cast<float>(mxD - m_LastMouseX);
            float dy = static_cast<float>(myD - m_LastMouseY);
            m_LastMouseX = mxD;
            m_LastMouseY = myD;
            editorYaw -= dx * 0.16f;
            editorPitch = glm::clamp(editorPitch - dy * 0.16f, -85.0f, 85.0f);
        }

        float speed = editorMoveSpeed * (glfwGetKey(win, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ? 2.5f : 1.0f);
        glm::vec3 fwd = GetEditorForward();
        glm::vec3 right = GetEditorRight();
        if (glfwGetKey(win, GLFW_KEY_W) == GLFW_PRESS) editorCamPos += fwd * speed * dt;
        if (glfwGetKey(win, GLFW_KEY_S) == GLFW_PRESS) editorCamPos -= fwd * speed * dt;
        if (glfwGetKey(win, GLFW_KEY_D) == GLFW_PRESS) editorCamPos += right * speed * dt;
        if (glfwGetKey(win, GLFW_KEY_A) == GLFW_PRESS) editorCamPos -= right * speed * dt;
        if (glfwGetKey(win, GLFW_KEY_E) == GLFW_PRESS) editorCamPos.y += speed * dt;
        if (glfwGetKey(win, GLFW_KEY_Q) == GLFW_PRESS) editorCamPos.y -= speed * dt;
    } else {
        m_RmbLooking = false;
    }

    // Mouse wheel zoom when over viewport
    if (inViewport && !io.WantCaptureMouse && io.MouseWheel != 0.0f) {
        editorCamPos += GetEditorForward() * (io.MouseWheel * 1.8f);
    }

    // 2. Editor Hotkeys (only when not typing in Properties and not flying)
    if (!io.WantTextInput && !m_RmbLooking) {
        const int keys[6] = { GLFW_KEY_Q, GLFW_KEY_1, GLFW_KEY_2, GLFW_KEY_3, GLFW_KEY_F, GLFW_KEY_4 };
        for (int i = 0; i < 6; ++i) {
            bool down = (glfwGetKey(win, keys[i]) == GLFW_PRESS);
            if (down && !m_HotkeysPrev[i]) {
                if (i == 0) tool = DevTool::Select;
                else if (i == 1) tool = DevTool::Move;
                else if (i == 2) tool = DevTool::Rotate;
                else if (i == 3) tool = DevTool::Scale;
                else if (i == 4) FocusSelected();
                else if (i == 5) tool = DevTool::Terrain;
            }
            m_HotkeysPrev[i] = down;
        }
        bool delDown = (glfwGetKey(win, GLFW_KEY_DELETE) == GLFW_PRESS);
        if (delDown && !m_DelPrev) DeleteSelected();
        m_DelPrev = delDown;
    }

    // 3. Toolbox Drag-and-Drop Ghost Preview + Spawn on Drop
    if (m_DraggingAssetIdx >= 0) {
        if (inViewport && IntersectTerrain(ray, m_GhostPos)) {
            if (snapEnabled) {
                m_GhostPos.x = std::round(m_GhostPos.x * 2.0f) * 0.5f;
                m_GhostPos.z = std::round(m_GhostPos.z * 2.0f) * 0.5f;
                m_GhostPos.y = GroundY(m_GhostPos.x, m_GhostPos.z);
            }
            m_HasGhostPos = true;
        } else {
            m_HasGhostPos = false;
        }

        if (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) != GLFW_PRESS) {
            if (m_HasGhostPos) {
                SpawnObject(m_DraggingAssetIdx, m_GhostPos);
            }
            m_DraggingAssetIdx = -1;
            m_HasGhostPos = false;
        }
        return;
    }

    // 3b. Terrain tool (Fill Grass / Mountain / sculpt brushes)
    if (tool == DevTool::Terrain && world) {
        HandleTerrainTool(win, ray, inViewport, dt);
        settings.fogDensity = glm::clamp(env.fogColorDens.w, 0.0f, 0.05f);
        return;
    }
    m_HasBrushPos = false;

    // 4. Gizmo Dragging & Object Selection
    bool lmbDown = (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
    bool lmbClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const glm::vec3 axes[3] = { {1,0,0}, {0,1,0}, {0,0,1} };

    if (m_GizmoDragging) {
        if (!lmbDown || selectedIndex < 0 || selectedIndex >= static_cast<int>(objects.size())) {
            m_GizmoDragging = false;
            m_ActiveAxis = -1;
        } else {
            DevObject& obj = objects[selectedIndex];
            glm::vec3 axis = axes[m_ActiveAxis];
            if (tool == DevTool::Move) {
                float curT = 0.0f, dist = 0.0f;
                if (ClosestLineParamToRay(ray, m_DragStartPos, axis, curT, dist)) {
                    float delta = curT - m_DragStartAxisParam;
                    if (snapEnabled) delta = std::round(delta * 2.0f) * 0.5f;
                    obj.position = m_DragStartPos + axis * delta;
                }
            } else if (tool == DevTool::Scale) {
                float curT = 0.0f, dist = 0.0f;
                if (ClosestLineParamToRay(ray, m_DragStartPos, axis, curT, dist)) {
                    float delta = curT - m_DragStartAxisParam;
                    float gScale = std::max(0.5f, GetGizmoScale(m_DragStartPos));
                    float factor = delta / gScale;
                    if (uniformScale) {
                        float baseVal = m_DragStartScale[m_ActiveAxis];
                        float ratio = std::max(0.05f, (baseVal + factor) / std::max(0.01f, baseVal));
                        obj.scale = glm::max(m_DragStartScale * ratio, glm::vec3(0.01f));
                    } else {
                        obj.scale = m_DragStartScale;
                        obj.scale[m_ActiveAxis] = std::max(0.01f, m_DragStartScale[m_ActiveAxis] + factor);
                    }
                }
            } else if (tool == DevTool::Rotate) {
                glm::vec3 hit;
                if (IntersectRayPlane(ray, m_DragStartPos, axis, hit)) {
                    glm::vec3 v = hit - m_DragStartPos;
                    float angle = 0.0f;
                    if (m_ActiveAxis == 0) angle = std::atan2(v.z, v.y);
                    else if (m_ActiveAxis == 1) angle = std::atan2(v.x, v.z);
                    else angle = std::atan2(v.y, v.x);

                    float deltaDeg = glm::degrees(angle - m_DragStartAngle);
                    if (snapEnabled) deltaDeg = std::round(deltaDeg / 15.0f) * 15.0f;
                    obj.rotation = m_DragStartRot;
                    obj.rotation[m_ActiveAxis] = m_DragStartRot[m_ActiveAxis] + deltaDeg;
                }
            }
        }
    } else if (lmbClicked && inViewport && !m_RmbLooking) {
        // Priority 1: grab gizmo axis of currently selected object
        if (selectedIndex >= 0 && selectedIndex < static_cast<int>(objects.size())) {
            int pickedAxis = PickGizmoAxis(ray, objects[selectedIndex]);
            if (pickedAxis >= 0) {
                DevObject& obj = objects[selectedIndex];
                m_GizmoDragging = true;
                m_ActiveAxis = pickedAxis;
                m_DragStartPos = obj.position;
                m_DragStartRot = obj.rotation;
                m_DragStartScale = obj.scale;

                if (tool == DevTool::Move || tool == DevTool::Scale) {
                    float dummyDist = 0.0f;
                    ClosestLineParamToRay(ray, obj.position, axes[pickedAxis], m_DragStartAxisParam, dummyDist);
                } else if (tool == DevTool::Rotate) {
                    glm::vec3 hit;
                    if (IntersectRayPlane(ray, obj.position, axes[pickedAxis], hit)) {
                        glm::vec3 v = hit - obj.position;
                        if (pickedAxis == 0) m_DragStartAngle = std::atan2(v.z, v.y);
                        else if (pickedAxis == 1) m_DragStartAngle = std::atan2(v.x, v.z);
                        else m_DragStartAngle = std::atan2(v.y, v.x);
                    }
                }
                return;
            }
        }

        // Priority 2: pick any placed object AABB
        selectedIndex = PickObject(ray);
    }

    // Keep Settings fogDensity in sync with Environment Vec4
    settings.fogDensity = glm::clamp(env.fogColorDens.w, 0.0f, 0.05f);
}

void DeveloperMode::DrawUI(int winW, int winH, float fps, const Character& remy,
                           Settings& settings, bool& settingsChanged) {
    if (!active) return;

    ApplyDevImGuiStyle();
    const float topH = m_TopBarHeight;
    const float leftW = m_LeftPanelWidth;
    const float rightW = m_RightPanelWidth;
    const float panelH = std::max(100.0f, static_cast<float>(winH) - topH);

    // ------------------------------------------------------------------
    // 1. TOP RIBBON BAR (Subtabs: Home | View)
    // ------------------------------------------------------------------
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(winW), topH), ImGuiCond_Always);
    ImGui::Begin("##DevTopBar", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                 ImGuiWindowFlags_NoScrollbar);

    ImGui::TextColored(ImVec4(0.231f, 0.510f, 0.965f, 1.0f), "DEV MODE [F8]");
    ImGui::SameLine(0.0f, 18.0f);

    if (ImGui::BeginTabBar("##DevRibbonTabs")) {
        if (ImGui::BeginTabItem("Home")) {
            m_ActiveRibbonTab = 0;
            if (ActiveButton("Select [Q]", tool == DevTool::Select, ImVec2(92, 32))) tool = DevTool::Select;
            ImGui::SameLine();
            if (ActiveButton("Move [1]", tool == DevTool::Move, ImVec2(88, 32))) tool = DevTool::Move;
            ImGui::SameLine();
            if (ActiveButton("Rotate [2]", tool == DevTool::Rotate, ImVec2(92, 32))) tool = DevTool::Rotate;
            ImGui::SameLine();
            if (ActiveButton("Scale [3]", tool == DevTool::Scale, ImVec2(88, 32))) tool = DevTool::Scale;
            ImGui::SameLine();
            if (ActiveButton("Terrain [4]", tool == DevTool::Terrain, ImVec2(96, 32))) tool = DevTool::Terrain;

            ImGui::SameLine(0.0f, 18.0f);
            if (ActiveButton(snapEnabled ? "Snap: ON" : "Snap: OFF", snapEnabled, ImVec2(86, 32))) snapEnabled = !snapEnabled;
            ImGui::SameLine();
            if (ImGui::Button("Duplicate", ImVec2(82, 32))) DuplicateSelected();
            ImGui::SameLine();
            if (ImGui::Button("Delete", ImVec2(68, 32))) DeleteSelected();

            ImGui::SameLine(0.0f, 18.0f);
            if (ImGui::Button("Save Map", ImVec2(82, 32))) SaveScene("map_scene.txt");
            ImGui::SameLine();
            if (ImGui::Button("Load Map", ImVec2(82, 32))) LoadScene("map_scene.txt");
            ImGui::SameLine(0.0f, 18.0f);
            if (ImGui::Button("Exit [F8]", ImVec2(82, 32))) active = false;

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("View")) {
            m_ActiveRibbonTab = 1;
            if (ActiveButton(debugMode ? "Debug Mode: ON" : "Debug Mode: OFF", debugMode, ImVec2(142, 32))) {
                debugMode = !debugMode;
                SetStatus(debugMode ? "Debug Mode Enabled" : "Debug Mode Disabled");
            }
            ImGui::SameLine(0.0f, 14.0f);
            ImGui::Checkbox("Grid", &showGrid);
            ImGui::SameLine();
            ImGui::Checkbox("AABBs", &showAABBs);
            ImGui::SameLine();
            ImGui::Checkbox("Telemetry", &showTelemetry);
            ImGui::SameLine();
            ImGui::Checkbox("Wireframe", &wireframe);
            ImGui::SameLine();
            ImGui::Checkbox("Colliders", &showColliders);

            ImGui::SameLine(0.0f, 18.0f);
            if (ImGui::Button("Focus [F]", ImVec2(84, 32))) FocusSelected();
            ImGui::SameLine();
            if (ImGui::Button("Reset Cam", ImVec2(88, 32))) {
                editorCamPos = glm::vec3(0.0f, 4.5f, 9.0f);
                editorYaw = 180.0f;
                editorPitch = -22.0f;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reload Models", ImVec2(98, 32))) ReloadAssets("model/obj");

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Terrain")) {
            if (m_ActiveRibbonTab != 2) {
                m_ActiveRibbonTab = 2;
                tool = DevTool::Terrain;      // opening the tab activates the terrain tool
            }
            struct BrushBtn { const char* label; TerrainBrush brush; };
            const BrushBtn btns[] = {
                { "Fill Grass", TerrainBrush::FillGrass }, { "Erase Grass", TerrainBrush::EraseGrass },
                { "Mountain", TerrainBrush::Mountain },    { "Raise", TerrainBrush::Raise },
                { "Lower", TerrainBrush::Lower },          { "Smooth", TerrainBrush::Smooth },
                { "Flatten", TerrainBrush::Flatten }
            };
            for (size_t b = 0; b < sizeof(btns) / sizeof(btns[0]); ++b) {
                if (b > 0) ImGui::SameLine();
                bool on = (tool == DevTool::Terrain && terrainBrush == btns[b].brush);
                if (ActiveButton(btns[b].label, on, ImVec2(94, 32))) {
                    terrainBrush = btns[b].brush;
                    tool = DevTool::Terrain;
                }
            }
            ImGui::SameLine(0.0f, 18.0f);
            if (ActiveButton(brushSquare ? "Shape: Block" : "Shape: Circle", false, ImVec2(112, 32))) brushSquare = !brushSquare;
            ImGui::SameLine();
            if (ImGui::Button("Save Terrain", ImVec2(100, 32)) && world) {
                world->Save("terrain.dat");
                SetStatus("Terrain saved");
            }
            ImGui::TextDisabled("Hold Left Mouse on the map to paint  |  Mountain = click to stamp  |  Settings in the right panel");

            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    if (m_StatusTimer > 0.0f && !m_StatusMessage.empty()) {
        ImGui::SetCursorPos(ImVec2(static_cast<float>(winW) - 340.0f, 8.0f));
        ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), "%s", m_StatusMessage.c_str());
    }
    ImGui::End();

    // ------------------------------------------------------------------
    // 2. LEFT PANEL: TOOLBOX (All 3D Models + Textures + Scene Objects)
    // ------------------------------------------------------------------
    ImGui::SetNextWindowPos(ImVec2(0.0f, topH), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(leftW, panelH), ImGuiCond_Always);
    ImGui::Begin("Toolbox", nullptr,
                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

    if (ImGui::Button("Reload", ImVec2(72, 24))) ReloadAssets("model/obj");
    ImGui::SameLine();
    ImGui::TextDisabled("%zu models | %zu tex", assets.size(), m_TextureEntries.size());
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##FilterModels", "Search object name...", m_SearchFilter, sizeof(m_SearchFilter));

    std::string filterLower = ToLower(m_SearchFilter);
    float toolboxListH = panelH * 0.50f;
    ImGui::BeginChild("##AssetList", ImVec2(0.0f, toolboxListH), true);

    if (assets.empty()) {
        ImGui::TextWrapped("No supported 3D models found in model/obj/. Add .obj, .fbx, .glb, .gltf, .dae, .blend, .ply, or .stl files and click Reload.");
    } else {
        for (size_t i = 0; i < assets.size(); ++i) {
            const DevAsset& a = assets[i];
            if (!filterLower.empty() &&
                ToLower(a.name).find(filterLower) == std::string::npos &&
                ToLower(a.sourceFile).find(filterLower) == std::string::npos) {
                continue;
            }

            ImGui::PushID(static_cast<int>(i));
            bool isDragged = (m_DraggingAssetIdx == static_cast<int>(i));
            ImVec2 rowStart = ImGui::GetCursorScreenPos();
            float rowW = ImGui::GetContentRegionAvail().x;
            float rowH = 38.0f;

            if (ImGui::Selectable("##modelRow", isDragged, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(rowW, rowH))) {
                if (ImGui::IsMouseDoubleClicked(0)) {
                    glm::vec3 spawnPos = editorCamPos + GetEditorForward() * 8.0f;
                    spawnPos.y = 0.0f;
                    SpawnObject(static_cast<int>(i), spawnPos);
                }
            }

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                int idx = static_cast<int>(i);
                ImGui::SetDragDropPayload("DEV_OBJ_ASSET", &idx, sizeof(int));
                m_DraggingAssetIdx = idx;
                ImGui::Text("Drop on map: %s", a.name.c_str());
                ImGui::EndDragDropSource();
            }

            // Draw thumbnail + object name overlay cleanly inside row
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (a.previewTex) {
                dl->AddImage((ImTextureID)(uintptr_t)a.previewTex,
                             ImVec2(rowStart.x + 4, rowStart.y + 3),
                             ImVec2(rowStart.x + 36, rowStart.y + 35));
            } else {
                dl->AddRectFilled(ImVec2(rowStart.x + 4, rowStart.y + 3),
                                  ImVec2(rowStart.x + 36, rowStart.y + 35),
                                  IM_COL32(37, 99, 235, 110), 4.0f);
                dl->AddText(ImVec2(rowStart.x + 10, rowStart.y + 11), IM_COL32(220, 232, 255, 255), "3D");
            }
            dl->AddText(ImVec2(rowStart.x + 44, rowStart.y + 4), IM_COL32(235, 240, 250, 255), a.name.c_str());
            char subInfo[96];
            std::snprintf(subInfo, sizeof(subInfo), "%s  (%d tris)", a.sourceFile.c_str(), a.triangleCount);
            dl->AddText(ImVec2(rowStart.x + 44, rowStart.y + 20), IM_COL32(138, 152, 178, 255), subInfo);

            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    // Compact loaded textures preview from the model root Texture folder/
    if (ImGui::CollapsingHeader("Textures (model/obj/Texture)")) {
        ImGui::BeginChild("##TexStrip", ImVec2(0.0f, 82.0f), true, ImGuiWindowFlags_HorizontalScrollbar);
        for (size_t i = 0; i < m_TextureEntries.size(); ++i) {
            if (i > 0) ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::Image((ImTextureID)(uintptr_t)m_TextureEntries[i].texID, ImVec2(48, 48));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m_TextureEntries[i].name.c_str());
            ImGui::EndGroup();
        }
        ImGui::EndChild();
    }

    ImGui::Separator();
    ImGui::Text("Scene Objects (%zu)", objects.size());
    ImGui::BeginChild("##SceneExplorer", ImVec2(0.0f, 0.0f), true);
    int pendingDelete = -1;
    for (size_t i = 0; i < objects.size(); ++i) {
        ImGui::PushID(objects[i].id);
        bool sel = (selectedIndex == static_cast<int>(i));
        if (ImGui::Selectable(objects[i].name.c_str(), sel, 0, ImVec2(ImGui::GetContentRegionAvail().x - 26.0f, 0.0f))) {
            selectedIndex = static_cast<int>(i);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) pendingDelete = static_cast<int>(i);
        ImGui::PopID();
    }
    if (pendingDelete >= 0) {
        selectedIndex = pendingDelete;
        DeleteSelected();
    }
    ImGui::EndChild();
    ImGui::End();

    // ------------------------------------------------------------------
    // 3. RIGHT PANEL: PROPERTIES (Vector3 & Vector4 Config)
    // ------------------------------------------------------------------
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(winW) - rightW, topH), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rightW, panelH), ImGuiCond_Always);
    ImGui::Begin("Properties", nullptr,
                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

    if (tool == DevTool::Terrain && world) {
        DrawTerrainPanel();
    } else if (selectedIndex >= 0 && selectedIndex < static_cast<int>(objects.size())) {
        DevObject& obj = objects[selectedIndex];
        char nameBuf[128] = {};
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", obj.name.c_str());
        ImGui::TextDisabled("Object ID #%d  |  %s", obj.id, obj.sourceFile.c_str());
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##ObjName", nameBuf, sizeof(nameBuf))) {
            obj.name = nameBuf;
        }

        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.35f, 0.65f, 1.0f, 1.0f), "Transform (Vector3)");

        ImGui::Text("Position (X, Y, Z)");
        ImGui::SetNextItemWidth(-32.0f);
        ImGui::DragFloat3("##PosVec3", glm::value_ptr(obj.position), 0.05f, -500.0f, 500.0f, "%.2f");
        ImGui::SameLine();
        if (ImGui::SmallButton("R##pos")) obj.position = glm::vec3(0.0f);

        ImGui::Text("Rotation (Pitch, Yaw, Roll)");
        ImGui::SetNextItemWidth(-32.0f);
        ImGui::DragFloat3("##RotVec3", glm::value_ptr(obj.rotation), 0.5f, -360.0f, 360.0f, "%.1f");
        ImGui::SameLine();
        if (ImGui::SmallButton("R##rot")) obj.rotation = glm::vec3(0.0f);

        ImGui::Text("Scale (X, Y, Z)");
        glm::vec3 prevScale = obj.scale;
        ImGui::SetNextItemWidth(-32.0f);
        if (ImGui::DragFloat3("##ScaleVec3", glm::value_ptr(obj.scale), 0.02f, 0.01f, 50.0f, "%.2f")) {
            if (uniformScale) {
                for (int k = 0; k < 3; ++k) {
                    if (std::abs(obj.scale[k] - prevScale[k]) > 1e-5f) {
                        obj.scale = glm::vec3(std::max(0.01f, obj.scale[k]));
                        break;
                    }
                }
            }
            obj.scale = glm::max(obj.scale, glm::vec3(0.01f));
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("R##scl")) obj.scale = glm::vec3(1.0f);
        ImGui::Checkbox("Uniform Scale", &uniformScale);
        ImGui::Checkbox("Has Collision", &obj.collisionEnabled);

        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.35f, 0.65f, 1.0f, 1.0f), "Material & Config (Vector4)");

        ImGui::Text("Color Tint (R, G, B, A)");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::DragFloat4("##ColorVec4", glm::value_ptr(obj.colorTint), 0.01f, 0.0f, 2.0f, "%.2f");
        ImGui::ColorEdit4("##ColorPick4", glm::value_ptr(obj.colorTint));

        ImGui::Spacing();
        ImGui::Text("Mat Params (Rough, Metal, Cut, Emit)");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::DragFloat4("##MatVec4", glm::value_ptr(obj.materialParams), 0.01f, 0.0f, 5.0f, "%.2f");
        obj.materialParams.x = glm::clamp(obj.materialParams.x, 0.05f, 1.0f);
        obj.materialParams.y = glm::clamp(obj.materialParams.y, 0.0f, 1.0f);
        obj.materialParams.z = glm::clamp(obj.materialParams.z, 0.0f, 0.99f);
        obj.materialParams.w = glm::clamp(obj.materialParams.w, 0.0f, 10.0f);

        ImGui::Spacing();
        ImGui::Text("Custom Vector4 (X, Y, Z, W)");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::DragFloat4("##CustomVec4", glm::value_ptr(obj.customVec4), 0.05f, -1000.0f, 1000.0f, "%.2f");

        ImGui::Separator();
        if (ImGui::Button("Drop to Ground", ImVec2(-1.0f, 28.0f))) DropSelectedToGround();
        if (ImGui::Button("Focus [F]", ImVec2(-1.0f, 26.0f))) FocusSelected();
        if (ImGui::Button("Duplicate", ImVec2(-1.0f, 26.0f))) DuplicateSelected();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.14f, 0.16f, 1.0f));
        if (ImGui::Button("Delete Object", ImVec2(-1.0f, 28.0f))) DeleteSelected();
        ImGui::PopStyleColor();
    } else {
        ImGui::TextColored(ImVec4(0.35f, 0.65f, 1.0f, 1.0f), "World Environment");
        ImGui::TextDisabled("Select an object or drag from Toolbox");

        ImGui::Spacing();
        ImGui::Text("Sun Direction (Vector3)");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::DragFloat3("##SunDir", glm::value_ptr(env.sunDirection), 0.02f, -1.0f, 1.0f, "%.2f")) {
            if (glm::length(env.sunDirection) > 0.001f) {
                env.sunDirection = glm::normalize(env.sunDirection);
            }
        }

        ImGui::Spacing();
        ImGui::Text("Sun Color / Intensity (Vector4)");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::DragFloat4("##SunCol", glm::value_ptr(env.sunColor), 0.05f, 0.0f, 10.0f, "%.2f");
        ImGui::ColorEdit3("##SunPick", glm::value_ptr(env.sunColor));

        ImGui::Spacing();
        ImGui::Text("Fog Color / Density (Vector4)");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::DragFloat4("##FogCol", glm::value_ptr(env.fogColorDens), 0.005f, 0.0f, 1.0f, "%.4f")) {
            settings.fogDensity = glm::clamp(env.fogColorDens.w, 0.0f, 0.05f);
            settingsChanged = true;
        }
        ImGui::ColorEdit3("##FogPick", glm::value_ptr(env.fogColorDens));

        ImGui::Separator();
        ImGui::TextWrapped("Controls:\n- Drag object from left Toolbox onto map\n- Hold Right Click + WASD/QE to fly\n- Scroll wheel to zoom\n- 1/2/3: Move/Rotate/Scale gizmo\n- F8: Exit Developer Mode");
    }

    ImGui::End();

    // ------------------------------------------------------------------
    // 4. DEBUG MODE TELEMETRY HUD (shown only when View -> Debug Mode ON)
    // ------------------------------------------------------------------
    if (debugMode && showTelemetry) {
        ImGui::SetNextWindowPos(ImVec2(leftW + 10.0f, topH + 10.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.55f);
        ImGui::Begin("##DevTelemetry", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs);
        ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.55f, 1.0f), "DEBUG TELEMETRY");
        ImGui::Text("FPS: %.0f  (%.2f ms)", fps, fps > 0.1f ? 1000.0f / fps : 0.0f);
        ImGui::Text("Cam: (%.1f, %.1f, %.1f)  Yaw %.0f  Pitch %.0f",
                    editorCamPos.x, editorCamPos.y, editorCamPos.z, editorYaw, editorPitch);
        ImGui::Text("Remy: (%.1f, %.1f, %.1f)  Grounded: %s",
                    remy.position.x, remy.position.y, remy.position.z, remy.isGrounded ? "Yes" : "No");
        ImGui::Text("Scene: %zu objs | %d draw calls | %d tris",
                    objects.size(), lastDrawCalls, lastTriangles);
        ImGui::Text("Hitbox: r %.2f  h %.2f  |  %zu collider boxes",
                    remy.hitbox.radius, remy.hitbox.height, m_WorldBoxes.size());
        if (m_HasHoverHit) {
            ImGui::Text("Ground Hit: (%.2f, %.2f, %.2f)", m_HoverHitPos.x, m_HoverHitPos.y, m_HoverHitPos.z);
        }
        ImGui::End();
    }
}

void DeveloperMode::DrawMeshList(const DevObject& obj, GLuint shaderProgram, bool shadowPass,
                                 const glm::vec4& overrideTint, int& drawCalls, int& triangles) const {
    if (obj.assetIndex < 0 || obj.assetIndex >= static_cast<int>(assets.size())) return;
    const DevAsset& asset = assets[obj.assetIndex];
    glm::mat4 model = BuildObjectModelMatrix(obj);

    glUniformMatrix4fv(glGetUniformLocation(shaderProgram, "uModel"), 1, GL_FALSE, glm::value_ptr(model));
    if (shadowPass) {
        glUniform1i(glGetUniformLocation(shaderProgram, "uUseSkinning"), 0);
    }

    GLint locAlbedo   = glGetUniformLocation(shaderProgram, "uAlbedo");
    GLint locUseMap   = glGetUniformLocation(shaderProgram, "uUseAlbedoMap");
    GLint locMap      = glGetUniformLocation(shaderProgram, "uAlbedoMap");
    GLint locUseOp    = glGetUniformLocation(shaderProgram, "uUseOpacityMap");
    GLint locOpMap    = glGetUniformLocation(shaderProgram, "uOpacityMap");
    GLint locAlphaCut = glGetUniformLocation(shaderProgram, "uAlphaCutoff");

    glUniform1i(locMap, 1);
    glUniform1i(locOpMap, 2);
    glUniform1f(locAlphaCut, obj.materialParams.z);

    if (!shadowPass) {
        glUniform4fv(glGetUniformLocation(shaderProgram, "uColorTint"), 1, glm::value_ptr(overrideTint));
        glUniform1f(glGetUniformLocation(shaderProgram, "uRoughness"), obj.materialParams.x);
        glUniform1f(glGetUniformLocation(shaderProgram, "uMetallic"), obj.materialParams.y);
        glUniform1f(glGetUniformLocation(shaderProgram, "uEmissive"), obj.materialParams.w);
        glUniform1i(glGetUniformLocation(shaderProgram, "uHideHead"), 0);
    }

    for (int meshIdx : asset.meshIndices) {
        const DevMesh& m = m_MeshPool[meshIdx];
        if (locAlbedo >= 0) glUniform3fv(locAlbedo, 1, glm::value_ptr(m.diffuseColor));
        glUniform1i(locUseMap, m.hasAlbedoTex ? 1 : 0);
        glUniform1i(locUseOp, m.hasOpacityTex ? 1 : 0);

        if (m.hasAlbedoTex) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, m.albedoTex);
        }
        if (m.hasOpacityTex) {
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, m.opacityTex);
        }

        glBindVertexArray(m.VAO);
        glDrawElements(GL_TRIANGLES, m.indexCount, GL_UNSIGNED_INT, nullptr);
        ++drawCalls;
        triangles += m.indexCount / 3;
    }

    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
}

void DeveloperMode::DrawShadowPass(GLuint shadowShader, int& drawCalls, int& triangles) const {
    glDisable(GL_CULL_FACE);
    for (const auto& obj : objects) {
        if (obj.colorTint.a < 0.25f) continue;
        DrawMeshList(obj, shadowShader, true, obj.colorTint, drawCalls, triangles);
    }
}

void DeveloperMode::DrawOpaquePass(GLuint staticShader, int& drawCalls, int& triangles) const {
    glDisable(GL_CULL_FACE); // Double-sided foliage rendering for trees
    for (const auto& obj : objects) {
        if (obj.colorTint.a >= 0.99f) {
            DrawMeshList(obj, staticShader, false, obj.colorTint, drawCalls, triangles);
        }
    }
}

void DeveloperMode::DrawTransparentPass(GLuint staticShader, int& drawCalls, int& triangles) const {
    bool hasAny = (active && m_DraggingAssetIdx >= 0 && m_HasGhostPos);
    if (!hasAny) {
        for (const auto& obj : objects) {
            if (obj.colorTint.a < 0.99f) { hasAny = true; break; }
        }
    }
    if (!hasAny) return;

    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    for (const auto& obj : objects) {
        if (obj.colorTint.a < 0.99f) {
            DrawMeshList(obj, staticShader, false, obj.colorTint, drawCalls, triangles);
        }
    }

    if (active && m_DraggingAssetIdx >= 0 && m_HasGhostPos) {
        DevObject ghost;
        ghost.assetIndex = m_DraggingAssetIdx;
        ghost.position = m_GhostPos;
        ghost.materialParams = glm::vec4(0.8f, 0.0f, 0.35f, 0.25f);
        DrawMeshList(ghost, staticShader, false, glm::vec4(0.28f, 0.65f, 1.0f, 0.50f), drawCalls, triangles);
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void DeveloperMode::BuildDebugLines(std::vector<DevDebugVertex>& depthLines,
                                    std::vector<DevDebugVertex>& overlayLines,
                                    const Character& remy) const {
    if (!active) return;

    // 1. Debug Mode world grid, origin axes, and bounding boxes
    if (debugMode) {
        if (showGrid) {
            const float half = 40.0f;
            const float step = 2.0f;
            for (float v = -half; v <= half + 0.01f; v += step) {
                bool major = (std::abs(std::fmod(v, 10.0f)) < 0.01f);
                glm::vec4 col = major ? glm::vec4(0.35f, 0.45f, 0.62f, 0.70f)
                                      : glm::vec4(0.22f, 0.27f, 0.36f, 0.45f);
                for (float s = -half; s < half - 0.01f; s += step) {
                    PushLine(depthLines, { v, GroundY(v, s) + 0.04f, s }, { v, GroundY(v, s + step) + 0.04f, s + step }, col);
                    PushLine(depthLines, { s, GroundY(s, v) + 0.04f, v }, { s + step, GroundY(s + step, v) + 0.04f, v }, col);
                }
            }
            // World origin RGB axes
            PushLine(depthLines, { 0, 0.05f, 0 }, { 4.0f, 0.05f, 0 }, { 1, 0.2f, 0.2f, 1 });
            PushLine(depthLines, { 0, 0.05f, 0 }, { 0, 4.05f, 0 },    { 0.2f, 1, 0.3f, 1 });
            PushLine(depthLines, { 0, 0.05f, 0 }, { 0, 0.05f, 4.0f }, { 0.2f, 0.5f, 1, 1 });
        }

        if (showAABBs) {
            for (size_t i = 0; i < objects.size(); ++i) {
                glm::vec3 mn, mx;
                GetObjectWorldAABB(objects[i], mn, mx);
                bool sel = (static_cast<int>(i) == selectedIndex);
                PushBox(depthLines, mn, mx, sel ? glm::vec4(1.0f, 0.85f, 0.2f, 1.0f)
                                                : glm::vec4(0.30f, 0.68f, 1.0f, 0.55f));
            }
        }
    }

    // 1b. Collision debug: Remy's fitted hitbox capsule + every solid collider box
    if (debugMode && showColliders) {
        const glm::vec3 base = remy.GetHitboxBase();
        const float hr = remy.hitbox.radius;
        const float hh = remy.hitbox.height;
        const glm::vec4 hc(0.25f, 0.95f, 0.55f, 1.0f);
        const glm::vec3 U(1, 0, 0), V(0, 0, 1);
        PushCircle(overlayLines, base + glm::vec3(0, 0.02f, 0), U, V, hr, hc);
        PushCircle(overlayLines, base + glm::vec3(0, hh * 0.5f, 0), U, V, hr, hc);
        PushCircle(overlayLines, base + glm::vec3(0, hh, 0), U, V, hr, hc);
        for (int i = 0; i < 8; ++i) {
            float a = (static_cast<float>(i) / 8.0f) * 2.0f * kPi;
            glm::vec3 ring = (U * std::cos(a) + V * std::sin(a)) * hr;
            PushLine(overlayLines, base + ring + glm::vec3(0, 0.02f, 0), base + ring + glm::vec3(0, hh, 0), hc);
        }

        const glm::vec4 boxCol(1.0f, 0.55f, 0.10f, 0.85f);
        for (const auto& wb : m_WorldBoxes) {
            if (glm::distance(wb.center, editorCamPos) > 80.0f) continue;
            glm::vec3 cr[8];
            for (int k = 0; k < 8; ++k) {
                float sx = (k & 1) ? 1.0f : -1.0f;
                float sy = (k & 2) ? 1.0f : -1.0f;
                float sz = (k & 4) ? 1.0f : -1.0f;
                cr[k] = wb.center + wb.axis[0] * (wb.half.x * sx)
                                  + wb.axis[1] * (wb.half.y * sy)
                                  + wb.axis[2] * (wb.half.z * sz);
            }
            for (int k = 0; k < 8; ++k) {
                for (int bit = 0; bit < 3; ++bit) {
                    int j = k ^ (1 << bit);
                    if (j > k) PushLine(depthLines, cr[k], cr[j], boxCol);
                }
            }
        }
    }

    // 2. Drag-and-drop placement ring on the ground
    if (m_DraggingAssetIdx >= 0 && m_HasGhostPos) {
        PushCircle(overlayLines, m_GhostPos + glm::vec3(0, 0.06f, 0), {1,0,0}, {0,0,1}, 1.0f, {0.25f, 0.65f, 1.0f, 1.0f}, 36);
        PushLine(overlayLines, m_GhostPos + glm::vec3(-1.2f, 0.06f, 0), m_GhostPos + glm::vec3(1.2f, 0.06f, 0), {0.35f, 0.85f, 1.0f, 1.0f});
        PushLine(overlayLines, m_GhostPos + glm::vec3(0, 0.06f, -1.2f), m_GhostPos + glm::vec3(0, 0.06f, 1.2f), {0.35f, 0.85f, 1.0f, 1.0f});
    }

    // 2b. Terrain brush ring following the ground
    if (tool == DevTool::Terrain && world && m_HasBrushPos) {
        glm::vec4 ringCol(0.30f, 0.90f, 0.35f, 1.0f);
        switch (terrainBrush) {
        case TerrainBrush::EraseGrass: ringCol = glm::vec4(0.95f, 0.35f, 0.30f, 1.0f); break;
        case TerrainBrush::Mountain:   ringCol = glm::vec4(0.95f, 0.65f, 0.25f, 1.0f); break;
        case TerrainBrush::Raise:      ringCol = glm::vec4(0.35f, 0.75f, 1.00f, 1.0f); break;
        case TerrainBrush::Lower:      ringCol = glm::vec4(0.70f, 0.45f, 1.00f, 1.0f); break;
        case TerrainBrush::Smooth:     ringCol = glm::vec4(0.90f, 0.90f, 0.90f, 1.0f); break;
        case TerrainBrush::Flatten:    ringCol = glm::vec4(1.00f, 0.90f, 0.30f, 1.0f); break;
        default: break;
        }
        auto ringPoint = [&](float ang, float r, bool block) {
            float cs = std::cos(ang), sn = std::sin(ang);
            float px = cs * r, pz = sn * r;
            if (block) {
                float m = std::max(std::abs(cs), std::abs(sn));
                px = cs / m * r;
                pz = sn / m * r;
            }
            float x = m_BrushPos.x + px, z = m_BrushPos.z + pz;
            return glm::vec3(x, GroundY(x, z) + 0.15f, z);
        };
        const bool block = brushSquare && terrainBrush != TerrainBrush::Mountain;
        const int segs = 96;
        const float inner = brushRadius * (1.0f - glm::clamp(brushSoftness, 0.0f, 0.99f));
        for (int i = 0; i < segs; ++i) {
            float a0 = (static_cast<float>(i) / segs) * 2.0f * kPi;
            float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * kPi;
            PushLine(overlayLines, ringPoint(a0, brushRadius, block), ringPoint(a1, brushRadius, block), ringCol);
            if (inner > 0.5f && terrainBrush != TerrainBrush::Mountain) {
                glm::vec4 dim = ringCol; dim.a = 0.45f;
                PushLine(overlayLines, ringPoint(a0, inner, block), ringPoint(a1, inner, block), dim);
            }
        }
        PushLine(overlayLines, m_BrushPos + glm::vec3(0, 0.1f, 0), m_BrushPos + glm::vec3(0, 2.5f, 0), ringCol);
    }

    // 3. Transform Gizmo overlay for selected object
    if (selectedIndex >= 0 && selectedIndex < static_cast<int>(objects.size())) {
        const DevObject& obj = objects[selectedIndex];
        glm::vec3 mn, mx;
        GetObjectWorldAABB(obj, mn, mx);
        if (!debugMode) {
            PushBox(depthLines, mn, mx, { 0.25f, 0.60f, 1.0f, 0.75f });
        }

        if (tool != DevTool::Select && tool != DevTool::Terrain) {
            float gScale = GetGizmoScale(obj.position);
            glm::vec3 p = obj.position;
            const glm::vec3 dirs[3] = { {1,0,0}, {0,1,0}, {0,0,1} };
            const glm::vec4 baseCols[3] = {
                { 1.0f, 0.22f, 0.22f, 1.0f },
                { 0.22f, 1.0f, 0.30f, 1.0f },
                { 0.22f, 0.55f, 1.0f, 1.0f }
            };

            if (tool == DevTool::Move || tool == DevTool::Scale) {
                for (int i = 0; i < 3; ++i) {
                    glm::vec4 col = (m_GizmoDragging && m_ActiveAxis == i)
                        ? glm::vec4(1.0f, 0.92f, 0.2f, 1.0f) : baseCols[i];
                    glm::vec3 tip = p + dirs[i] * gScale;
                    PushLine(overlayLines, p, tip, col);
                    if (tool == DevTool::Move) {
                        glm::vec3 u = (i == 1) ? glm::vec3(1,0,0) : glm::vec3(0,1,0);
                        glm::vec3 v = glm::cross(dirs[i], u);
                        float h = gScale * 0.14f;
                        PushLine(overlayLines, tip, tip - dirs[i] * h + u * (h * 0.5f), col);
                        PushLine(overlayLines, tip, tip - dirs[i] * h - u * (h * 0.5f), col);
                        PushLine(overlayLines, tip, tip - dirs[i] * h + v * (h * 0.5f), col);
                        PushLine(overlayLines, tip, tip - dirs[i] * h - v * (h * 0.5f), col);
                    } else {
                        float r = gScale * 0.08f;
                        PushBox(overlayLines, tip - glm::vec3(r), tip + glm::vec3(r), col);
                    }
                }
            } else if (tool == DevTool::Rotate) {
                float radius = gScale * 0.95f;
                glm::vec4 cX = (m_GizmoDragging && m_ActiveAxis == 0) ? glm::vec4(1,0.92f,0.2f,1) : baseCols[0];
                glm::vec4 cY = (m_GizmoDragging && m_ActiveAxis == 1) ? glm::vec4(1,0.92f,0.2f,1) : baseCols[1];
                glm::vec4 cZ = (m_GizmoDragging && m_ActiveAxis == 2) ? glm::vec4(1,0.92f,0.2f,1) : baseCols[2];
                PushCircle(overlayLines, p, {0,1,0}, {0,0,1}, radius, cX);
                PushCircle(overlayLines, p, {1,0,0}, {0,0,1}, radius, cY);
                PushCircle(overlayLines, p, {1,0,0}, {0,1,0}, radius, cZ);
            }
        }
    }
}

void DeveloperMode::RefreshColliders() {
    std::vector<ColSig> sigs;
    sigs.reserve(objects.size());
    for (const auto& o : objects) {
        ColSig s;
        s.assetIndex = o.assetIndex;
        s.enabled = o.collisionEnabled;
        s.pos = o.position;
        s.rot = o.rotation;
        s.scl = o.scale;
        sigs.push_back(s);
    }
    if (!m_CollidersDirty && sigs == m_ColSigs) return;

    m_ColSigs = std::move(sigs);
    m_CollidersDirty = false;
    m_WorldBoxes.clear();
    m_ObjRanges.clear();

    for (const auto& o : objects) {
        if (!o.collisionEnabled) continue;
        if (o.assetIndex < 0 || o.assetIndex >= static_cast<int>(assets.size())) continue;
        const DevAsset& a = assets[o.assetIndex];
        if (a.colliders.empty()) continue;

        const glm::mat4 model = BuildObjectModelMatrix(o);
        ObjColRange rg;
        rg.first = static_cast<int>(m_WorldBoxes.size());
        rg.mn = glm::vec3(1e9f);
        rg.mx = glm::vec3(-1e9f);
        for (const auto& lb : a.colliders) {
            Collision::WorldBox wb = Collision::MakeWorldBox(model, lb);
            rg.mn = glm::min(rg.mn, wb.aabbMin);
            rg.mx = glm::max(rg.mx, wb.aabbMax);
            m_WorldBoxes.push_back(wb);
            ++rg.count;
        }
        m_ObjRanges.push_back(rg);
    }
}

void DeveloperMode::ResolveCharacterCollision(glm::vec3& base, glm::vec3& velocity,
                                              float radius, float height, bool& grounded) const {
    if (m_ObjRanges.empty()) return;

    // Capsule = chain of spheres from foot to head, spaced <= radius apart so nothing slips between.
    const float r = std::max(0.05f, radius);
    const float span = std::max(0.0f, height - 2.0f * r);
    const int n = std::max(2, static_cast<int>(std::ceil(span / r)) + 1);
    const float margin = 0.05f;

    for (int iter = 0; iter < 4; ++iter) {
        bool any = false;
        const glm::vec3 qMin = base - glm::vec3(r + margin, margin, r + margin);
        const glm::vec3 qMax = base + glm::vec3(r + margin, height + margin, r + margin);

        for (const auto& rg : m_ObjRanges) {
            if (rg.mx.x < qMin.x || rg.mn.x > qMax.x ||
                rg.mx.y < qMin.y || rg.mn.y > qMax.y ||
                rg.mx.z < qMin.z || rg.mn.z > qMax.z) continue;

            for (int b = rg.first; b < rg.first + rg.count; ++b) {
                const Collision::WorldBox& wb = m_WorldBoxes[b];
                if (wb.aabbMax.x < base.x - r || wb.aabbMin.x > base.x + r ||
                    wb.aabbMax.z < base.z - r || wb.aabbMin.z > base.z + r ||
                    wb.aabbMax.y < base.y || wb.aabbMin.y > base.y + height) continue;

                for (int s = 0; s < n; ++s) {
                    const float cy = r + span * (static_cast<float>(s) / static_cast<float>(n - 1));
                    const glm::vec3 c(base.x, base.y + cy, base.z);
                    glm::vec3 push(0.0f), normal(0.0f);
                    if (!Collision::SphereVsBox(c, r, wb, push, normal)) continue;

                    base += push;
                    any = true;
                    const float vn = glm::dot(velocity, normal);
                    if (vn < 0.0f) velocity -= normal * vn;
                    if (normal.y > 0.55f && velocity.y <= 0.1f) grounded = true;
                }
            }
        }
        if (!any) break;
    }
}

bool DeveloperMode::RaycastColliders(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                                     float& outT, glm::vec3& outHit, glm::vec3& outNormal) const {
    if (m_ObjRanges.empty()) return false;
    glm::vec3 normDir = glm::length(dir) > 1e-6f ? glm::normalize(dir) : glm::vec3(0.0f, 0.0f, -1.0f);
    float bestT = maxDist;
    glm::vec3 bestN(0.0f, 1.0f, 0.0f);
    bool hit = false;

    for (const auto& rg : m_ObjRanges) {
        Collision::WorldBox broad;
        broad.center = 0.5f * (rg.mn + rg.mx);
        broad.half = 0.5f * (rg.mx - rg.mn);
        broad.aabbMin = rg.mn;
        broad.aabbMax = rg.mx;
        float bt = 0.0f;
        glm::vec3 bn(0.0f);
        if (!Collision::RayVsBox(origin, normDir, bestT, broad, bt, bn)) continue;

        for (int b = rg.first; b < rg.first + rg.count; ++b) {
            float t = 0.0f;
            glm::vec3 n(0.0f);
            if (Collision::RayVsBox(origin, normDir, bestT, m_WorldBoxes[b], t, n) && t < bestT) {
                bestT = t;
                bestN = n;
                hit = true;
            }
        }
    }

    if (hit) {
        outT = bestT;
        outHit = origin + normDir * bestT;
        outNormal = bestN;
    }
    return hit;
}

bool DeveloperMode::SaveScene(const std::string& path) {
    if (world) world->Save("terrain.dat");
    std::ofstream out(path);
    if (!out.is_open()) {
        std::cerr << "[DEVMODE] Cannot save scene to " << path << "\n";
        return false;
    }
    out << "ENV " << env.sunDirection.x << " " << env.sunDirection.y << " " << env.sunDirection.z << " "
        << env.sunColor.x << " " << env.sunColor.y << " " << env.sunColor.z << " " << env.sunColor.w << " "
        << env.fogColorDens.x << " " << env.fogColorDens.y << " " << env.fogColorDens.z << " " << env.fogColorDens.w << "\n";
    out << "COUNT " << objects.size() << "\n";
    for (const auto& o : objects) {
        out << "OBJ\n";
        out << o.name << "\n";
        out << o.sourceFile << "\n";
        out << o.assetName << "\n";
        out << o.position.x << " " << o.position.y << " " << o.position.z << "\n";
        out << o.rotation.x << " " << o.rotation.y << " " << o.rotation.z << "\n";
        out << o.scale.x << " " << o.scale.y << " " << o.scale.z << "\n";
        out << o.colorTint.x << " " << o.colorTint.y << " " << o.colorTint.z << " " << o.colorTint.w << "\n";
        out << o.materialParams.x << " " << o.materialParams.y << " " << o.materialParams.z << " " << o.materialParams.w << "\n";
        out << o.customVec4.x << " " << o.customVec4.y << " " << o.customVec4.z << " " << o.customVec4.w << "\n";
        out << "COLLIDE " << (o.collisionEnabled ? 1 : 0) << "\n";
    }
    SetStatus("Saved " + std::to_string(objects.size()) + " object(s) to " + path);
    return true;
}

bool DeveloperMode::LoadScene(const std::string& path) {
    if (world) world->Load("terrain.dat");
    std::ifstream in(path);
    if (!in.is_open()) return false;

    std::string tag;
    objects.clear();
    selectedIndex = -1;

    while (in >> tag) {
        if (tag == "ENV") {
            in >> env.sunDirection.x >> env.sunDirection.y >> env.sunDirection.z
               >> env.sunColor.x >> env.sunColor.y >> env.sunColor.z >> env.sunColor.w
               >> env.fogColorDens.x >> env.fogColorDens.y >> env.fogColorDens.z >> env.fogColorDens.w;
        } else if (tag == "COUNT") {
            size_t count = 0;
            in >> count;
            (void)count;
        } else if (tag == "OBJ") {
            std::string dummy;
            std::getline(in, dummy);
            DevObject o;
            o.id = m_NextObjectId++;
            std::getline(in, o.name);
            std::getline(in, o.sourceFile);
            std::getline(in, o.assetName);
            in >> o.position.x >> o.position.y >> o.position.z
               >> o.rotation.x >> o.rotation.y >> o.rotation.z
               >> o.scale.x >> o.scale.y >> o.scale.z
               >> o.colorTint.x >> o.colorTint.y >> o.colorTint.z >> o.colorTint.w
               >> o.materialParams.x >> o.materialParams.y >> o.materialParams.z >> o.materialParams.w
               >> o.customVec4.x >> o.customVec4.y >> o.customVec4.z >> o.customVec4.w;

            for (size_t i = 0; i < assets.size(); ++i) {
                if (assets[i].sourceFile == o.sourceFile && assets[i].name == o.assetName) {
                    o.assetIndex = static_cast<int>(i);
                    break;
                }
            }
            objects.push_back(std::move(o));
        } else if (tag == "COLLIDE") {
            // Optional per-object record written after each OBJ (old scene files simply don't have it)
            int enabled = 1;
            in >> enabled;
            if (!objects.empty()) objects.back().collisionEnabled = (enabled != 0);
        }
    }
    m_CollidersDirty = true;
    SetStatus("Loaded " + std::to_string(objects.size()) + " object(s) from " + path);
    return true;
}

// ------------------------------------------------------------------------------------------------
// Terrain tool (Fill Grass / Mountain / sculpt)
// ------------------------------------------------------------------------------------------------
bool DeveloperMode::IntersectTerrain(const DevRay& ray, glm::vec3& outHit) const {
    if (world) return world->Raycast(ray.origin, ray.dir, 450.0f, outHit);
    return IntersectRayPlaneY(ray, 0.0f, outHit);
}

float DeveloperMode::GroundY(float x, float z) const {
    return world ? world->HeightAt(x, z) : 0.0f;
}

void DeveloperMode::HandleTerrainTool(GLFWwindow* win, const DevRay& ray, bool inViewport, float dt) {
    ImGuiIO& io = ImGui::GetIO();
    const bool lmbDown = (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
    const bool lmbEdge = lmbDown && !m_TerrainPrevLmb;
    m_TerrainPrevLmb = lmbDown;

    const bool mouseOK = inViewport && !m_RmbLooking && !io.WantCaptureMouse;
    glm::vec3 hit(0.0f);
    const bool hasHit = mouseOK && world->Raycast(ray.origin, ray.dir, 450.0f, hit);
    m_HasBrushPos = hasHit;
    if (hasHit) m_BrushPos = hit;

    if (!lmbDown) m_TerrainStroking = false;
    if (lmbEdge && hasHit) {
        m_TerrainStroking = true;
        m_FlattenHeight = hit.y;     // Flatten target = height where the stroke started
        if (terrainBrush == TerrainBrush::Mountain) {
            world->StampMountain(hit.x, hit.z, brushRadius, mountainHeight, mountainRoughness, mountainSeed++);
            SetStatus("Mountain placed");
        }
    }

    if (m_TerrainStroking && hasHit && lmbDown && terrainBrush != TerrainBrush::Mountain) {
        world->ApplyBrush(terrainBrush, hit.x, hit.z, brushRadius, brushStrength, brushSoftness,
                          brushSquare, dt, m_FlattenHeight);
    }
    world->Commit();
}

void DeveloperMode::DrawTerrainPanel() {
    const ImVec4 blue(0.35f, 0.65f, 1.0f, 1.0f);
    ImGui::TextColored(blue, "Terrain Tool");
    static const char* names[] = { "Fill Grass", "Erase Grass", "Mountain", "Raise", "Lower", "Smooth", "Flatten" };
    ImGui::Text("Mode: %s", names[static_cast<int>(terrainBrush)]);
    ImGui::TextDisabled("Hold Left Mouse on the map to paint");

    ImGui::Separator();
    ImGui::TextColored(blue, "Brush");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##BrushSize", &brushRadius, 1.0f, 150.0f, "Size  %.1f m");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##BrushStr", &brushStrength, 0.1f, 3.0f, "Strength  %.2f");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##BrushSoft", &brushSoftness, 0.0f, 1.0f, "Softness  %.2f");
    ImGui::Checkbox("Block (square) brush", &brushSquare);

    if (terrainBrush == TerrainBrush::Mountain) {
        ImGui::Separator();
        ImGui::TextColored(blue, "Mountain");
        ImGui::TextDisabled("Click on the map to stamp one (radius = Size)");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##MtnH", &mountainHeight, 2.0f, 80.0f, "Height  %.1f m");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##MtnR", &mountainRoughness, 0.0f, 1.0f, "Roughness  %.2f");
        if (ImGui::Button("New random shape", ImVec2(-1.0f, 24.0f))) {
            mountainSeed = static_cast<unsigned>(std::rand());
        }
    }

    ImGui::Separator();
    ImGui::TextColored(blue, "Grass Brush Config");
    ImGui::TextDisabled("Used by both Fill Grass brush and Fill ALL with Grass");
    ImGui::Checkbox("Show grass", &world->grass.enabled);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##Wind", &world->grass.windStrength, 0.0f, 3.0f, "Wind  %.2f");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##BladeH", &world->grass.bladeHeight, 0.1f, 3.0f, "Blade height  %.2f");
    if (ImGui::Button("Reset Config (Wind 1.0 / Height 2.0)", ImVec2(-1.0f, 22.0f))) {
        world->grass.windStrength = 1.0f;
        world->grass.bladeHeight  = 2.0f;
    }

    ImGui::Separator();
    ImGui::TextColored(blue, "Fill whole map");
    if (ImGui::Button("Fill ALL with Grass (use config above)", ImVec2(-1.0f, 26.0f))) {
        world->FillGrassAll(true);
        world->Commit();
        SetStatus("Whole map filled with current grass config");
    }
    if (ImGui::Button("Remove ALL Grass", ImVec2(-1.0f, 26.0f))) {
        world->FillGrassAll(false);
        world->Commit();
        SetStatus("All grass removed");
    }
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.14f, 0.16f, 1.0f));
    if (ImGui::Button("Flatten whole map (remove mountains)", ImVec2(-1.0f, 26.0f))) {
        world->ResetFlat();
        world->Commit();
        SetStatus("Terrain reset to flat");
    }
    ImGui::PopStyleColor();

    ImGui::Separator();
    ImGui::TextWrapped("Keys: 4 = Terrain tool, Hold Right Click + WASD/QE to fly, Scroll to zoom.\n"
                       "Terrain auto-saves to terrain.dat (also on Save Map / Save Terrain).");
}