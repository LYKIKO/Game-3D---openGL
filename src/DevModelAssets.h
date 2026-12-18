#pragma once

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"

#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

struct DevModelObject {
    int id = 0;
    std::string name;
    std::string assetPath;      // Normalized path used as cache key
    Vector3 position = { 0.0f, 0.0f, 0.0f };
    Vector3 rotationDeg = { 0.0f, 0.0f, 0.0f };
    Vector3 scale = { 1.0f, 1.0f, 1.0f };
    Color tint = WHITE;
    bool doubleSided = true;
    bool useAlphaCutout = true;
    float alphaCutoff = 0.40f;
    bool flipUV = false;
    bool visible = true;
};

struct DevCachedAsset {
    std::string key;
    std::string sourcePath;
    Model model = {};
    BoundingBox localBounds = { { -0.5f, 0.0f, -0.5f }, { 0.5f, 1.0f, 0.5f } };
    std::vector<bool> materialHasCutout;
    bool anyAlphaCutout = false;
    bool flipUV = false;
    int meshCount = 0;
    int materialCount = 0;
    int loadedTextureCount = 0;
    std::string statusLog;
};

class DevModelAssetManager {
public:
    std::vector<std::string> discoveredAssets;
    std::vector<DevModelObject> objects;
    std::vector<std::string> consoleLogs;
    int selectedId = -1;

    void Init() {
        if (!shaderReady_) {
            const char* fragSrc = R"(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform float alphaCutoff;
out vec4 finalColor;
void main() {
    vec4 texel = texture(texture0, fragTexCoord);
    if (texel.a < alphaCutoff) discard;
    finalColor = texel * colDiffuse * fragColor;
}
)";
            cutoutShader_ = LoadShaderFromMemory(nullptr, fragSrc);
            alphaCutoffLoc_ = GetShaderLocation(cutoutShader_, "alphaCutoff");
            shaderReady_ = (cutoutShader_.id != 0);
        }
        ScanAssetFolders();
    }

    void Shutdown() {
        for (auto& kv : cache_) {
            UnloadCachedEntry(kv.second);
        }
        cache_.clear();
        objects.clear();
        selectedId = -1;

        if (shaderReady_) {
            UnloadShader(cutoutShader_);
            cutoutShader_ = {};
            alphaCutoffLoc_ = -1;
            shaderReady_ = false;
        }
    }

    void ScanAssetFolders() {
        discoveredAssets.clear();
        std::error_code ec;
        const std::vector<std::string> roots = { "model", "../model", "models", "assets" };
        std::unordered_map<std::string, bool> seen;

        for (const auto& rootStr : roots) {
            fs::path root(rootStr);
            if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) continue;

            for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::string ext = ToLower(entry.path().extension().string());
                if (ext == ".glb" || ext == ".gltf" || ext == ".fbx" || ext == ".obj") {
                    std::string norm = entry.path().lexically_normal().generic_string();
                    std::string key = ToLower(norm);
                    if (!seen[key]) {
                        seen[key] = true;
                        discoveredAssets.push_back(norm);
                    }
                }
            }
        }

        // Sort so blendertimer-pine-tree-6099.glb and .glb/.fbx files appear first
        std::sort(discoveredAssets.begin(), discoveredAssets.end(),
                  [](const std::string& a, const std::string& b) {
                      std::string al = ToLower(a), bl = ToLower(b);
                      bool ap = al.find("blendertimer-pine-tree-6099") != std::string::npos;
                      bool bp = bl.find("blendertimer-pine-tree-6099") != std::string::npos;
                      if (ap != bp) return ap;
                      return al < bl;
                  });

        PushLog("[DEV-ASSET] Found " + std::to_string(discoveredAssets.size()) + " model file(s)");
    }

    static bool DefaultFlipUVForPath(const std::string& path) {
        std::string ext = ToLower(fs::path(path).extension().string());
        // glTF/GLB already uses top-left UV origin matching raylib's texture loader
        return (ext != ".glb" && ext != ".gltf");
    }

    // Loads or retrieves a cached .glb / .gltf / .fbx / .obj model (call after InitWindow)
    DevCachedAsset* GetOrLoadAsset(const std::string& path, bool flipUV, bool forceReload = false) {
        std::string key = MakeCacheKey(path, flipUV);
        auto it = cache_.find(key);
        if (it != cache_.end() && !forceReload) {
            return &it->second;
        }
        if (it != cache_.end() && forceReload) {
            UnloadCachedEntry(it->second);
            cache_.erase(it);
        }

        DevCachedAsset asset = LoadAssetInternal(path, flipUV, key);
        if (asset.meshCount == 0) {
            PushLog("[DEV-ASSET ERR] " + asset.statusLog);
            return nullptr;
        }

        auto [inserted, _] = cache_.emplace(key, std::move(asset));
        PushLog("[DEV-ASSET OK] " + inserted->second.statusLog);
        return &inserted->second;
    }

    int SpawnObject(const std::string& path, Vector3 pos, float uniformScale = 1.0f, bool snapToGround = true) {
        bool flipUV = DefaultFlipUVForPath(path);
        DevCachedAsset* asset = GetOrLoadAsset(path, flipUV);
        if (!asset) return -1;

        DevModelObject obj;
        obj.id = nextId_++;
        obj.name = fs::path(path).stem().string() + "_" + std::to_string(obj.id);
        obj.assetPath = fs::path(path).lexically_normal().generic_string();
        obj.position = pos;
        obj.scale = { uniformScale, uniformScale, uniformScale };
        obj.flipUV = flipUV;
        obj.useAlphaCutout = asset->anyAlphaCutout;
        obj.doubleSided = asset->anyAlphaCutout;
        obj.alphaCutoff = 0.40f;

        if (snapToGround) {
            SnapObjectToY(obj, pos.y);
        }

        objects.push_back(obj);
        selectedId = obj.id;
        return obj.id;
    }

    int DuplicateSelected() {
        DevModelObject* sel = GetSelected();
        if (!sel) return -1;
        DevModelObject copy = *sel;
        copy.id = nextId_++;
        copy.name = fs::path(copy.assetPath).stem().string() + "_" + std::to_string(copy.id);
        copy.position.x += 2.0f;
        objects.push_back(copy);
        selectedId = copy.id;
        return copy.id;
    }

    bool DeleteSelected() {
        if (selectedId < 0) return false;
        auto it = std::find_if(objects.begin(), objects.end(),
                               [&](const DevModelObject& o) { return o.id == selectedId; });
        if (it == objects.end()) return false;
        objects.erase(it);
        selectedId = -1;
        return true;
    }

    DevModelObject* GetSelected() {
        if (selectedId < 0) return nullptr;
        for (auto& obj : objects) {
            if (obj.id == selectedId) return &obj;
        }
        return nullptr;
    }

    static Matrix ComputeWorldMatrix(const DevModelObject& obj) {
        const Vector3 rad = {
            obj.rotationDeg.x * DEG2RAD,
            obj.rotationDeg.y * DEG2RAD,
            obj.rotationDeg.z * DEG2RAD
        };
        Matrix s = MatrixScale(obj.scale.x, obj.scale.y, obj.scale.z);
        Matrix r = MatrixRotateXYZ(rad);
        Matrix t = MatrixTranslate(obj.position.x, obj.position.y, obj.position.z);
        return MatrixMultiply(MatrixMultiply(s, r), t);
    }

    BoundingBox GetWorldBounds(const DevModelObject& obj) {
        BoundingBox fallback = {
            { obj.position.x - 0.5f, obj.position.y, obj.position.z - 0.5f },
            { obj.position.x + 0.5f, obj.position.y + 1.0f, obj.position.z + 0.5f }
        };
        DevCachedAsset* asset = GetOrLoadAsset(obj.assetPath, obj.flipUV);
        if (!asset) return fallback;

        Matrix world = ComputeWorldMatrix(obj);
        const Vector3& mn = asset->localBounds.min;
        const Vector3& mx = asset->localBounds.max;

        Vector3 corners[8] = {
            { mn.x, mn.y, mn.z }, { mx.x, mn.y, mn.z },
            { mn.x, mx.y, mn.z }, { mx.x, mx.y, mn.z },
            { mn.x, mn.y, mx.z }, { mx.x, mn.y, mx.z },
            { mn.x, mx.y, mx.z }, { mx.x, mx.y, mx.z }
        };

        BoundingBox out;
        out.min = Vector3Transform(corners[0], world);
        out.max = out.min;
        for (int i = 1; i < 8; i++) {
            Vector3 c = Vector3Transform(corners[i], world);
            out.min.x = std::min(out.min.x, c.x);
            out.min.y = std::min(out.min.y, c.y);
            out.min.z = std::min(out.min.z, c.z);
            out.max.x = std::max(out.max.x, c.x);
            out.max.y = std::max(out.max.y, c.y);
            out.max.z = std::max(out.max.z, c.z);
        }
        return out;
    }

    void SnapObjectToY(DevModelObject& obj, float groundY) {
        BoundingBox wb = GetWorldBounds(obj);
        obj.position.y += (groundY - wb.min.y);
    }

    int PickObject(const Ray& ray) {
        int bestId = -1;
        float bestDist = 1e30f;
        for (const auto& obj : objects) {
            if (!obj.visible) continue;
            RayCollision hit = GetRayCollisionBox(ray, GetWorldBounds(obj));
            if (hit.hit && hit.distance < bestDist) {
                bestDist = hit.distance;
                bestId = obj.id;
            }
        }
        return bestId;
    }

    void DrawAll3D(bool showSelectionBox = true) {
        Shader defaultShader = {};
        defaultShader.id = rlGetShaderIdDefault();

        for (const auto& obj : objects) {
            if (!obj.visible) continue;
            DevCachedAsset* asset = GetOrLoadAsset(obj.assetPath, obj.flipUV);
            if (!asset) continue;

            // Bind cutout shader only on transparent leaf/needle materials when enabled
            for (int i = 0; i < asset->model.materialCount; i++) {
                bool isCutout = (i < static_cast<int>(asset->materialHasCutout.size())) &&
                                asset->materialHasCutout[i];
                if (obj.useAlphaCutout && isCutout && shaderReady_) {
                    asset->model.materials[i].shader = cutoutShader_;
                } else {
                    asset->model.materials[i].shader = defaultShader;
                }
            }

            if (obj.useAlphaCutout && shaderReady_ && alphaCutoffLoc_ >= 0) {
                float cutoff = std::clamp(obj.alphaCutoff, 0.05f, 0.95f);
                SetShaderValue(cutoutShader_, alphaCutoffLoc_, &cutoff, SHADER_UNIFORM_FLOAT);
            }

            if (obj.doubleSided) rlDisableBackfaceCulling();

            Matrix savedTransform = asset->model.transform;
            asset->model.transform = ComputeWorldMatrix(obj);
            DrawModel(asset->model, { 0.0f, 0.0f, 0.0f }, 1.0f, obj.tint);
            asset->model.transform = savedTransform;

            if (obj.doubleSided) rlEnableBackfaceCulling();

            if (showSelectionBox && obj.id == selectedId) {
                BoundingBox wb = GetWorldBounds(obj);
                DrawBoundingBox(wb, Color{ 37, 99, 235, 255 });
            }
        }
    }

    DevCachedAsset* GetCachedInfo(const DevModelObject& obj) {
        auto it = cache_.find(MakeCacheKey(obj.assetPath, obj.flipUV));
        return (it != cache_.end()) ? &it->second : nullptr;
    }

private:
    struct FlattenedMeshRef {
        unsigned int meshIndex = 0;
        aiMatrix4x4 worldTransform;
    };

    std::unordered_map<std::string, DevCachedAsset> cache_;
    Shader cutoutShader_ = {};
    int alphaCutoffLoc_ = -1;
    bool shaderReady_ = false;
    int nextId_ = 1;

    void PushLog(const std::string& msg) {
        std::cout << msg << "\n";
        consoleLogs.push_back(msg);
        if (consoleLogs.size() > 60) consoleLogs.erase(consoleLogs.begin());
    }

    static std::string ToLower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    static std::string MakeCacheKey(const std::string& path, bool flipUV) {
        return ToLower(fs::path(path).lexically_normal().generic_string()) + (flipUV ? "|flip" : "|noflip");
    }

    static std::string CleanTexPath(std::string p) {
        std::replace(p.begin(), p.end(), '\\', '/');
        size_t pos;
        while ((pos = p.find("//")) != std::string::npos) {
            p.replace(pos, 2, "/");
        }
        while (!p.empty() && (p.back() == '\r' || p.back() == '\n' || p.back() == ' ' || p.back() == '"')) p.pop_back();
        while (!p.empty() && (p.front() == ' ' || p.front() == '"')) p.erase(p.begin());
        return p;
    }

    static std::string DetectImageExt(const aiTexture* tex) {
        if (tex->mWidth >= 8 && tex->pcData) {
            const unsigned char* b = reinterpret_cast<const unsigned char*>(tex->pcData);
            if (b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') return ".png";
            if (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) return ".jpg";
            if (tex->mWidth >= 12 && std::memcmp(b, "RIFF", 4) == 0 && std::memcmp(b + 8, "WEBP", 4) == 0) {
                return ".webp";
            }
        }
        if (tex->achFormatHint[0] != '\0') {
            std::string hint = ToLower(tex->achFormatHint);
            if (hint[0] != '.') hint = "." + hint;
            return hint;
        }
        return ".png";
    }

    static bool HasCutoutAlpha(const Image& img) {
        if (!img.data || img.width <= 0 || img.height <= 0) return false;
        Color* px = LoadImageColors(img);
        if (!px) return false;
        int total = img.width * img.height;
        int step = std::max(1, total / 16384);
        int sampled = 0;
        int transparent = 0;
        for (int i = 0; i < total; i += step) {
            sampled++;
            if (px[i].a < 200) transparent++;
        }
        UnloadImageColors(px);
        return sampled > 0 && (transparent * 200 >= sampled); // >= 0.5% transparent pixels
    }

    static std::string ResolveExternalTexture(const fs::path& modelDir, const std::string& rawPath) {
        std::string cleaned = CleanTexPath(rawPath);
        if (cleaned.empty() || cleaned[0] == '*') return "";

        fs::path rel(cleaned);
        std::string fileName = rel.filename().string();
        std::string stemPng = rel.stem().string() + ".png";

        std::vector<fs::path> candidates = {
            modelDir / rel.parent_path() / stemPng,
            modelDir / rel,
            modelDir / "Texture" / stemPng,
            modelDir / "Texture" / fileName,
            modelDir / "textures" / stemPng,
            modelDir / "textures" / fileName,
            modelDir / stemPng,
            modelDir / fileName
        };

        std::error_code ec;
        for (const auto& c : candidates) {
            if (fs::exists(c, ec) && fs::is_regular_file(c, ec)) {
                return c.string();
            }
        }

        std::string targetStem = ToLower(rel.stem().string());
        for (const fs::path& dir : { modelDir / "Texture", modelDir / "textures", modelDir }) {
            if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) continue;
            std::string fallback;
            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                if (ToLower(entry.path().stem().string()) == targetStem) {
                    std::string ext = ToLower(entry.path().extension().string());
                    if (ext == ".png") return entry.path().string();
                    fallback = entry.path().string();
                }
            }
            if (!fallback.empty()) return fallback;
        }
        return "";
    }

    static Image LoadAssimpEmbeddedImage(const aiTexture* aTex) {
        Image img = {};
        if (!aTex || !aTex->pcData) return img;

        if (aTex->mHeight == 0) {
            // Compressed image bytes (PNG / JPG / etc.)
            std::string ext = DetectImageExt(aTex);
            img = LoadImageFromMemory(
                ext.c_str(),
                reinterpret_cast<const unsigned char*>(aTex->pcData),
                static_cast<int>(aTex->mWidth)
            );
        } else {
            // Raw uncompressed ARGB8888 pixels -> convert to RGBA8888 using raylib allocator
            int w = static_cast<int>(aTex->mWidth);
            int h = static_cast<int>(aTex->mHeight);
            unsigned char* rgba = static_cast<unsigned char*>(MemAlloc(static_cast<unsigned int>(w * h * 4)));
            for (int i = 0; i < w * h; i++) {
                rgba[i * 4 + 0] = aTex->pcData[i].r;
                rgba[i * 4 + 1] = aTex->pcData[i].g;
                rgba[i * 4 + 2] = aTex->pcData[i].b;
                rgba[i * 4 + 3] = aTex->pcData[i].a;
            }
            img.data = rgba;
            img.width = w;
            img.height = h;
            img.mipmaps = 1;
            img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        }
        return img;
    }

    static void CollectNodeMeshes(
        const aiNode* node,
        const aiMatrix4x4& parentTransform,
        std::vector<FlattenedMeshRef>& out
    ) {
        aiMatrix4x4 world = parentTransform * node->mTransformation;
        for (unsigned int i = 0; i < node->mNumMeshes; i++) {
            out.push_back({ node->mMeshes[i], world });
        }
        for (unsigned int c = 0; c < node->mNumChildren; c++) {
            CollectNodeMeshes(node->mChildren[c], world, out);
        }
    }

    static void UnloadCachedEntry(DevCachedAsset& entry) {
        // Prevent raylib from double-freeing the shared cutoutShader_
        if (entry.model.materials) {
            for (int i = 0; i < entry.model.materialCount; i++) {
                entry.model.materials[i].shader.id = rlGetShaderIdDefault();
            }
        }
        if (entry.model.meshCount > 0 || entry.model.materialCount > 0) {
            UnloadModel(entry.model);
        }
        entry.model = {};
    }

    DevCachedAsset LoadAssetInternal(const std::string& path, bool flipUV, const std::string& key) {
        DevCachedAsset out;
        out.key = key;
        out.sourcePath = path;
        out.flipUV = flipUV;
        out.model.transform = MatrixIdentity();

        Assimp::Importer importer;
        unsigned int flags = aiProcess_Triangulate |
                             aiProcess_GenSmoothNormals |
                             aiProcess_JoinIdenticalVertices;
        if (flipUV) flags |= aiProcess_FlipUVs;

        const aiScene* scene = importer.ReadFile(path, flags);
        if (!scene || !scene->HasMeshes() || !scene->mRootNode) {
            out.statusLog = "Failed to load " + path + ": " + importer.GetErrorString();
            return out;
        }

        fs::path modelDir = fs::path(path).parent_path();

        // 1. Load materials + embedded (.glb/.fbx) or external textures
        int matCount = scene->mNumMaterials > 0 ? static_cast<int>(scene->mNumMaterials) : 1;
        out.materialCount = matCount;
        out.model.materialCount = matCount;
        out.model.materials = static_cast<Material*>(MemAlloc(static_cast<unsigned int>(matCount * sizeof(Material))));
        out.materialHasCutout.assign(matCount, false);

        for (int i = 0; i < matCount; i++) {
            out.model.materials[i] = LoadMaterialDefault();
            out.model.materials[i].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;

            if (i >= static_cast<int>(scene->mNumMaterials)) continue;

            aiMaterial* aMat = scene->mMaterials[i];
            aiString matName;
            aMat->Get(AI_MATKEY_NAME, matName);
            std::string matLower = ToLower(matName.C_Str());

            // Read base/diffuse color
            aiColor4D diff(1.0f, 1.0f, 1.0f, 1.0f);
            bool hasColor = (aMat->Get(AI_MATKEY_COLOR_DIFFUSE, diff) == AI_SUCCESS);

            // Check glTF BASE_COLOR first, then legacy DIFFUSE
            aiString texStr;
            bool hasTexPath = (aMat->GetTexture(aiTextureType_BASE_COLOR, 0, &texStr) == AI_SUCCESS) ||
                              (aMat->GetTexture(aiTextureType_DIFFUSE, 0, &texStr) == AI_SUCCESS);

            Image img = {};
            std::string rawRef = hasTexPath ? std::string(texStr.C_Str()) : std::string();

            if (!rawRef.empty()) {
                if (const aiTexture* embedded = scene->GetEmbeddedTexture(rawRef.c_str())) {
                    img = LoadAssimpEmbeddedImage(embedded);
                    if (!img.data) {
                        PushLog("[DEV-TEX WARN] Embedded decode failed for mat " + std::string(matName.C_Str()) +
                                " (hint=" + std::string(embedded->achFormatHint) +
                                ", if JPG ensure PNG or SUPPORT_FILEFORMAT_JPG)");
                    }
                } else {
                    std::string resolved = ResolveExternalTexture(modelDir, rawRef);
                    if (!resolved.empty()) {
                        img = LoadImage(resolved.c_str());
                    }
                }
            } else if (matLower.find(".jpg") != std::string::npos || matLower.find(".png") != std::string::npos) {
                std::string resolved = ResolveExternalTexture(modelDir, matName.C_Str());
                if (!resolved.empty()) {
                    img = LoadImage(resolved.c_str());
                }
            }

            bool texLoaded = false;
            bool isCutout = false;

            if (img.data) {
                isCutout = HasCutoutAlpha(img);
                Texture2D tex = LoadTextureFromImage(img);
                UnloadImage(img);

                if (tex.id != 0 && tex.id != rlGetTextureIdDefault()) {
                    GenTextureMipmaps(&tex);
                    SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
                    bool clampWrap = isCutout ||
                                     matLower.find("pine") != std::string::npos ||
                                     matLower.find("needle") != std::string::npos ||
                                     matLower.find("leav") != std::string::npos ||
                                     matLower.find("leaf") != std::string::npos ||
                                     matLower.find("foliage") != std::string::npos;
                    SetTextureWrap(tex, clampWrap ? TEXTURE_WRAP_CLAMP : TEXTURE_WRAP_REPEAT);

                    out.model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
                    out.loadedTextureCount++;
                    texLoaded = true;
                }
            }

            if (hasColor) {
                bool nearBlack = (diff.r < 0.05f && diff.g < 0.05f && diff.b < 0.05f);
                if (!texLoaded || !nearBlack) {
                    out.model.materials[i].maps[MATERIAL_MAP_DIFFUSE].color = Color{
                        static_cast<unsigned char>(std::clamp(diff.r, 0.0f, 1.0f) * 255.0f),
                        static_cast<unsigned char>(std::clamp(diff.g, 0.0f, 1.0f) * 255.0f),
                        static_cast<unsigned char>(std::clamp(diff.b, 0.0f, 1.0f) * 255.0f),
                        static_cast<unsigned char>(std::clamp(diff.a, 0.0f, 1.0f) * 255.0f)
                    };
                }
            }

            out.materialHasCutout[i] = isCutout;
            if (isCutout) out.anyAlphaCutout = true;
        }

        // 2. Flatten scene node transforms into unindexed raylib meshes
        std::vector<FlattenedMeshRef> meshRefs;
        CollectNodeMeshes(scene->mRootNode, aiMatrix4x4(), meshRefs);

        std::vector<FlattenedMeshRef> validRefs;
        validRefs.reserve(meshRefs.size());
        for (const auto& ref : meshRefs) {
            if (ref.meshIndex < scene->mNumMeshes && scene->mMeshes[ref.meshIndex]->mNumFaces > 0) {
                validRefs.push_back(ref);
            }
        }

        int meshCount = static_cast<int>(validRefs.size());
        out.meshCount = meshCount;
        out.model.meshCount = meshCount;
        out.model.meshes = static_cast<Mesh*>(MemAlloc(static_cast<unsigned int>(meshCount * sizeof(Mesh))));
        out.model.meshMaterial = static_cast<int*>(MemAlloc(static_cast<unsigned int>(meshCount * sizeof(int))));

        bool boundsInit = false;
        BoundingBox bounds = {};

        for (int m = 0; m < meshCount; m++) {
            const FlattenedMeshRef& ref = validRefs[m];
            const aiMesh* aMesh = scene->mMeshes[ref.meshIndex];

            aiMatrix3x3 normalMat(ref.worldTransform);
            bool canInvertNormal = std::fabs(normalMat.Determinant()) > 1e-8f;
            if (canInvertNormal) {
                normalMat.Inverse().Transpose();
            }

            int triCount = 0;
            for (unsigned int f = 0; f < aMesh->mNumFaces; f++) {
                if (aMesh->mFaces[f].mNumIndices == 3) triCount++;
            }

            Mesh rMesh = {};
            rMesh.triangleCount = triCount;
            rMesh.vertexCount = triCount * 3;
            rMesh.vertices  = static_cast<float*>(MemAlloc(static_cast<unsigned int>(rMesh.vertexCount * 3 * sizeof(float))));
            rMesh.normals   = static_cast<float*>(MemAlloc(static_cast<unsigned int>(rMesh.vertexCount * 3 * sizeof(float))));
            rMesh.texcoords = static_cast<float*>(MemAlloc(static_cast<unsigned int>(rMesh.vertexCount * 2 * sizeof(float))));

            int outV = 0;
            for (unsigned int f = 0; f < aMesh->mNumFaces; f++) {
                const aiFace& face = aMesh->mFaces[f];
                if (face.mNumIndices != 3) continue;
                for (int k = 0; k < 3; k++) {
                    unsigned int idx = face.mIndices[k];

                    aiVector3D v = ref.worldTransform * aMesh->mVertices[idx];
                    rMesh.vertices[outV * 3 + 0] = v.x;
                    rMesh.vertices[outV * 3 + 1] = v.y;
                    rMesh.vertices[outV * 3 + 2] = v.z;

                    if (!boundsInit) {
                        bounds.min = { v.x, v.y, v.z };
                        bounds.max = bounds.min;
                        boundsInit = true;
                    } else {
                        bounds.min.x = std::min(bounds.min.x, v.x);
                        bounds.min.y = std::min(bounds.min.y, v.y);
                        bounds.min.z = std::min(bounds.min.z, v.z);
                        bounds.max.x = std::max(bounds.max.x, v.x);
                        bounds.max.y = std::max(bounds.max.y, v.y);
                        bounds.max.z = std::max(bounds.max.z, v.z);
                    }

                    if (aMesh->HasNormals() && canInvertNormal) {
                        aiVector3D n = normalMat * aMesh->mNormals[idx];
                        if (n.SquareLength() > 1e-8f) n.Normalize();
                        else n = aiVector3D(0.0f, 1.0f, 0.0f);
                        rMesh.normals[outV * 3 + 0] = n.x;
                        rMesh.normals[outV * 3 + 1] = n.y;
                        rMesh.normals[outV * 3 + 2] = n.z;
                    } else {
                        rMesh.normals[outV * 3 + 0] = 0.0f;
                        rMesh.normals[outV * 3 + 1] = 1.0f;
                        rMesh.normals[outV * 3 + 2] = 0.0f;
                    }

                    if (aMesh->HasTextureCoords(0)) {
                        rMesh.texcoords[outV * 2 + 0] = aMesh->mTextureCoords[0][idx].x;
                        rMesh.texcoords[outV * 2 + 1] = aMesh->mTextureCoords[0][idx].y;
                    } else {
                        rMesh.texcoords[outV * 2 + 0] = 0.0f;
                        rMesh.texcoords[outV * 2 + 1] = 0.0f;
                    }
                    outV++;
                }
            }

            UploadMesh(&rMesh, false);
            out.model.meshes[m] = rMesh;

            int matIdx = static_cast<int>(aMesh->mMaterialIndex);
            out.model.meshMaterial[m] = (matIdx >= 0 && matIdx < matCount) ? matIdx : 0;
        }

        if (boundsInit) out.localBounds = bounds;
        float height = out.localBounds.max.y - out.localBounds.min.y;

        std::ostringstream oss;
        oss << fs::path(path).filename().string()
            << " | meshes=" << out.meshCount
            << " mats=" << out.materialCount
            << " tex=" << out.loadedTextureCount
            << " rawH=" << height
            << (out.anyAlphaCutout ? " [alpha-cutout]" : "");
        out.statusLog = oss.str();
        return out;
    }
};