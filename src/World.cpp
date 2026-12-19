#include "World.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>

namespace {

float Smooth01(float e0, float e1, float x) {
    float t = glm::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float Hash2(int x, int z, unsigned seed) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(z) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
}

float ValueNoise(float x, float z, unsigned seed) {
    int xi = static_cast<int>(std::floor(x));
    int zi = static_cast<int>(std::floor(z));
    float fx = x - static_cast<float>(xi);
    float fz = z - static_cast<float>(zi);
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float a = Hash2(xi, zi, seed), b = Hash2(xi + 1, zi, seed);
    float c = Hash2(xi, zi + 1, seed), d = Hash2(xi + 1, zi + 1, seed);
    return glm::mix(glm::mix(a, b, fx), glm::mix(c, d, fx), fz);
}

float Fbm(float x, float z, unsigned seed) {
    float v = 0.0f, a = 0.5f;
    for (int i = 0; i < 4; ++i) {
        v += a * ValueNoise(x, z, seed + static_cast<unsigned>(i) * 31u);
        x *= 2.03f;
        z *= 2.03f;
        a *= 0.5f;
    }
    return v;
}

} // namespace

void World::Init(float size) {
    m_Size = size;
    m_Half = size * 0.5f;
    m_Cell = 1.0f;
    m_Res = static_cast<int>(std::round(size / m_Cell)) + 1;

    const size_t count = static_cast<size_t>(m_Res) * m_Res;
    m_Heights.assign(count, 0.0f);
    m_GrassMask.assign(count, 0.0f);                 // flat world, no grass until painted
    m_GrassHeight.assign(count, grass.bladeHeight);  // per-vertex blade height
    m_GrassWind.assign(count, grass.windStrength);   // per-vertex wind strength
    m_Verts.assign(count, TerrainVertex{});
    m_TexData.assign(count * 4, 0.0f);

    std::vector<unsigned int> indices;
    indices.reserve(static_cast<size_t>(m_Res - 1) * (m_Res - 1) * 6);
    for (int j = 0; j < m_Res - 1; ++j) {
        for (int i = 0; i < m_Res - 1; ++i) {
            unsigned int v00 = static_cast<unsigned int>(j * m_Res + i);
            unsigned int v10 = v00 + 1;
            unsigned int v01 = v00 + static_cast<unsigned int>(m_Res);
            unsigned int v11 = v01 + 1;
            indices.push_back(v00); indices.push_back(v11); indices.push_back(v10);
            indices.push_back(v00); indices.push_back(v01); indices.push_back(v11);
        }
    }
    m_IndexCount = static_cast<GLsizei>(indices.size());

    for (int j = 0; j < m_Res; ++j) {
        for (int i = 0; i < m_Res; ++i) {
            TerrainVertex& v = m_Verts[static_cast<size_t>(j) * m_Res + i];
            float x = -m_Half + static_cast<float>(i) * m_Cell;
            float z = -m_Half + static_cast<float>(j) * m_Cell;
            v.pos = glm::vec3(x, 0.0f, z);
            v.uv = glm::vec2(x, z) * 0.25f;
        }
    }
    FillRows(0, m_Res - 1);

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);
    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_Verts.size() * sizeof(TerrainVertex)),
                 m_Verts.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                 indices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex), (void*)offsetof(TerrainVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex), (void*)offsetof(TerrainVertex, normal));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex), (void*)offsetof(TerrainVertex, uv));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex), (void*)offsetof(TerrainVertex, grass));
    glBindVertexArray(0);

    // Terrain data texture (RGBA32F: R=height, G=grass mask, B=slope, A=blade height)
    glGenTextures(1, &m_TerrainTex);
    glBindTexture(GL_TEXTURE_2D, m_TerrainTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, m_Res, m_Res, 0, GL_RGBA, GL_FLOAT, m_TexData.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // Per-vertex grass wind texture (R32F)
    glGenTextures(1, &m_GrassWindTex);
    glBindTexture(GL_TEXTURE_2D, m_GrassWindTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, m_Res, m_Res, 0, GL_RED, GL_FLOAT, m_GrassWind.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    BuildGrassGeometry();
    m_DirtyMin = 1 << 30;
    m_DirtyMax = -1;
    modified = false;
}

void World::Destroy() {
    if (VAO) glDeleteVertexArrays(1, &VAO);
    if (VBO) glDeleteBuffers(1, &VBO);
    if (EBO) glDeleteBuffers(1, &EBO);
    if (m_TerrainTex) glDeleteTextures(1, &m_TerrainTex);
    if (m_GrassWindTex) glDeleteTextures(1, &m_GrassWindTex);
    if (m_GrassVAO) glDeleteVertexArrays(1, &m_GrassVAO);
    if (m_GrassVBO) glDeleteBuffers(1, &m_GrassVBO);
    if (m_GrassEBO) glDeleteBuffers(1, &m_GrassEBO);
    VAO = VBO = EBO = m_TerrainTex = m_GrassWindTex = m_GrassVAO = m_GrassVBO = m_GrassEBO = 0;
}

void World::BuildGrassGeometry() {
    struct GrassVert {
        glm::vec3 blade;
        float ridge;
    };

    std::vector<GrassVert> gv;
    std::vector<unsigned int> gi;

    constexpr int kBladesPerTuft = 5;
    constexpr int kRows = 4;
    const float rowH[kRows] = { 0.0f, 0.26f, 0.54f, 0.80f };

    gv.reserve(kBladesPerTuft * (kRows * 3 + 1));
    gi.reserve(kBladesPerTuft * ((kRows - 1) * 12 + 6));

    for (int b = 0; b < kBladesPerTuft; ++b) {
        const unsigned int base = static_cast<unsigned int>(gv.size());
        const float bf = static_cast<float>(b);

        for (int r = 0; r < kRows; ++r) {
            const float t = rowH[r];
            gv.push_back({ glm::vec3(-1.0f, t, bf), 0.0f });
            gv.push_back({ glm::vec3( 0.0f, t, bf), 1.0f });
            gv.push_back({ glm::vec3( 1.0f, t, bf), 0.0f });
        }
        gv.push_back({ glm::vec3(0.0f, 1.0f, bf), 0.5f });

        for (int r = 0; r < kRows - 1; ++r) {
            const unsigned int row0 = base + static_cast<unsigned int>(r * 3);
            const unsigned int row1 = row0 + 3;
            gi.push_back(row0 + 0); gi.push_back(row0 + 1); gi.push_back(row1 + 0);
            gi.push_back(row0 + 1); gi.push_back(row1 + 1); gi.push_back(row1 + 0);
            gi.push_back(row0 + 1); gi.push_back(row0 + 2); gi.push_back(row1 + 1);
            gi.push_back(row0 + 2); gi.push_back(row1 + 2); gi.push_back(row1 + 1);
        }

        const unsigned int lastRow = base + static_cast<unsigned int>((kRows - 1) * 3);
        const unsigned int tip = lastRow + 3;
        gi.push_back(lastRow + 0); gi.push_back(lastRow + 1); gi.push_back(tip);
        gi.push_back(lastRow + 1); gi.push_back(lastRow + 2); gi.push_back(tip);
    }

    m_GrassIndexCount = static_cast<GLsizei>(gi.size());

    glGenVertexArrays(1, &m_GrassVAO);
    glGenBuffers(1, &m_GrassVBO);
    glGenBuffers(1, &m_GrassEBO);
    glBindVertexArray(m_GrassVAO);

    glBindBuffer(GL_ARRAY_BUFFER, m_GrassVBO);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(gv.size() * sizeof(GrassVert)), gv.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_GrassEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(gi.size() * sizeof(unsigned int)), gi.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(GrassVert), (void*)offsetof(GrassVert, blade));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, sizeof(GrassVert), (void*)offsetof(GrassVert, ridge));

    glBindVertexArray(0);
}

void World::Draw() const {
    glBindVertexArray(VAO);
    glDrawElements(GL_TRIANGLES, m_IndexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void World::BindTerrainData(int textureUnit) const {
    glActiveTexture(GL_TEXTURE0 + textureUnit);
    glBindTexture(GL_TEXTURE_2D, m_TerrainTex);
}

void World::BindGrassWindData(int textureUnit) const {
    glActiveTexture(GL_TEXTURE0 + textureUnit);
    glBindTexture(GL_TEXTURE_2D, m_GrassWindTex);
}

void World::DrawGrass() const {
    glBindVertexArray(m_GrassVAO);
    glDrawElementsInstanced(GL_TRIANGLES, m_GrassIndexCount, GL_UNSIGNED_INT, nullptr,
                            kGrassPatchCells * kGrassPatchCells);
    glBindVertexArray(0);
}

float World::HeightAt(float x, float z) const {
    if (m_Heights.empty()) return 0.0f;
    float fx = (x + m_Half) / m_Cell;
    float fz = (z + m_Half) / m_Cell;
    const float maxF = static_cast<float>(m_Res - 1) - 0.0001f;
    fx = glm::clamp(fx, 0.0f, maxF);
    fz = glm::clamp(fz, 0.0f, maxF);
    int i = static_cast<int>(fx);
    int j = static_cast<int>(fz);
    float tx = fx - static_cast<float>(i);
    float tz = fz - static_cast<float>(j);

    const size_t idx = static_cast<size_t>(j) * m_Res + i;
    float h00 = m_Heights[idx];
    float h10 = m_Heights[idx + 1];
    float h01 = m_Heights[idx + m_Res];
    float h11 = m_Heights[idx + m_Res + 1];
    if (tx >= tz) return h00 + (h10 - h00) * tx + (h11 - h10) * tz;
    return h00 + (h11 - h01) * tx + (h01 - h00) * tz;
}

float World::GrassAt(float x, float z) const {
    if (m_GrassMask.empty()) return 0.0f;
    float fx = (x + m_Half) / m_Cell;
    float fz = (z + m_Half) / m_Cell;
    const float maxF = static_cast<float>(m_Res - 1) - 0.0001f;
    fx = glm::clamp(fx, 0.0f, maxF);
    fz = glm::clamp(fz, 0.0f, maxF);
    int i = static_cast<int>(fx);
    int j = static_cast<int>(fz);
    return m_GrassMask[static_cast<size_t>(j) * m_Res + i];
}

glm::vec3 World::NormalAt(float x, float z) const {
    const float e = 0.5f;
    float hl = HeightAt(x - e, z), hr = HeightAt(x + e, z);
    float hd = HeightAt(x, z - e), hu = HeightAt(x, z + e);
    return glm::normalize(glm::vec3(hl - hr, 2.0f * e, hd - hu));
}

bool World::Raycast(const glm::vec3& origin, const glm::vec3& dir, float maxDist, glm::vec3& outHit) const {
    if (m_Heights.empty()) return false;
    auto diffAt = [&](float t) {
        glm::vec3 p = origin + dir * t;
        return p.y - HeightAt(p.x, p.z);
    };
    float prevT = 0.0f;
    float prevDiff = diffAt(0.0f);
    if (prevDiff < 0.0f) return false;

    float t = 0.0f;
    int guard = 0;
    while (t < maxDist && guard++ < 4000) {
        float step = glm::clamp(prevDiff * 0.4f, 0.25f, 3.0f);
        t = std::min(t + step, maxDist);
        float d = diffAt(t);
        if (d <= 0.0f) {
            float lo = prevT, hi = t;
            for (int k = 0; k < 10; ++k) {
                float mid = 0.5f * (lo + hi);
                if (diffAt(mid) > 0.0f) lo = mid; else hi = mid;
            }
            outHit = origin + dir * (0.5f * (lo + hi));
            outHit.y = HeightAt(outHit.x, outHit.z);
            return true;
        }
        prevT = t;
        prevDiff = d;
        if (t >= maxDist) break;
    }
    return false;
}

void World::MarkDirty(int rowMin, int rowMax) {
    m_DirtyMin = std::min(m_DirtyMin, std::max(0, rowMin));
    m_DirtyMax = std::max(m_DirtyMax, std::min(m_Res - 1, rowMax));
    modified = true;
}

void World::MarkAllDirty() {
    MarkDirty(0, m_Res - 1);
}

void World::ApplyBrush(TerrainBrush mode, float cx, float cz, float radius, float strength,
                       float softness, bool square, float dt, float flattenHeight) {
    if (m_Heights.empty() || mode == TerrainBrush::Mountain) return;
    radius = std::max(0.5f, radius);

    int i0 = std::max(0, static_cast<int>(std::floor((cx - radius + m_Half) / m_Cell)));
    int i1 = std::min(m_Res - 1, static_cast<int>(std::ceil((cx + radius + m_Half) / m_Cell)));
    int j0 = std::max(0, static_cast<int>(std::floor((cz - radius + m_Half) / m_Cell)));
    int j1 = std::min(m_Res - 1, static_cast<int>(std::ceil((cz + radius + m_Half) / m_Cell)));
    if (i0 > i1 || j0 > j1) return;

    std::vector<float> src;
    if (mode == TerrainBrush::Smooth) src = m_Heights;

    const float inner = 1.0f - glm::clamp(softness, 0.0f, 0.99f);
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            float x = -m_Half + static_cast<float>(i) * m_Cell;
            float z = -m_Half + static_cast<float>(j) * m_Cell;
            float dx = x - cx, dz = z - cz;
            float d = square ? std::max(std::abs(dx), std::abs(dz)) : std::sqrt(dx * dx + dz * dz);
            float t = d / radius;
            if (t > 1.0f) continue;
            float w = (inner >= 0.999f) ? 1.0f : 1.0f - Smooth01(inner, 1.0f, t);
            const size_t idx = static_cast<size_t>(j) * m_Res + i;

            switch (mode) {
            case TerrainBrush::FillGrass:
                m_GrassMask[idx] = std::max(m_GrassMask[idx], w);
                if (w > 0.01f) {
                    m_GrassHeight[idx] = grass.bladeHeight;
                    m_GrassWind[idx]   = grass.windStrength;
                }
                break;
            case TerrainBrush::EraseGrass:
                m_GrassMask[idx] = std::min(m_GrassMask[idx], 1.0f - w);
                break;
            case TerrainBrush::Raise:
                m_Heights[idx] += strength * w * dt * 8.0f;
                break;
            case TerrainBrush::Lower:
                m_Heights[idx] -= strength * w * dt * 8.0f;
                break;
            case TerrainBrush::Smooth: {
                float sum = 0.0f;
                int n = 0;
                for (int dj = -1; dj <= 1; ++dj) {
                    for (int di = -1; di <= 1; ++di) {
                        int ni = glm::clamp(i + di, 0, m_Res - 1);
                        int nj = glm::clamp(j + dj, 0, m_Res - 1);
                        sum += src[static_cast<size_t>(nj) * m_Res + ni];
                        ++n;
                    }
                }
                float avg = sum / static_cast<float>(n);
                float k = glm::clamp(w * strength * dt * 6.0f, 0.0f, 1.0f);
                m_Heights[idx] = glm::mix(m_Heights[idx], avg, k);
                break;
            }
            case TerrainBrush::Flatten: {
                float k = glm::clamp(w * strength * dt * 8.0f, 0.0f, 1.0f);
                m_Heights[idx] = glm::mix(m_Heights[idx], flattenHeight, k);
                break;
            }
            default: break;
            }
            m_Heights[idx] = glm::clamp(m_Heights[idx], -30.0f, 120.0f);
        }
    }
    MarkDirty(j0, j1);
}

void World::StampMountain(float cx, float cz, float radius, float height, float roughness, unsigned seed) {
    if (m_Heights.empty()) return;
    radius = std::max(2.0f, radius);
    int i0 = std::max(0, static_cast<int>(std::floor((cx - radius + m_Half) / m_Cell)));
    int i1 = std::min(m_Res - 1, static_cast<int>(std::ceil((cx + radius + m_Half) / m_Cell)));
    int j0 = std::max(0, static_cast<int>(std::floor((cz - radius + m_Half) / m_Cell)));
    int j1 = std::min(m_Res - 1, static_cast<int>(std::ceil((cz + radius + m_Half) / m_Cell)));
    if (i0 > i1 || j0 > j1) return;

    const float freq = 3.5f / radius;
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            float x = -m_Half + static_cast<float>(i) * m_Cell;
            float z = -m_Half + static_cast<float>(j) * m_Cell;
            float dx = x - cx, dz = z - cz;
            float t = std::sqrt(dx * dx + dz * dz) / radius;
            if (t >= 1.0f) continue;

            float profile = std::pow(1.0f - t, 1.5f);
            float n = Fbm(x * freq, z * freq, seed);
            float ridge = 1.0f - std::abs(2.0f * n - 1.0f);
            float mod = glm::mix(1.0f, 0.45f + 1.0f * ridge, glm::clamp(roughness, 0.0f, 1.0f));
            float add = height * profile * mod;

            const size_t idx = static_cast<size_t>(j) * m_Res + i;
            m_Heights[idx] = glm::clamp(m_Heights[idx] + add, -30.0f, 120.0f);
        }
    }
    MarkDirty(j0, j1);
}

void World::FillGrassAll(bool grassOn) {
    std::fill(m_GrassMask.begin(), m_GrassMask.end(), grassOn ? 1.0f : 0.0f);
    if (grassOn) {
        std::fill(m_GrassHeight.begin(), m_GrassHeight.end(), grass.bladeHeight);
        std::fill(m_GrassWind.begin(), m_GrassWind.end(), grass.windStrength);
    }
    MarkAllDirty();
}

void World::ResetFlat() {
    std::fill(m_Heights.begin(), m_Heights.end(), 0.0f);
    MarkAllDirty();
}

glm::vec3 World::ComputeNormal(int i, int j) const {
    auto H = [&](int ii, int jj) {
        ii = glm::clamp(ii, 0, m_Res - 1);
        jj = glm::clamp(jj, 0, m_Res - 1);
        return m_Heights[static_cast<size_t>(jj) * m_Res + ii];
    };
    return glm::normalize(glm::vec3(H(i - 1, j) - H(i + 1, j), 2.0f * m_Cell, H(i, j - 1) - H(i, j + 1)));
}

void World::FillRows(int lo, int hi) {
    for (int j = lo; j <= hi; ++j) {
        for (int i = 0; i < m_Res; ++i) {
            const size_t idx = static_cast<size_t>(j) * m_Res + i;
            glm::vec3 n = ComputeNormal(i, j);
            TerrainVertex& v = m_Verts[idx];
            v.pos.y = m_Heights[idx];
            v.normal = n;
            v.grass = m_GrassMask[idx];
            m_TexData[idx * 4 + 0] = m_Heights[idx];
            m_TexData[idx * 4 + 1] = m_GrassMask[idx];
            m_TexData[idx * 4 + 2] = 1.0f - n.y;
            m_TexData[idx * 4 + 3] = m_GrassHeight[idx];
        }
    }
}

void World::UploadRows(int lo, int hi) {
    const GLsizeiptr rowBytes = static_cast<GLsizeiptr>(m_Res) * sizeof(TerrainVertex);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(lo) * rowBytes,
                    static_cast<GLsizeiptr>(hi - lo + 1) * rowBytes,
                    &m_Verts[static_cast<size_t>(lo) * m_Res]);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    GLint prevTex = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    glBindTexture(GL_TEXTURE_2D, m_TerrainTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, lo, m_Res, hi - lo + 1, GL_RGBA, GL_FLOAT,
                    &m_TexData[static_cast<size_t>(lo) * m_Res * 4]);

    glBindTexture(GL_TEXTURE_2D, m_GrassWindTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, lo, m_Res, hi - lo + 1, GL_RED, GL_FLOAT,
                    &m_GrassWind[static_cast<size_t>(lo) * m_Res]);

    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex));
}

void World::Commit() {
    if (m_DirtyMax < m_DirtyMin) return;
    int lo = std::max(0, m_DirtyMin - 1);
    int hi = std::min(m_Res - 1, m_DirtyMax + 1);
    FillRows(lo, hi);
    UploadRows(lo, hi);
    m_DirtyMin = 1 << 30;
    m_DirtyMax = -1;
}

bool World::Save(const std::string& path) {
    if (m_Heights.empty()) return false;
    std::ofstream out(path, std::ios::binary);
    if (!out.is_open()) {
        std::cerr << "[WORLD] Cannot save terrain to " << path << "\n";
        return false;
    }
    const char magic[4] = { 'T', 'R', 'N', '2' };
    const int32_t res = m_Res;
    out.write(magic, 4);
    out.write(reinterpret_cast<const char*>(&res), sizeof(res));
    out.write(reinterpret_cast<const char*>(&m_Size), sizeof(m_Size));
    out.write(reinterpret_cast<const char*>(m_Heights.data()),
              static_cast<std::streamsize>(m_Heights.size() * sizeof(float)));

    std::vector<uint8_t> mask(m_GrassMask.size());
    for (size_t i = 0; i < mask.size(); ++i) {
        mask[i] = static_cast<uint8_t>(glm::clamp(m_GrassMask[i], 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    out.write(reinterpret_cast<const char*>(mask.data()), static_cast<std::streamsize>(mask.size()));
    out.write(reinterpret_cast<const char*>(m_GrassHeight.data()),
              static_cast<std::streamsize>(m_GrassHeight.size() * sizeof(float)));
    out.write(reinterpret_cast<const char*>(m_GrassWind.data()),
              static_cast<std::streamsize>(m_GrassWind.size() * sizeof(float)));
    modified = false;
    return out.good();
}

bool World::Load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open() || m_Heights.empty()) return false;

    char magic[4] = {};
    int32_t res = 0;
    float size = 0.0f;
    in.read(magic, 4);
    in.read(reinterpret_cast<char*>(&res), sizeof(res));
    in.read(reinterpret_cast<char*>(&size), sizeof(size));

    bool isV1 = (magic[0] == 'T' && magic[1] == 'R' && magic[2] == 'N' && magic[3] == '1');
    bool isV2 = (magic[0] == 'T' && magic[1] == 'R' && magic[2] == 'N' && magic[3] == '2');
    if (!in || (!isV1 && !isV2) || res != m_Res || std::abs(size - m_Size) > 0.01f) {
        std::cerr << "[WORLD] terrain.dat does not match this world size; ignoring it.\n";
        return false;
    }

    std::vector<float> heights(m_Heights.size());
    std::vector<uint8_t> mask(m_GrassMask.size());
    in.read(reinterpret_cast<char*>(heights.data()), static_cast<std::streamsize>(heights.size() * sizeof(float)));
    in.read(reinterpret_cast<char*>(mask.data()), static_cast<std::streamsize>(mask.size()));
    if (!in) {
        std::cerr << "[WORLD] terrain.dat is truncated; ignoring it.\n";
        return false;
    }

    m_Heights = std::move(heights);
    for (size_t i = 0; i < mask.size(); ++i) m_GrassMask[i] = static_cast<float>(mask[i]) / 255.0f;

    if (isV2) {
        in.read(reinterpret_cast<char*>(m_GrassHeight.data()),
                static_cast<std::streamsize>(m_GrassHeight.size() * sizeof(float)));
        in.read(reinterpret_cast<char*>(m_GrassWind.data()),
                static_cast<std::streamsize>(m_GrassWind.size() * sizeof(float)));
    } else {
        std::fill(m_GrassHeight.begin(), m_GrassHeight.end(), grass.bladeHeight);
        std::fill(m_GrassWind.begin(), m_GrassWind.end(), grass.windStrength);
    }

    MarkAllDirty();
    Commit();
    modified = false;
    return true;
}