#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <string>
#include <vector>

enum class TerrainBrush {
    FillGrass = 0,
    EraseGrass,
    Mountain,
    Raise,
    Lower,
    Smooth,
    Flatten
};

// Active brush settings baked into the ground when painting grass.
// (Draw distance is now controlled solely by Settings -> Render Distance.)
struct GrassParams {
    bool  enabled      = true;
    float windStrength = 1.0f;   // Default brush wind baked into newly painted grass
    float bladeHeight  = 2.0f;   // Default brush blade height baked into newly painted grass
};

struct TerrainVertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec2 uv;
    float grass;
};

class World {
public:
    GLuint VAO = 0, VBO = 0, EBO = 0;
    GrassParams grass;
    bool modified = false;

    // Larger grass grid so running toward far grass with high Render Distance keeps showing it
    static constexpr int   kGrassPatchCells = 400;    // 400x400 tufts centered on camera
    static constexpr float kGrassCellSize   = 0.22f;  // 88m x 88m dense rolling patch around camera

    void Init(float size = 500.0f);
    void Draw() const;
    void Destroy();

    // Texture unit bindings:
    //   terrainUnit: RGBA32F (R=height, G=grass mask, B=slope, A=blade height)
    //   grassWindUnit (optional): R32F (R=per-vertex wind strength)
    void BindTerrainData(int textureUnit) const;
    void BindGrassWindData(int textureUnit) const;
    void DrawGrass() const;

    float GetSize() const { return m_Size; }
    float GetResolution() const { return static_cast<float>(m_Res); }

    float HeightAt(float x, float z) const;
    float GrassAt(float x, float z) const;
    glm::vec3 NormalAt(float x, float z) const;
    bool Raycast(const glm::vec3& origin, const glm::vec3& dir, float maxDist, glm::vec3& outHit) const;

    // Editing
    void ApplyBrush(TerrainBrush mode, float cx, float cz, float radius, float strength,
                    float softness, bool square, float dt, float flattenHeight);
    void StampMountain(float cx, float cz, float radius, float height, float roughness, unsigned seed);
    void FillGrassAll(bool grassOn);
    void ResetFlat();
    void Commit();

    bool Save(const std::string& path = "terrain.dat");
    bool Load(const std::string& path = "terrain.dat");

private:
    float m_Size = 500.0f;
    float m_Half = 250.0f;
    float m_Cell = 1.0f;
    int   m_Res = 0;

    std::vector<float> m_Heights;
    std::vector<float> m_GrassMask;     // 0..1 density
    std::vector<float> m_GrassHeight;   // per-vertex blade height
    std::vector<float> m_GrassWind;     // per-vertex wind strength
    std::vector<TerrainVertex> m_Verts;
    std::vector<float> m_TexData;       // RGBA32F: height, mask, slope, bladeHeight
    GLuint m_TerrainTex = 0;
    GLuint m_GrassWindTex = 0;          // R32F: per-vertex wind strength
    GLsizei m_IndexCount = 0;

    GLuint m_GrassVAO = 0, m_GrassVBO = 0, m_GrassEBO = 0;
    GLsizei m_GrassIndexCount = 0;

    int m_DirtyMin = 1 << 30;
    int m_DirtyMax = -1;

    void MarkDirty(int rowMin, int rowMax);
    void MarkAllDirty();
    glm::vec3 ComputeNormal(int i, int j) const;
    void FillRows(int lo, int hi);
    void UploadRows(int lo, int hi);
    void BuildGrassGeometry();
};