// src/Collision.h
// Header-only collision helpers (no OpenGL dependency).
//
//  * BuildColliderBoxes : turns a model's triangles into a small set of boxes that follow the real
//                         geometry (a tree gets a trunk-sized box + a raised canopy box, a house gets
//                         walls you can't pass but an interior you can walk into, etc.)
//  * MakeWorldBox       : places such a box in the world using the object's model matrix (full OBB,
//                         so rotation / non-uniform scale from the gizmo all work)
//  * SphereVsBox        : sphere-vs-oriented-box test with push-out vector; the character hitbox is a
//                         vertical chain of spheres (a capsule) tested with this.
#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Collision {

// Axis-aligned box in an asset's raw model space.
struct LocalBox {
    glm::vec3 min;
    glm::vec3 max;
};

// Oriented box in world space.
struct WorldBox {
    glm::vec3 center = glm::vec3(0.0f);
    glm::vec3 axis[3] = { glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, 1) };
    glm::vec3 half = glm::vec3(0.5f);
    glm::vec3 aabbMin = glm::vec3(0.0f); // world AABB of the OBB (broad phase)
    glm::vec3 aabbMax = glm::vec3(0.0f);
};

// model = T * R * S * T(pivot): the upper 3x3 columns are R * scale, so they stay orthogonal.
inline WorldBox MakeWorldBox(const glm::mat4& model, const LocalBox& lb) {
    WorldBox w;
    const glm::vec3 lc = (lb.min + lb.max) * 0.5f;
    const glm::vec3 lh = (lb.max - lb.min) * 0.5f;
    w.center = glm::vec3(model * glm::vec4(lc, 1.0f));

    for (int i = 0; i < 3; ++i) {
        glm::vec3 col(model[i]);
        float len = glm::length(col);
        if (len > 1e-6f) {
            w.axis[i] = col / len;
        } else {
            w.axis[i] = glm::vec3(0.0f);
            w.axis[i][i] = 1.0f;
            len = 1e-6f;
        }
        w.half[i] = lh[i] * len;
    }

    glm::vec3 ext(0.0f);
    for (int j = 0; j < 3; ++j) {
        for (int i = 0; i < 3; ++i) ext[j] += std::abs(w.axis[i][j]) * w.half[i];
    }
    w.aabbMin = w.center - ext;
    w.aabbMax = w.center + ext;
    return w;
}

// Solid sphere vs oriented box. On overlap: outNormal = direction to push the sphere,
// outPush = outNormal * penetration depth.
inline bool SphereVsBox(const glm::vec3& c, float r, const WorldBox& b,
                        glm::vec3& outPush, glm::vec3& outNormal) {
    const glm::vec3 d = c - b.center;
    const glm::vec3 local(glm::dot(d, b.axis[0]), glm::dot(d, b.axis[1]), glm::dot(d, b.axis[2]));
    const glm::vec3 closest = glm::clamp(local, -b.half, b.half);
    const glm::vec3 diff = local - closest;
    const float dist2 = glm::dot(diff, diff);
    if (dist2 >= r * r) return false;

    glm::vec3 nLocal(0.0f);
    float pen = 0.0f;
    if (dist2 > 1e-10f) {
        const float dist = std::sqrt(dist2);
        nLocal = diff / dist;
        pen = r - dist;
    } else {
        // Sphere centre is inside the box: leave through the nearest face.
        const glm::vec3 gap = b.half - glm::abs(local);
        int ax = 0;
        if (gap.y < gap[ax]) ax = 1;
        if (gap.z < gap[ax]) ax = 2;
        nLocal[ax] = (local[ax] >= 0.0f) ? 1.0f : -1.0f;
        pen = gap[ax] + r;
    }
    outNormal = b.axis[0] * nLocal.x + b.axis[1] * nLocal.y + b.axis[2] * nLocal.z;
    outPush = outNormal * pen;
    return true;
}

// Ray vs oriented box (dir must be normalized). Returns true if hit in [0, maxDist].
inline bool RayVsBox(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                     const WorldBox& b, float& outT, glm::vec3& outNormal) {
    const glm::vec3 p = b.center - origin;
    float tMin = -1e30f;
    float tMax = maxDist;
    glm::vec3 hitNormal(0.0f);

    for (int i = 0; i < 3; ++i) {
        const float e = glm::dot(b.axis[i], p);
        const float f = glm::dot(b.axis[i], dir);
        if (std::abs(f) > 1e-6f) {
            float t1 = (e - b.half[i]) / f;
            float t2 = (e + b.half[i]) / f;
            glm::vec3 n1 = -b.axis[i];
            if (t1 > t2) {
                std::swap(t1, t2);
                n1 = b.axis[i];
            }
            if (t1 > tMin) {
                tMin = t1;
                hitNormal = n1;
            }
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax || tMax < 0.0f) return false;
        } else {
            if (-e - b.half[i] > 0.0f || -e + b.half[i] < 0.0f) return false;
        }
    }

    if (tMin >= 0.0f && tMin <= maxDist) {
        outT = tMin;
        outNormal = hitNormal;
        return true;
    }
    if (tMax >= 0.0f && tMax <= maxDist) {
        outT = tMax;
        outNormal = -dir;
        return true;
    }
    return false;
}

// Ray vs sphere (dir must be normalized). Returns true if hit in [0, maxDist].
inline bool RayVsSphere(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                        const glm::vec3& center, float radius, float& outT) {
    const glm::vec3 oc = origin - center;
    const float b = glm::dot(oc, dir);
    const float c = glm::dot(oc, oc) - radius * radius;
    const float disc = b * b - c;
    if (disc < 0.0f) return false;
    const float sq = std::sqrt(disc);
    float t = -b - sq;
    if (t < 0.0f) t = -b + sq;
    if (t < 0.0f || t > maxDist) return false;
    outT = t;
    return true;
}

// Builds boxes that hug the triangle soup (positions in raw model space, 3 per triangle).
//
// The footprint is rasterised into an XZ grid (48 cells along the longest side). Each cell keeps the
// vertical intervals that triangles occupy, so a trunk is a tall thin column, a canopy is a raised
// slab, and a room is hollow. Cells with identical intervals are greedily merged into big boxes.
inline std::vector<LocalBox> BuildColliderBoxes(const std::vector<glm::vec3>& tris,
                                                const glm::vec3& bmin, const glm::vec3& bmax) {
    std::vector<LocalBox> out;
    const glm::vec3 size = bmax - bmin;
    const float maxXZ = std::max(size.x, size.z);
    if (tris.size() < 3 || !(maxXZ > 1e-5f)) {
        out.push_back({ bmin, bmax });
        return out;
    }

    const float cell = maxXZ / 48.0f;
    const int nx = std::max(1, static_cast<int>(std::ceil(size.x / cell)));
    const int nz = std::max(1, static_cast<int>(std::ceil(size.z / cell)));
    const float stepY = std::max(size.y, 1e-3f) / 48.0f;
    const int gapQ = 2;                                   // intervals closer than 2 steps are fused
    const float splitLen2 = (cell * 0.5f) * (cell * 0.5f); // split triangles until edges <= half a cell

    // Grid cells only decide which pieces of geometry get fused; every entry also remembers the
    // real extents of the geometry in it, so the final boxes are tight rather than cell-sized.
    struct Ent {
        int y0, y1;                 // quantised interval (grouping key only)
        float ylo, yhi;             // real vertical extent
        float xlo, xhi, zlo, zhi;   // real horizontal extent clipped to the cell
    };
    std::vector<std::vector<Ent>> cols(static_cast<size_t>(nx) * static_cast<size_t>(nz));

    auto mark = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
        const glm::vec3 lo = glm::min(a, glm::min(b, c));
        const glm::vec3 hi = glm::max(a, glm::max(b, c));
        const int x0 = std::clamp(static_cast<int>(std::floor((lo.x - bmin.x) / cell)), 0, nx - 1);
        const int x1 = std::clamp(static_cast<int>(std::floor((hi.x - bmin.x) / cell)), 0, nx - 1);
        const int z0 = std::clamp(static_cast<int>(std::floor((lo.z - bmin.z) / cell)), 0, nz - 1);
        const int z1 = std::clamp(static_cast<int>(std::floor((hi.z - bmin.z) / cell)), 0, nz - 1);
        const int y0 = std::max(0, static_cast<int>(std::floor((lo.y - bmin.y) / stepY)));
        int y1 = static_cast<int>(std::ceil((hi.y - bmin.y) / stepY));
        if (y1 <= y0) y1 = y0 + 1;
        for (int z = z0; z <= z1; ++z) {
            const float czMin = bmin.z + z * cell;
            for (int x = x0; x <= x1; ++x) {
                const float cxMin = bmin.x + x * cell;
                cols[static_cast<size_t>(z) * nx + x].push_back({
                    y0, y1, lo.y, hi.y,
                    std::max(lo.x, cxMin), std::min(hi.x, cxMin + cell),
                    std::max(lo.z, czMin), std::min(hi.z, czMin + cell) });
            }
        }
    };

    struct Tri { glm::vec3 a, b, c; };
    std::vector<Tri> stack;
    size_t splitBudget = 3000000;
    for (size_t i = 0; i + 2 < tris.size(); i += 3) {
        stack.push_back({ tris[i], tris[i + 1], tris[i + 2] });
        while (!stack.empty()) {
            const Tri t = stack.back();
            stack.pop_back();
            const glm::vec3 e0 = t.b - t.a, e1 = t.c - t.b, e2 = t.a - t.c;
            const float l0 = glm::dot(e0, e0), l1 = glm::dot(e1, e1), l2 = glm::dot(e2, e2);
            const float longest = std::max(l0, std::max(l1, l2));
            if (longest <= splitLen2 || splitBudget == 0) {
                mark(t.a, t.b, t.c);
                continue;
            }
            --splitBudget;
            if (l0 >= l1 && l0 >= l2) {
                const glm::vec3 m = (t.a + t.b) * 0.5f;
                stack.push_back({ t.a, m, t.c });
                stack.push_back({ m, t.b, t.c });
            } else if (l1 >= l2) {
                const glm::vec3 m = (t.b + t.c) * 0.5f;
                stack.push_back({ t.a, t.b, m });
                stack.push_back({ t.a, m, t.c });
            } else {
                const glm::vec3 m = (t.c + t.a) * 0.5f;
                stack.push_back({ t.a, t.b, m });
                stack.push_back({ m, t.b, t.c });
            }
        }
    }

    // Box record used while fusing: quantised key + real bounds.
    struct Cell {
        int y0, y1, z, x;
        glm::vec3 lo, hi;
    };
    auto fuse = [](Cell& dst, const glm::vec3& lo, const glm::vec3& hi) {
        dst.lo = glm::min(dst.lo, lo);
        dst.hi = glm::max(dst.hi, hi);
    };

    // 1) Fuse each column's vertical intervals.
    std::vector<Cell> cells;
    for (int z = 0; z < nz; ++z) {
        for (int x = 0; x < nx; ++x) {
            auto& iv = cols[static_cast<size_t>(z) * nx + x];
            if (iv.empty()) continue;
            std::sort(iv.begin(), iv.end(), [](const Ent& a, const Ent& b) {
                return a.y0 != b.y0 ? a.y0 < b.y0 : a.y1 < b.y1;
            });
            Cell cur{ iv[0].y0, iv[0].y1, z, x,
                      glm::vec3(iv[0].xlo, iv[0].ylo, iv[0].zlo),
                      glm::vec3(iv[0].xhi, iv[0].yhi, iv[0].zhi) };
            for (size_t k = 1; k < iv.size(); ++k) {
                const glm::vec3 lo(iv[k].xlo, iv[k].ylo, iv[k].zlo);
                const glm::vec3 hi(iv[k].xhi, iv[k].yhi, iv[k].zhi);
                if (iv[k].y0 <= cur.y1 + gapQ) {
                    cur.y1 = std::max(cur.y1, iv[k].y1);
                    fuse(cur, lo, hi);
                } else {
                    cells.push_back(cur);
                    cur = Cell{ iv[k].y0, iv[k].y1, z, x, lo, hi };
                }
            }
            cells.push_back(cur);
            iv.clear();
            iv.shrink_to_fit();
        }
    }

    // 2) Greedy merge: runs along X, then runs of equal runs along Z.
    std::sort(cells.begin(), cells.end(), [](const Cell& a, const Cell& b) {
        if (a.y0 != b.y0) return a.y0 < b.y0;
        if (a.y1 != b.y1) return a.y1 < b.y1;
        if (a.z != b.z) return a.z < b.z;
        return a.x < b.x;
    });
    struct Run { int y0, y1, z, x0, x1; glm::vec3 lo, hi; };
    std::vector<Run> runs;
    for (const Cell& c : cells) {
        if (!runs.empty()) {
            Run& r = runs.back();
            if (r.y0 == c.y0 && r.y1 == c.y1 && r.z == c.z && r.x1 + 1 == c.x) {
                r.x1 = c.x;
                r.lo = glm::min(r.lo, c.lo);
                r.hi = glm::max(r.hi, c.hi);
                continue;
            }
        }
        runs.push_back({ c.y0, c.y1, c.z, c.x, c.x, c.lo, c.hi });
    }
    std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) {
        if (a.y0 != b.y0) return a.y0 < b.y0;
        if (a.y1 != b.y1) return a.y1 < b.y1;
        if (a.x0 != b.x0) return a.x0 < b.x0;
        if (a.x1 != b.x1) return a.x1 < b.x1;
        return a.z < b.z;
    });
    struct Blk { int y0, y1, x0, x1, z1; glm::vec3 lo, hi; };
    std::vector<Blk> blocks;
    for (const Run& r : runs) {
        if (!blocks.empty()) {
            Blk& b = blocks.back();
            if (b.y0 == r.y0 && b.y1 == r.y1 && b.x0 == r.x0 && b.x1 == r.x1 && b.z1 + 1 == r.z) {
                b.z1 = r.z;
                b.lo = glm::min(b.lo, r.lo);
                b.hi = glm::max(b.hi, r.hi);
                continue;
            }
        }
        blocks.push_back({ r.y0, r.y1, r.x0, r.x1, r.z, r.lo, r.hi });
    }

    // 3) Emit boxes. Zero-thickness geometry (floors, planes, single-sided walls) gets a little
    //    thickness: downwards for horizontal surfaces so the walkable surface stays exact.
    const float minThick = std::max(cell * 0.1f, 1e-4f);
    out.reserve(blocks.size());
    for (const Blk& b : blocks) {
        LocalBox lb{ b.lo, b.hi };
        if (lb.max.y - lb.min.y < minThick) lb.min.y = lb.max.y - minThick;
        if (lb.max.x - lb.min.x < minThick) {
            const float mid = 0.5f * (lb.min.x + lb.max.x);
            lb.min.x = mid - 0.5f * minThick;
            lb.max.x = mid + 0.5f * minThick;
        }
        if (lb.max.z - lb.min.z < minThick) {
            const float mid = 0.5f * (lb.min.z + lb.max.z);
            lb.min.z = mid - 0.5f * minThick;
            lb.max.z = mid + 0.5f * minThick;
        }
        out.push_back(lb);
    }
    if (out.empty()) out.push_back({ bmin, bmax });
    return out;
}

} // namespace Collision
