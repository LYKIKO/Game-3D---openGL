// src/DeveloperMode.h
#pragma once
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <unordered_map>
#include "Settings.h"
#include "Character.h"
#include "Camera.h"
#include "Collision.h"
#include "World.h"

enum class DevTool {
    Select = 0,
    Move = 1,
    Rotate = 2,
    Scale = 3,
    Terrain = 4   // Fill Grass / Mountain / sculpt brushes
};

struct DevMesh {
    GLuint VAO = 0, VBO = 0, EBO = 0;
    GLsizei indexCount = 0;
    GLuint albedoTex = 0;
    GLuint opacityTex = 0;
    bool hasAlbedoTex = false;
    bool hasOpacityTex = false;
    glm::vec3 diffuseColor = glm::vec3(0.85f);
    float roughness = 0.78f;
    float metallic = 0.0f;
    std::string materialName;
};

struct DevAsset {
    std::string name;         // Shown in Toolbox (OBJ stem or child object name)
    std::string sourceFile;   // Relative model filename (OBJ/FBX/GLB/etc.)
    std::vector<int> meshIndices;
    glm::vec3 rawMin = glm::vec3(0.0f);
    glm::vec3 rawMax = glm::vec3(0.0f);
    glm::vec3 boundsMin = glm::vec3(-0.5f, 0.0f, -0.5f); // Pivot-shifted & default-scaled
    glm::vec3 boundsMax = glm::vec3( 0.5f, 1.0f,  0.5f);
    glm::vec3 pivotShift = glm::vec3(0.0f);
    float defaultScale = 1.0f;
    GLuint previewTex = 0;
    int triangleCount = 0;
    std::vector<Collision::LocalBox> colliders; // geometry-fit boxes in raw model space
};

struct DevObject {
    int id = 0;
    int assetIndex = -1;
    std::string name;
    std::string sourceFile;   // Stored for reliable Save/Load even after asset reloads
    std::string assetName;

    // Vector3 Transform
    glm::vec3 position = glm::vec3(0.0f);
    glm::vec3 rotation = glm::vec3(0.0f); // Euler degrees (X=Pitch, Y=Yaw, Z=Roll)
    glm::vec3 scale    = glm::vec3(1.0f);

    // Vector4 Properties
    glm::vec4 colorTint      = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);       // RGB tint + Alpha
    glm::vec4 materialParams = glm::vec4(0.78f, 0.0f, 0.35f, 0.0f);     // Rough, Metal, AlphaCut, Emissive
    glm::vec4 customVec4     = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);       // Custom config Vector4

    bool collisionEnabled = true; // solid for the player (toggle in Properties)
};

struct DevTextureEntry {
    std::string name;
    std::string fullPath;
    GLuint texID = 0;
};

struct DevEnvironment {
    glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.45f, -0.85f, -0.35f));
    glm::vec4 sunColor     = glm::vec4(2.8f, 2.6f, 2.3f, 1.0f);         // RGB * W intensity
    glm::vec4 fogColorDens = glm::vec4(0.58f, 0.74f, 0.90f, 0.004f);    // RGB + W density
};

struct DevDebugVertex {
    glm::vec3 pos;
    glm::vec4 color;
};

struct DevRay {
    glm::vec3 origin;
    glm::vec3 dir;
};

class DeveloperMode {
public:
    bool active = false;
    bool debugMode = false;
    bool showGrid = true;
    bool showAABBs = true;
    bool showTelemetry = true;
    bool wireframe = false;
    bool snapEnabled = false;
    bool uniformScale = false;
    bool showColliders = true;   // Debug Mode: draw character hitbox + object colliders

    // Terrain tool (Roblox-Studio style Fill / Sculpt). `world` is set by Game.
    World* world = nullptr;
    TerrainBrush terrainBrush = TerrainBrush::FillGrass;
    float brushRadius = 12.0f;
    float brushStrength = 1.0f;
    float brushSoftness = 0.5f;
    bool  brushSquare = false;
    float mountainHeight = 18.0f;
    float mountainRoughness = 0.6f;
    unsigned mountainSeed = 1;

    DevTool tool = DevTool::Move;
    DevEnvironment env;

    std::vector<DevAsset> assets;
    std::vector<DevObject> objects;
    int selectedIndex = -1;

    // Editor camera used when F8 Developer Mode is active
    glm::vec3 editorCamPos   = glm::vec3(0.0f, 4.5f, 9.0f);
    float editorYaw          = 180.0f;
    float editorPitch        = -22.0f;
    float editorFov          = 60.0f;
    float editorNear         = 0.1f;
    float editorMoveSpeed    = 14.0f;

    // Real frame telemetry
    int lastDrawCalls = 0;
    int lastTriangles = 0;

    void Init(const Settings& settings);
    void Shutdown();

    void Toggle(const Camera& gameplayCam, Character& remy);
    void ReloadAssets(const std::string& objRootDir = "model/obj");

    void Update(GLFWwindow* win, float dt, int winW, int winH,
                const Character& remy, Settings& settings);
    void DrawUI(int winW, int winH, float fps, const Character& remy,
                Settings& settings, bool& settingsChanged);

    glm::mat4 GetEditorViewMatrix() const;
    glm::vec3 GetEditorForward() const;
    glm::vec3 GetEditorRight() const;

    glm::mat4 BuildObjectModelMatrix(const DevObject& obj) const;
    void GetObjectWorldAABB(const DevObject& obj, glm::vec3& outMin, glm::vec3& outMax) const;

    void DrawShadowPass(GLuint shadowShader, int& drawCalls, int& triangles) const;
    void DrawOpaquePass(GLuint staticShader, int& drawCalls, int& triangles) const;
    void DrawTransparentPass(GLuint staticShader, int& drawCalls, int& triangles) const;
    void BuildDebugLines(std::vector<DevDebugVertex>& depthLines,
                         std::vector<DevDebugVertex>& overlayLines,
                         const Character& remy) const;

    bool SaveScene(const std::string& path = "map_scene.txt");
    bool LoadScene(const std::string& path = "map_scene.txt");

    int SpawnObject(int assetIdx, const glm::vec3& worldPos);
    void DuplicateSelected();
    void DeleteSelected();
    void DropSelectedToGround();
    void FocusSelected();

    // --- Collision ---------------------------------------------------------------------------
    // Rebuilds the cached world-space colliders if any object/asset changed (cheap when unchanged).
    void RefreshColliders();
    // Pushes a vertical capsule (feet position `base`, radius, height) out of every solid object.
    // Removes the velocity component pointing into surfaces and sets `grounded` when standing on top.
    void ResolveCharacterCollision(glm::vec3& base, glm::vec3& velocity,
                                   float radius, float height, bool& grounded) const;
    bool RaycastColliders(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                          float& outT, glm::vec3& outHit, glm::vec3& outNormal) const;
    size_t GetColliderBoxCount() const { return m_WorldBoxes.size(); }

private:
    struct ColSig {
        int assetIndex = -1;
        bool enabled = true;
        glm::vec3 pos = glm::vec3(0.0f);
        glm::vec3 rot = glm::vec3(0.0f);
        glm::vec3 scl = glm::vec3(1.0f);
        bool operator==(const ColSig& o) const {
            return assetIndex == o.assetIndex && enabled == o.enabled &&
                   pos == o.pos && rot == o.rot && scl == o.scl;
        }
    };
    struct ObjColRange {
        int first = 0;
        int count = 0;
        glm::vec3 mn = glm::vec3(0.0f);
        glm::vec3 mx = glm::vec3(0.0f);
    };
    std::vector<ColSig> m_ColSigs;
    bool m_CollidersDirty = true;
    std::vector<Collision::WorldBox> m_WorldBoxes;
    std::vector<ObjColRange> m_ObjRanges;

    std::vector<DevMesh> m_MeshPool;
    std::vector<GLuint> m_OwnedTextures;
    std::unordered_map<std::string, GLuint> m_TextureCache;
    std::vector<DevTextureEntry> m_TextureEntries;

    // Case-insensitive texture lookup tables under model/obj/
    std::unordered_map<std::string, std::string> m_TexByLowerRel;
    std::unordered_map<std::string, std::string> m_TexByLowerBase;
    std::unordered_map<std::string, std::string> m_TexByLowerStem;

    int m_NextObjectId = 1;
    int m_ActiveRibbonTab = 0; // 0 = Home, 1 = View, 2 = Terrain
    char m_SearchFilter[128] = {};
    std::string m_StatusMessage;
    float m_StatusTimer = 0.0f;

    // Layout rects (updated every DrawUI frame for accurate viewport hit tests)
    float m_TopBarHeight = 132.0f;
    float m_LeftPanelWidth = 278.0f;
    float m_RightPanelWidth = 304.0f;

    // Editor camera mouse state
    bool m_RmbLooking = false;
    double m_LastMouseX = 0.0;
    double m_LastMouseY = 0.0;
    bool m_HotkeysPrev[6] = {}; // Q, 1, 2, 3, F, 4
    bool m_DelPrev = false;

    // Drag-and-drop from Toolbox to Map
    int m_DraggingAssetIdx = -1;
    bool m_HasGhostPos = false;
    glm::vec3 m_GhostPos = glm::vec3(0.0f);

    // Gizmo dragging state
    bool m_GizmoDragging = false;
    int m_ActiveAxis = -1; // 0=X, 1=Y, 2=Z
    float m_DragStartAxisParam = 0.0f;
    float m_DragStartAngle = 0.0f;
    glm::vec3 m_DragStartPos = glm::vec3(0.0f);
    glm::vec3 m_DragStartRot = glm::vec3(0.0f);
    glm::vec3 m_DragStartScale = glm::vec3(1.0f);

    // Terrain brush state
    bool m_HasBrushPos = false;
    glm::vec3 m_BrushPos = glm::vec3(0.0f);
    bool m_TerrainStroking = false;
    bool m_TerrainPrevLmb = false;
    float m_FlattenHeight = 0.0f;

    // Last ground raycast hit (for Telemetry HUD)
    bool m_HasHoverHit = false;
    glm::vec3 m_HoverHitPos = glm::vec3(0.0f);

    bool IsPointInViewport(float mx, float my, int winW, int winH) const;
    bool IntersectTerrain(const DevRay& ray, glm::vec3& outHit) const;
    float GroundY(float x, float z) const;
    void HandleTerrainTool(GLFWwindow* win, const DevRay& ray, bool inViewport, float dt);
    void DrawTerrainPanel();
    DevRay BuildRay(float mx, float my, int winW, int winH) const;
    bool IntersectRayPlaneY(const DevRay& ray, float planeY, glm::vec3& outHit) const;
    bool IntersectRayPlane(const DevRay& ray, const glm::vec3& planePos,
                           const glm::vec3& planeNormal, glm::vec3& outHit) const;
    bool IntersectRayAABB(const DevRay& ray, const glm::vec3& minB, const glm::vec3& maxB, float& outT) const;
    float GetGizmoScale(const glm::vec3& objPos) const;
    int PickGizmoAxis(const DevRay& ray, const DevObject& obj) const;
    int PickObject(const DevRay& ray) const;

    void IndexTextures(const std::string& rootDir);
    GLuint LoadTextureCached(const std::string& path, bool srgb, bool& outHasAlpha);
    std::string ResolveTexturePath(const std::string& objDir, const std::string& rawPath) const;
    std::string FindAutoOpacityPath(const std::string& albedoPath) const;
    void LoadSingleModel(const std::string& rootDir, const std::string& modelPath);
    void ClearAssets();
    void SetStatus(const std::string& msg, float duration = 3.0f);
    void DrawMeshList(const DevObject& obj, GLuint shaderProgram, bool shadowPass,
                      const glm::vec4& overrideTint, int& drawCalls, int& triangles) const;
};
