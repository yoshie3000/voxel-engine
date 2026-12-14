#include "game/Destruction.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <glm/gtc/matrix_transform.hpp>

using namespace glm;

CutClass cutClass(uint8_t m) {
    using namespace Mat;
    if (m == Air || matWater(m)) return CC_AIR;
    if (m == Dirt || m == DirtDark || m == Soil || m == Litter || m == Path || m == Clay || m == LeafLitter || m == Mud || m == Sand || m == Peat || m == Ash || m == AshDark) return CC_SOIL;
    if ((m >= Grass0 && m <= FlowerWhite) || m == MushCap || m == MushStem || m == MushSpot || m == GlowShroom || m == Fern || m == FernLight || m == Cobweb ||
        m == Hay || m == HayDark || m == Reed || m == ReedHead || m == LilyPad || m == LilyFlower || m == Heather || m == HeatherDark || m == MarshGrass) return CC_PLANT;
    if ((m >= Leaf0 && m <= Needle1) || m == Fruit || m == Blossom || m == Ivy) return CC_LEAF;
    if (m == Bark || m == BarkDark || m == Wood || m == Moss || m == WoodRing || m == Plank || m == PlankDark || m == Birch || m == BirchMark || m == Thatch || m == Charcoal || m == Ember || m == Timber || m == TimberLight) return CC_WOOD;
    return CC_STONE;
}

namespace {
const float G = 9.81f;
inline float density(uint8_t m) { return cutClass(m) == CC_WOOD ? 1.0f : 0.06f; }
inline bool isGround(uint8_t m) { CutClass c = cutClass(m); return c == CC_STONE || c == CC_SOIL; }

const ivec3 N6[6] = { {0,-1,0},{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0} };

// Sparse per-voxel 16-bit marks, stored per 8x8x8 block.
class Marks {
public:
    uint16_t get(ivec3 p) const {
        uint64_t k = key(p);
        if (k == lastKey) return (*last)[idx(p)];
        auto it = m.find(k);
        if (it == m.end()) return 0;
        lastKey = k; last = it->second.get();
        return (*last)[idx(p)];
    }
    uint16_t& at(ivec3 p) {
        uint64_t k = key(p);
        if (k != lastKey) {
            auto& e = m[k];
            if (!e) { e.reset(new std::array<uint16_t, 512>()); e->fill(0); }
            lastKey = k; last = e.get();
        }
        return (*last)[idx(p)];
    }
private:
    static uint64_t key(ivec3 p) { return (uint64_t)(uint32_t)(p.x >> 3) | ((uint64_t)(uint32_t)(p.y >> 3) << 20) | ((uint64_t)(uint32_t)(p.z >> 3) << 40); }
    static int idx(ivec3 p) { return (p.x & 7) + (p.y & 7) * 8 + (p.z & 7) * 64; }
    std::unordered_map<uint64_t, std::unique_ptr<std::array<uint16_t, 512>>> m;
    mutable uint64_t lastKey = ~0ull; mutable std::array<uint16_t, 512>* last = nullptr;
};

template <class F> void each26(ivec3 p, F f) {
    for (int z = -1; z <= 1; ++z) for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x)
        if (x | y | z) f(p + ivec3(x, y, z));
}
}

// ---------------------------------------------------------------------------
// Cutting
// ---------------------------------------------------------------------------
int Destruction::cut(vec3 center, float radius, int mask, bool chop) {
    vec3 cv = center * VOXELS_PER_METER;
    ivec3 c = ivec3(floor(cv));
    int rv = (int)std::ceil(radius) + 2;
    int removed = 0;
    float r2 = radius * radius, shell2 = (radius + 2.2f) * (radius + 2.2f);
    std::vector<ivec3> shell;
    for (int z = -rv; z <= rv; ++z) for (int y = -rv; y <= rv; ++y) for (int x = -rv; x <= rv; ++x) {
        ivec3 p = c + ivec3(x, y, z);
        vec3 d = vec3(p) + 0.5f - cv;
        float d2 = dot(d, d);
        if (d2 > shell2) continue;
        uint8_t m = w->get(p.x, p.y, p.z);
        CutClass cc = cutClass(m);
        if (cc == CC_AIR) continue;
        bool can = (cc == CC_PLANT && (mask & CUT_PLANT)) || (cc == CC_LEAF && (mask & CUT_LEAF)) || (cc == CC_WOOD && (mask & CUT_WOOD)) ||
                   (cc == CC_SOIL && (mask & CUT_SOIL) && d2 <= r2 * 0.3f) || (cc == CC_STONE && (mask & CUT_STONE));
        if (can && d2 <= r2 && p.y >= 40) {
            w->set(p.x, p.y, p.z, 0);
            if ((removed++ & 3) == 0 && chips.size() < 600) chips.push_back({ (vec3(p) + 0.5f) * VOXEL_SIZE, m });
        } else if (cc >= CC_PLANT) shell.push_back(p);
    }
    if (removed) {
        seeds.insert(seeds.end(), shell.begin(), shell.end());
        if (chop) chops.push_back(c);
        changed.push_back(vec4(cv, radius + 2.f));
    }
    return removed;
}

CutClass Destruction::slash(vec3 origin, vec3 dir, float range, float woodRadius) {
    dir = normalize(dir);
    float t = 0;
    for (int i = 0; i < 10 && t < range; ++i) {
        RayHit h = w->raycast(origin + dir * t, dir, range - t, false);
        if (!h.hit) return CC_AIR;
        CutClass cc = cutClass(h.mat);
        if (cc == CC_PLANT || cc == CC_LEAF) {
            cut(h.pos, 4.0f, CUT_PLANT | CUT_LEAF);
            t += h.t + 0.05f;
            continue;
        }
        if (cc == CC_WOOD) { cut(h.pos + dir * 0.06f, woodRadius, CUT_PLANT | CUT_LEAF | CUT_WOOD, true); return cc; }
        if (cc == CC_SOIL) { cut(h.pos + dir * 0.02f, 4.5f, CUT_PLANT | CUT_SOIL); return cc; }
        return cc;
    }
    return CC_AIR;
}

void Destruction::checkAround(vec3 center, float radius) {
    vec3 cv = center * VOXELS_PER_METER;
    ivec3 c = ivec3(floor(cv));
    int rv = (int)std::ceil(radius) + 3;
    float in2 = (radius - 2.f) * (radius - 2.f), out2 = (radius + 3.f) * (radius + 3.f);
    for (int z = -rv; z <= rv; ++z) for (int y = -rv; y <= rv; ++y) for (int x = -rv; x <= rv; ++x) {
        float d2 = (float)(x * x + y * y + z * z);
        if (d2 < in2 || d2 > out2) continue;
        ivec3 p = c + ivec3(x, y, z);
        if (cutClass(w->get(p.x, p.y, p.z)) >= CC_PLANT) seeds.push_back(p);
    }
    chops.push_back(c);
    changed.push_back(vec4(cv, radius + 3.f));
}

// ---------------------------------------------------------------------------
// Support analysis (runs on a worker thread, only reads the world)
// ---------------------------------------------------------------------------
Destruction::JobResult Destruction::analyse(std::vector<ivec3> seedList, std::vector<ivec3> chopList) const {
    JobResult res;
    auto t0 = std::chrono::steady_clock::now();
    const VoxelWorld& W = *w;
    Marks claimed;                       // 1 = visited by a support flood, 2 = part of a body
    auto get = [&](ivec3 p) { return W.get(p.x, p.y, p.z); };

    // Depth-first flood that prefers going down, so anchored objects are recognised quickly.
    auto flood = [&](ivec3 start, CutClass cls, size_t cap, std::vector<ivec3>& out) -> bool {
        std::vector<ivec3> stack{ start };
        claimed.at(start) = 1;
        bool anchored = false;
        while (!stack.empty()) {
            ivec3 p = stack.back(); stack.pop_back();
            out.push_back(p);
            if (out.size() > cap) { anchored = true; break; }
            for (int i = 5; i >= 0; --i) {
                uint8_t m = get(p + N6[i]);
                if (!m) continue;
                CutClass c = cutClass(m);
                if (c == CC_STONE || c == CC_SOIL || (cls != CC_WOOD && c == CC_WOOD)) { anchored = true; break; }
            }
            if (anchored) break;
            // push the downward neighbours last so they are visited first
            for (int y = 1; y >= -1; --y) for (int z = -1; z <= 1; ++z) for (int x = -1; x <= 1; ++x) {
                if (!(x | y | z)) continue;
                ivec3 q = p + ivec3(x, y, z);
                if (cutClass(get(q)) != cls) continue;
                uint16_t& mk = claimed.at(q);
                if (mk) continue;
                mk = 1;
                stack.push_back(q);
            }
        }
        if (anchored) for (auto& q : stack) claimed.at(q) = 1;
        return !anchored;
    };

    // Leaves carried by a set of wood voxels: nearest-wood assignment through touching leaves.
    auto gatherLeaves = [&](const std::vector<ivec3>& wood, const Marks& inBody, std::vector<ivec3>& leaves) {
        Marks dist, other;
        std::vector<ivec3> queue, foreign;
        for (auto& p : wood) for (int i = 0; i < 6; ++i) {
            ivec3 q = p + N6[i];
            if (cutClass(get(q)) != CC_LEAF) continue;
            uint16_t& d = dist.at(q);
            if (!d) { d = 1; queue.push_back(q); }
        }
        for (size_t head = 0; head < queue.size() && queue.size() < 700000; ++head) {
            ivec3 p = queue[head];
            uint16_t d = dist.get(p);
            if (d >= 220) continue;
            each26(p, [&](ivec3 q) {
                CutClass c = cutClass(get(q));
                if (c == CC_LEAF) { uint16_t& e = dist.at(q); if (!e) { e = (uint16_t)(d + 1); queue.push_back(q); } }
                else if (c == CC_WOOD && inBody.get(q) != 2 && foreign.size() < 20000) foreign.push_back(q);
            });
        }
        if (!foreign.empty()) {          // another tree touches this canopy: it keeps the leaves nearer to it
            std::vector<ivec3> q2;
            for (auto& p : foreign) each26(p, [&](ivec3 q) {
                if (!dist.get(q)) return;
                uint16_t& e = other.at(q);
                if (!e) { e = 1; q2.push_back(q); }
            });
            for (size_t head = 0; head < q2.size(); ++head) {
                ivec3 p = q2[head];
                uint16_t d = other.get(p);
                each26(p, [&](ivec3 q) {
                    uint16_t mine = dist.get(q);
                    if (!mine || mine <= d + 1) return;
                    uint16_t& e = other.at(q);
                    if (!e) { e = (uint16_t)(d + 1); q2.push_back(q); }
                });
            }
        }
        for (auto& p : queue) { uint16_t o = other.get(p); if (!o || o >= dist.get(p)) leaves.push_back(p); }
    };

    auto addBody = [&](const std::vector<ivec3>& wood, bool withLeaves) -> Build& {
        res.builds.emplace_back();
        Build& b = res.builds.back();
        Marks in;
        for (auto& p : wood) { in.at(p) = 2; claimed.at(p) = 2; }
        b.cells = wood;
        if (withLeaves) {
            std::vector<ivec3> leaves;
            gatherLeaves(wood, in, leaves);
            for (auto& p : leaves) if (claimed.get(p) != 2) { claimed.at(p) = 2; b.cells.push_back(p); }
        }
        b.mats.reserve(b.cells.size());
        for (auto& p : b.cells) b.mats.push_back(get(p));
        return b;
    };

    // 1. Pieces that no longer reach the ground at all.
    for (auto& s : seedList) {
        CutClass cls = cutClass(get(s));
        if (cls < CC_PLANT || claimed.get(s)) continue;
        std::vector<ivec3> comp;
        size_t cap = cls == CC_WOOD ? 1500000 : cls == CC_LEAF ? 120000 : 6000;
        if (!flood(s, cls, cap, comp)) continue;
        size_t minBody = cls == CC_WOOD ? 400 : cls == CC_LEAF ? 40 : 60;
        Build& b = addBody(comp, cls == CC_WOOD);
        b.debrisOnly = b.cells.size() < minBody;
        if (!chopList.empty()) {
            vec3 c(0); for (auto& p : comp) c += vec3(p); c /= (float)comp.size();
            vec3 d = c - vec3(chopList[0]); d.y = 0;
            if (dot(d, d) > 1.f) b.push = normalize(d);
        }
    }

    // 2. Trunks that are cut part of the way through: does the remaining wood hold the tree?
    for (auto& P : chopList) {
        const int R = 48, SPAN = 9;
        int counts[2 * SPAN + 1]; int best = -1, mx = 0;
        for (int i = 0; i <= 2 * SPAN; ++i) {
            int y = P.y - SPAN + i, n = 0;
            for (int z = -R; z <= R; ++z) for (int x = -R; x <= R; ++x) {
                if (x * x + z * z > R * R) continue;
                ivec3 q(P.x + x, y, P.z + z);
                if (cutClass(get(q)) == CC_WOOD && claimed.get(q) != 2) ++n;
            }
            counts[i] = n; mx = std::max(mx, n);
            if (best < 0 || n < counts[best]) best = i;
        }
        if (mx < 16 || counts[best] > mx * 0.8f) continue;       // not a trunk, or barely scratched
        int ys = P.y - SPAN + best;
        // everything above the weakest layer
        int seedLayer = ys + 1;
        while (seedLayer <= P.y + SPAN && counts[seedLayer - (P.y - SPAN)] == 0) ++seedLayer;
        if (seedLayer > P.y + SPAN) continue;
        Marks up;
        std::vector<ivec3> wood, stack;
        for (int z = -R; z <= R; ++z) for (int x = -R; x <= R; ++x) {
            if (x * x + z * z > R * R) continue;
            ivec3 q(P.x + x, seedLayer, P.z + z);
            if (cutClass(get(q)) == CC_WOOD && claimed.get(q) != 2) { up.at(q) = 1; stack.push_back(q); }
        }
        bool supported = false;
        dvec3 sum(0); int top = ys;
        while (!stack.empty() && !supported) {
            ivec3 p = stack.back(); stack.pop_back();
            wood.push_back(p); sum += dvec3(p); top = std::max(top, p.y);
            if (wood.size() > 1500000) { supported = true; break; }
            int dx = p.x - P.x, dz = p.z - P.z;
            if (dx * dx + dz * dz > 64 * 64) for (int i = 0; i < 6; ++i) if (isGround(get(p + N6[i]))) { supported = true; break; }
            each26(p, [&](ivec3 q) {
                if (q.y <= ys || cutClass(get(q)) != CC_WOOD || claimed.get(q) == 2) return;
                uint16_t& mk = up.at(q);
                if (!mk) { mk = 1; stack.push_back(q); }
            });
        }
        if (supported || wood.size() < 200) continue;
        vec3 com = vec3(sum / (double)wood.size());
        {   // only upright trunks bend over a cut; a log on the ground is held along its length
            vec3 off = com - (vec3(P) + 0.5f);
            if (off.y < 1.5f * length(vec2(off.x, off.z)) + 8.f) continue;
        }
        float M = (float)wood.size() * 1.1f, H = (float)(top - ys);
        // the remaining layer
        std::vector<ivec3> S;
        vec3 sc(0);
        for (int z = -R; z <= R; ++z) for (int x = -R; x <= R; ++x) {
            if (x * x + z * z > R * R) continue;
            ivec3 q(P.x + x, ys, P.z + z);
            if (cutClass(get(q)) == CC_WOOD && claimed.get(q) != 2) { S.push_back(q); sc += vec3(q); }
        }
        vec3 dir(0); float L = 0; vec3 pivot(vec3(P) + 0.5f);
        bool severed = S.empty();
        if (!severed) {
            sc /= (float)S.size();
            dir = com - sc; dir.y = 0; L = length(dir);
            vec3 notch = vec3(P) - sc; notch.y = 0;
            if (L < 0.75f) dir = length(notch) > 0.5f ? notch : vec3(1, 0, 0);
            dir = normalize(dir);
            float I = 0, cmax = 0.5f;
            for (auto& q : S) { float x = dot(vec3(q) - sc, dir); I += x * x + 1.f / 12.f; cmax = std::max(cmax, std::fabs(x) + 0.5f); }
            float Z = I / cmax;
            const float K = 9.0f;        // strength: about 60% of a straight trunk has to go
            if (M * std::max(L, 0.3f) < K * H * Z) continue;
            float edge = 0;
            for (auto& q : S) edge = std::max(edge, dot(vec3(q) - sc, dir));
            // hinge on the edge of the remaining wood, but never beyond the weight it carries
            pivot = sc + 0.5f + dir * std::min(edge + 0.5f, std::max(L - 1.0f, 0.f)); pivot.y = (float)ys + 1.f;
        } else {
            dir = com - (vec3(P) + 0.5f); dir.y = 0;
            dir = length(dir) > 0.5f ? normalize(dir) : vec3(1, 0, 0);
        }
        Build& b = addBody(wood, true);
        b.splinters = S;
        b.hinge = !severed; b.pivot = pivot; b.fallDir = dir; b.push = dir;
    }

    // 3. Timber: built wood (beams, planks, posts, doors) around a hit. A piece that still touches stone or
    //    earth only stays up if that footing is under its weight; a beam cut off from one of its supports,
    //    or a stub left hanging from a wall, tips and comes down at the hit.
    for (auto& P : chopList) {
        Marks seen;
        for (int z = -9; z <= 9; ++z) for (int y = -9; y <= 9; ++y) for (int x = -9; x <= 9; ++x) {
            ivec3 s0 = P + ivec3(x, y, z);
            if (x * x + y * y + z * z > 81 || cutClass(get(s0)) != CC_WOOD || claimed.get(s0) == 2 || seen.get(s0)) continue;
            std::vector<ivec3> comp{ s0 };
            seen.at(s0) = 1;
            dvec3 sum(0), anchorSum(0);
            ivec3 amn(1 << 30), amx(-(1 << 30));
            size_t bark = 0, anchors = 0;
            bool tooBig = false;
            for (size_t head = 0; head < comp.size(); ++head) {
                ivec3 q = comp[head];
                uint8_t m = get(q);
                if (m == Mat::Bark || m == Mat::BarkDark || m == Mat::Birch || m == Mat::BirchMark || m == Mat::Moss) ++bark;
                sum += dvec3(q);
                for (int i = 0; i < 6; ++i) {
                    ivec3 nb = q + N6[i];
                    uint8_t nm = get(nb);
                    if (!nm) continue;
                    CutClass c = cutClass(nm);
                    if (c == CC_STONE || c == CC_SOIL) { ++anchors; anchorSum += dvec3(q); amn = min(amn, q); amx = max(amx, q); }
                }
                each26(q, [&](ivec3 nb) {
                    if (cutClass(get(nb)) != CC_WOOD || claimed.get(nb) == 2) return;
                    uint16_t& mk = seen.at(nb);
                    if (!mk) { mk = 1; comp.push_back(nb); }
                });
                if (comp.size() > 250000) { tooBig = true; break; }
            }
            if (tooBig || !anchors || comp.size() < 30 || bark * 25 > comp.size()) continue;    // too large, loose (step 1), a splinter, or a tree
            vec3 com = vec3(sum / (double)comp.size());
            const float margin = 2.5f;
            bool over = com.x >= amn.x - margin && com.x <= amx.x + 1 + margin && com.z >= amn.z - margin && com.z <= amx.z + 1 + margin;
            // footing under the weight holds it; so does being gripped along much of its surface (set in a wall or floor)
            if (over || anchors * 6 > comp.size()) continue;
            Build& b = addBody(comp, false);
            vec3 away = com - vec3(anchorSum / (double)anchors); away.y = 0;
            if (dot(away, away) > 0.25f) b.push = normalize(away) * 0.4f;
        }
    }

    for (auto& b : res.builds) if (!b.debrisOnly) finishBuild(b);
    res.ms = (float)std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return res;
}

// Local grid, mesh, mass properties and contact samples of a new body.
void Destruction::finishBuild(Build& b) const {
    ivec3 mn(1 << 30), mx(-(1 << 30));
    for (auto& p : b.cells) { mn = min(mn, p); mx = max(mx, p); }
    b.origin = mn - 1;
    ivec3 dim = mx - mn + 3;
    RigidBody& body = b.body;
    body.vox.resize(b.cells.size());
    dvec3 sum(0); double mass = 0;
    for (size_t i = 0; i < b.cells.size(); ++i) {
        ivec3 l = b.cells[i] - b.origin;
        body.vox[i] = { (int16_t)l.x, (int16_t)l.y, (int16_t)l.z, b.mats[i], 0 };
        double m = density(b.mats[i]);
        sum += (dvec3(l) + 0.5) * m; mass += m;
        if (cutClass(b.mats[i]) == CC_WOOD) body.wood = true;
    }
    body.com = vec3(sum / mass);
    body.mass = (float)mass;
    dmat3 I(0);
    double rmax = 0;
    for (auto& v : body.vox) {
        dvec3 d = (dvec3(v.x, v.y, v.z) + 0.5 - dvec3(body.com)) * (double)VOXEL_SIZE;
        double m = density(v.mat), d2 = dot(d, d);
        rmax = std::max(rmax, d2);
        I[0][0] += m * (d2 - d.x * d.x); I[1][1] += m * (d2 - d.y * d.y); I[2][2] += m * (d2 - d.z * d.z);
        I[0][1] -= m * d.x * d.y; I[0][2] -= m * d.x * d.z; I[1][2] -= m * d.y * d.z;
    }
    I[1][0] = I[0][1]; I[2][0] = I[0][2]; I[2][1] = I[1][2];
    double own = mass * VOXEL_SIZE * VOXEL_SIZE * 0.5;      // keeps tiny or thin bodies well conditioned
    I[0][0] += own; I[1][1] += own; I[2][2] += own;
    body.invInertia = mat3(inverse(I));
    body.radius = (float)std::sqrt(rmax) + VOXEL_SIZE;

    VoxelModel model(dim.x, dim.y, dim.z, body.com);
    for (auto& v : body.vox) model.set(v.x, v.y, v.z, v.mat);
    // The painted renderer draws the body with the land's own mesher, so a tree looks the same the moment it
    // breaks loose. Bodies too thin for it (it works on 5 cm cells) keep the cube mesh.
    if (r && r->painted) PaintedWorld::meshBody(b.cells.data(), b.mats.data(), b.cells.size(), (vec3(b.origin) + body.com) * VOXEL_SIZE, b.paint);
    if (b.paint.empty()) b.mesh = model.meshCells(body.vox.data(), body.vox.size());

    // contact samples: exposed wood (or anything, for bodies without wood)
    std::vector<vec3> all;
    for (auto& v : body.vox) {
        if (body.wood && cutClass(v.mat) != CC_WOOD) continue;
        bool open = false;
        for (int i = 0; i < 6 && !open; ++i) open = model.get(v.x + N6[i].x, v.y + N6[i].y, v.z + N6[i].z) == 0;
        if (open) all.push_back((vec3(v.x, v.y, v.z) + 0.5f - body.com) * VOXEL_SIZE);
    }
    size_t want = body.wood ? 260 : 60, stride = std::max<size_t>(1, all.size() / want);
    for (size_t i = stride / 2; i < all.size(); i += stride) body.samples.push_back(all[i]);
    body.pos = (vec3(b.origin) + body.com) * VOXEL_SIZE;
}

void Destruction::applyBuild(Build& b) {
    int n = 0;
    for (size_t i = 0; i < b.cells.size(); ++i) {
        ivec3 p = b.cells[i];
        if (w->get(p.x, p.y, p.z) != b.mats[i]) continue;
        w->set(p.x, p.y, p.z, 0);
        if (b.debrisOnly || (n++ % 4096) == 0) if (chips.size() < 900) chips.push_back({ (vec3(p) + 0.5f) * VOXEL_SIZE, b.mats[i] });
    }
    for (auto& p : b.splinters) {
        uint8_t m = w->get(p.x, p.y, p.z);
        if (cutClass(m) != CC_WOOD) continue;
        w->set(p.x, p.y, p.z, 0);
        if (chips.size() < 900) chips.push_back({ (vec3(p) + 0.5f) * VOXEL_SIZE, m });
    }
    if (b.debrisOnly || b.cells.empty()) return;
    {
        ivec3 mn(1 << 30), mx(-(1 << 30));
        for (auto& p : b.cells) { mn = min(mn, p); mx = max(mx, p); }
        w->compactRegion(mn, mx);
    }
    RigidBody body = std::move(b.body);
    body.mesh = b.paint.empty() ? r->addMesh(b.mesh) : r->addPaintedBody(b.paint);
    changed.push_back(vec4(body.pos * VOXELS_PER_METER, body.radius * VOXELS_PER_METER + 2.f));
    if (b.hinge) {
        body.hinge = true;
        body.pivot = b.pivot * VOXEL_SIZE;
        body.axis = normalize(cross(vec3(0, 1, 0), b.fallDir));
        body.pos0 = body.pos;
        body.omega = 0.12f;
        vec3 rc = body.pos - body.pivot;
        rc -= body.axis * dot(rc, body.axis);
        float Icom = 1.f / std::max(1e-9f, dot(body.axis, body.invInertia * body.axis));   // rot is identity at birth
        body.hingeInertia = Icom + body.mass * dot(rc, rc);
    } else if (body.wood && body.radius > 1.0f) {
        body.angVel = cross(vec3(0, 1, 0), b.push) * 0.35f;    // a severed trunk starts to go over
    }
    if (body.wood && body.radius > 1.5f) ++felled;
    bodies.push_back(std::move(body));
}

// ---------------------------------------------------------------------------
// Rigid bodies
// ---------------------------------------------------------------------------
void Destruction::simulate(RigidBody& b, float dt, int index) {
    b.age += dt;
    b.impactCooldown -= dt;
    auto solidAt = [&](vec3 p) { ivec3 v = ivec3(floor(p * VOXELS_PER_METER)); return w->solid(v.x, v.y, v.z); };

    if (b.hinge) {
        vec3 fall = cross(b.axis, vec3(0, 1, 0));
        vec3 rc0 = b.pos0 - b.pivot;
        mat3 R = mat3(rotate(mat4(1), b.theta, b.axis));
        vec3 rc = R * rc0;
        float lever = dot(rc, fall) + 0.02f;
        b.omega += b.mass * G * lever / b.hingeInertia * dt;
        b.omega *= 1.f - 0.05f * dt;
        b.theta += b.omega * dt;
        R = mat3(rotate(mat4(1), b.theta, b.axis));
        b.rot = quat_cast(R);
        b.pos = b.pivot + R * rc0;
        b.angVel = b.axis * b.omega;
        b.vel = cross(b.angVel, b.pos - b.pivot);
        bool release = b.theta > 1.45f;
        if (b.theta > 0.3f) {
            int hits = 0;
            for (auto& s : b.samples) {
                vec3 p = b.pos + R * s;
                if (distance(p, b.pivot) < 0.8f) continue;
                if (solidAt(p) && ++hits >= 2) { release = true; break; }
            }
        }
        if (release) b.hinge = false;
        return;
    }

    mat3 R = mat3_cast(b.rot);
    mat3 invI = R * b.invInertia * transpose(R) / 1.0f;
    b.vel.y -= G * dt;
    b.vel *= 1.f - 0.02f * dt; b.angVel *= 1.f - 0.25f * dt;
    struct Contact { vec3 r, n; };
    Contact cs[96]; int nc = 0;
    for (size_t i = 0; i < b.samples.size() && nc < 96; ++i) {
        vec3 rr = R * b.samples[i];
        vec3 p = b.pos + rr;
        if (!solidAt(p)) continue;
        vec3 n(0);
        const float e = VOXEL_SIZE * 1.5f;
        if (!solidAt(p + vec3(0, e, 0))) n.y += 1; if (!solidAt(p - vec3(0, e, 0))) n.y -= 1;
        if (!solidAt(p + vec3(e, 0, 0))) n.x += 1; if (!solidAt(p - vec3(e, 0, 0))) n.x -= 1;
        if (!solidAt(p + vec3(0, 0, e))) n.z += 1; if (!solidAt(p - vec3(0, 0, e))) n.z -= 1;
        n = dot(n, n) > 0.5f ? normalize(n) : vec3(0, 1, 0);
        cs[nc++] = { rr, n };
    }
    float worst = 0; vec3 worstPos(0);
    for (int iter = 0; iter < 3; ++iter) for (int i = 0; i < nc; ++i) {
        const Contact& c = cs[i];
        vec3 vrel = b.vel + cross(b.angVel, c.r);
        float vn = dot(vrel, c.n);
        if (vn >= 0) continue;
        if (iter == 0 && -vn > worst) { worst = -vn; worstPos = b.pos + c.r; }
        vec3 rn = cross(c.r, c.n);
        float k = 1.f / b.mass + dot(c.n, cross(invI * rn, c.r));
        float rest = -vn > 1.5f ? 0.12f : 0.f;
        float jn = -(1.f + rest) * vn / k;
        vec3 imp = c.n * jn;
        vec3 vt = vrel - c.n * vn;
        float vtl = length(vt);
        if (vtl > 1e-4f) {
            vec3 t = vt / vtl;
            vec3 rt = cross(c.r, t);
            float kt = 1.f / b.mass + dot(t, cross(invI * rt, c.r));
            imp -= t * std::min(0.7f * jn, vtl / kt);
        }
        b.vel += imp / b.mass;
        b.angVel += invI * cross(c.r, imp);
    }
    if (nc) {
        vec3 push(0);
        for (int i = 0; i < nc; ++i) push += cs[i].n;
        b.pos += push / (float)nc * (VOXEL_SIZE * 0.12f);
        b.vel *= 1.f - 1.5f * dt; b.angVel *= 1.f - 3.0f * dt;     // contact losses: bark, soil and grass are not billiard balls
        if (worst > 2.2f && b.impactCooldown <= 0) { impacts.push_back({ worstPos, worst, index }); b.impactCooldown = 0.25f; }
    }
    b.pos += b.vel * dt;
    float wl = length(b.angVel);
    if (wl > 1e-5f) b.rot = normalize(angleAxis(wl * dt, b.angVel / wl) * b.rot);

    // Rest: a body that has hardly moved for a second is done, even if the solver still jitters
    // (a tree leaning in another tree's crown never gets perfectly still).
    b.checkT += dt;
    if (b.checkT > 1.0f) {
        if (distance(b.pos, b.checkPos) < 0.12f && std::fabs(dot(b.rot, b.checkRot)) > 0.9990f && nc) b.stamping = true;
        b.checkT = 0; b.checkPos = b.pos; b.checkRot = b.rot;
    }
    bool slow = length(b.vel) < 0.35f && wl < 0.5f;
    b.restT = (nc && slow) ? b.restT + dt : 0;
    if (b.restT > 0.5f || b.age > (b.vox.size() < 5000 ? 6.f : 14.f) || b.pos.y < 0.5f) b.stamping = true;
}

// Write a resting body back into the grid, a slice per frame. Each voxel is splatted at eight
// sub-positions so the rotated shape has no pinholes.
bool Destruction::stamp(RigidBody& b, int budget) {
    mat3 R = mat3_cast(b.rot);
    vec3 base = b.pos * VOXELS_PER_METER;
    size_t end = std::min(b.vox.size(), b.stampCursor + (size_t)budget);
    for (size_t i = b.stampCursor; i < end; ++i) {
        const BodyVoxel& v = b.vox[i];
        bool wood = cutClass(v.mat) == CC_WOOD;
        vec3 l = vec3(v.x, v.y, v.z) + 0.5f - b.com;
        for (int k = 0; k < 8; ++k) {
            vec3 o((k & 1) ? 0.25f : -0.25f, (k & 2) ? 0.25f : -0.25f, (k & 4) ? 0.25f : -0.25f);
            ivec3 p = ivec3(floor(base + R * (l + o)));
            if (p.y < 1 || !w->inBounds(p.x, p.y, p.z)) continue;
            uint8_t cur = w->get(p.x, p.y, p.z);
            if (cur == 0 || (wood && (cutClass(cur) == CC_PLANT || cutClass(cur) == CC_LEAF))) w->set(p.x, p.y, p.z, v.mat);
        }
    }
    b.stampCursor = end;
    return end >= b.vox.size();
}

void Destruction::update(float dt, bool worldWritable) {
    if (job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        JobResult res = job.get();
        lastJobMs = res.ms;
        for (auto& b : res.builds) ready.push_back(std::move(b));
    }
    if (worldWritable && !ready.empty()) {
        auto t0 = std::chrono::steady_clock::now();
        size_t vox = 0, quads = 0;
        for (auto& b : ready) { vox += b.cells.size(); quads += b.mesh.indices.size() / 6; applyBuild(b); }
        ready.clear();
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (vox > 20000) printf("[destruction] new body: %zu voxels, %zu quads, analysis %.0f ms in the background, hand-over %.1f ms\n", vox, quads, lastJobMs, ms);
    }
    if (!job.valid() && ready.empty() && (!seeds.empty() || !chops.empty())) {
        job = std::async(std::launch::async, [this, s = std::move(seeds), c = std::move(chops)]() { return analyse(s, c); });
        seeds.clear(); chops.clear();
    }
    int steps = std::min(4, std::max(1, (int)std::ceil(dt * 120.f)));
    auto stampStart = std::chrono::steady_clock::now();
    int stampBudget = 1;
    for (size_t i = 0; i < bodies.size(); ++i) {
        RigidBody& b = bodies[i];
        if (!b.stamping) { for (int s = 0; s < steps && !b.stamping; ++s) simulate(b, dt / steps, (int)i); continue; }
        if (!worldWritable || stampBudget <= 0) continue;
        bool done = false;       // a couple of milliseconds per frame, so landing never costs a visible hitch
        while (!done && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - stampStart).count() < 2.5) done = stamp(b, 600);
        if (!done) stampBudget = 0;
        if (done) {
            changed.push_back(vec4(b.pos * VOXELS_PER_METER, b.radius * VOXELS_PER_METER + 2.f));
            r->freeMesh(b.mesh);
            b.mesh = -2;
        }
    }
    bodies.erase(std::remove_if(bodies.begin(), bodies.end(), [](const RigidBody& b) { return b.mesh == -2; }), bodies.end());
}

void Destruction::draw() {
    for (auto& b : bodies) {
        mat4 m = translate(mat4(1), b.pos) * mat4_cast(b.rot);
        if (b.vox.size() > 20000) r->drawMeshDepth(b.mesh, m);   // big canopies overlap themselves many times
        r->drawMesh(b.mesh, m);
    }
}

bool Destruction::bodyNear(int body, vec3 p, float radius) const {
    if (body < 0 || body >= (int)bodies.size()) return false;
    const RigidBody& b = bodies[body];
    if (distance(p, b.pos) > b.radius + radius) return false;
    mat3 R = mat3_cast(b.rot);
    for (auto& s : b.samples) if (distance(b.pos + R * s, p) < radius) return true;
    return false;
}
