#include "game/Fire.h"
#include <algorithm>
#include <cmath>

using namespace glm;

namespace {
const int kCell = 4;                 // voxels per side of a burning cell
const size_t kMaxCells = 9000;
const int kReach = 16;               // how many cells a fire creeps through grass alone
inline bool burns(CutClass c) { return c == CC_PLANT || c == CC_LEAF || c == CC_WOOD; }
}

bool Fire::light(ivec3 cell, int reach) {
    if (cells.size() >= kMaxCells || cell.y * kCell < 40) return false;
    uint64_t k = key(cell);
    if (cells.count(k)) return false;
    int wood = 0, soft = 0;
    ivec3 b = cell * kCell;
    for (int z = 0; z < kCell; ++z) for (int y = 0; y < kCell; ++y) for (int x = 0; x < kCell; ++x) {
        uint8_t m = w->get(b.x + x, b.y + y, b.z + z);
        CutClass c = cutClass(m);
        if (c == CC_WOOD) ++wood; else if (c == CC_PLANT || c == CC_LEAF) ++soft;
    }
    if (!wood && !soft) return false;
    Cell c;
    c.wood = wood > 0;
    c.life = 0.9f + 0.03f * soft + 0.07f * wood + frnd() * 0.8f;
    c.reach = c.wood || soft > 20 ? kReach : reach;      // trees and thick growth feed the fire, thin grass lets it die out
    c.tick = frnd() * 0.3f;
    cells.emplace(k, c);
    return true;
}

void Fire::ignite(vec3 center, float radius) {
    vec3 cv = center * VOXELS_PER_METER / (float)kCell;
    int r = (int)std::ceil(radius * VOXELS_PER_METER / kCell);
    ivec3 c0 = ivec3(floor(cv));
    for (int z = -r; z <= r; ++z) for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x)
        if (x * x + y * y + z * z <= r * r) light(c0 + ivec3(x, y, z), kReach);
}

// While a cell burns its wood chars and glows and its leaves and grass shrivel away.
void Fire::smoulder(ivec3 cell, Cell& c) {
    ivec3 b = cell * kCell;
    float f = c.t / c.life;
    for (int n = 0; n < 10; ++n) {
        ivec3 p = b + ivec3(rnd() % kCell, rnd() % kCell, rnd() % kCell);
        uint8_t m = w->get(p.x, p.y, p.z);
        CutClass cc = cutClass(m);
        if (cc == CC_WOOD) {
            bool glow = frnd() < 0.55f * (1.f - f * 0.6f);
            uint8_t to = glow ? (uint8_t)Mat::Ember : (uint8_t)Mat::Charcoal;
            if (m != to) w->set(p.x, p.y, p.z, to);
        } else if (cc == CC_PLANT || cc == CC_LEAF) {
            w->set(p.x, p.y, p.z, frnd() < 0.3f ? (uint8_t)Mat::Ember : (uint8_t)0);
        }
    }
}

void Fire::dropAsh(ivec3 from, int amount) {
    for (int i = 0; i < amount; ++i) {
        ivec3 p = from + ivec3((int)(rnd() % (kCell + 2)) - 1, 0, (int)(rnd() % (kCell + 2)) - 1);
        if (w->get(p.x, p.y, p.z)) continue;
        int fall = 0;
        while (p.y > 40 && fall < 1600) {
            uint8_t below = w->get(p.x, p.y - 1, p.z);
            if (below && !matWater(below)) break;
            if (matWater(below)) { fall = -1; break; }       // ash that lands in water is gone
            --p.y; ++fall;
        }
        if (fall < 0 || fall >= 1600) continue;
        w->set(p.x, p.y, p.z, (rnd() & 3) ? (uint8_t)Mat::Ash : (uint8_t)Mat::AshDark);
    }
}

// Burnt out: what could burn is gone, and a little ash (its own and any that had settled on it) falls.
void Fire::finish(ivec3 cell) {
    ivec3 b = cell * kCell;
    int wood = 0, soft = 0, ash = 0;
    for (int z = 0; z < kCell; ++z) for (int y = 0; y < kCell; ++y) for (int x = 0; x < kCell; ++x) {
        ivec3 p = b + ivec3(x, y, z);
        uint8_t m = w->get(p.x, p.y, p.z);
        if (m == Mat::Ash || m == Mat::AshDark) {
            uint8_t under = w->get(p.x, p.y - 1, p.z);
            if (y == 0 && under && !burns(cutClass(under))) continue;    // ash already resting on the ground stays
            ++ash; w->set(p.x, p.y, p.z, 0);
            continue;
        }
        CutClass c = cutClass(m);
        if (c == CC_WOOD) ++wood; else if (c == CC_PLANT || c == CC_LEAF) ++soft; else continue;
        w->set(p.x, p.y, p.z, 0);
    }
    dropAsh(b, ash + (wood + 3) / 5 + (soft + 9) / 14);
}

void Fire::update(float dt, bool worldWritable) {
    if (cells.empty()) return;
    static const ivec3 N[6] = { {0,1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}, {0,-1,0} };
    static const float P[6] = { 0.85f, 0.42f, 0.42f, 0.42f, 0.42f, 0.22f };
    std::vector<std::pair<ivec3, int>> spread;
    std::vector<ivec3> done;
    int budget = 90;                                 // cells that may burn out this frame
    float puffChance = std::min(1.f, 150.f / (float)cells.size()) * std::min(1.f, dt * 14.f);
    for (auto& kv : cells) {
        Cell& c = kv.second;
        ivec3 cell = unkey(kv.first);
        c.t += dt; c.tick -= dt;
        vec3 pm = (vec3(cell * kCell) + 2.f) * VOXEL_SIZE;
        if (frnd() < puffChance) puffs.push_back(vec4(pm + vec3(frnd() - 0.5f, frnd() * 0.5f, frnd() - 0.5f) * 0.12f, frnd() < 0.82f ? 0.f : (frnd() < 0.7f ? 1.f : 2.f)));
        if (c.tick <= 0) {
            c.tick = 0.28f + frnd() * 0.12f;
            if (worldWritable) smoulder(cell, c);
            if (c.t > 0.35f)
                for (int i = 0; i < 6; ++i)
                    if (frnd() < P[i] * (c.wood ? 0.7f : 0.8f)) {
                        int reach = c.reach - 1;
                        if (reach > 0) spread.push_back({ cell + N[i], reach });
                    }
        }
        if (c.t >= c.life && worldWritable && budget > 0) { done.push_back(cell); --budget; }
    }
    for (auto& s : spread) light(s.first, s.second);
    if (!done.empty()) {
        vec3 lo(1e9f), hi(-1e9f);
        for (ivec3 cell : done) {
            finish(cell);
            cells.erase(key(cell));
            vec3 p = vec3(cell * kCell) + 2.f;
            lo = min(lo, p); hi = max(hi, p);
        }
        // let what the fire undermined fall, and refresh the sun shadows there
        vec3 mid = (lo + hi) * 0.5f;
        float rad = std::min(length(hi - lo) * 0.5f + 6.f, 60.f);
        checkT -= dt;
        if (checkT <= 0) { d->checkAround(mid * VOXEL_SIZE, rad); checkT = 0.35f; }
        else d->changed.push_back(vec4(mid, rad));
    }
}

bool Fire::burningAt(vec3 pos, float radius) const {
    if (cells.empty()) return false;
    vec3 cv = pos * VOXELS_PER_METER / (float)kCell;
    int r = std::max(1, (int)std::ceil(radius * VOXELS_PER_METER / kCell));
    ivec3 c0 = ivec3(floor(cv));
    for (int z = -r; z <= r; ++z) for (int y = -r; y <= r * 2; ++y) for (int x = -r; x <= r; ++x)
        if (cells.count(key(c0 + ivec3(x, y, z)))) return true;
    return false;
}

bool Fire::lightNear(vec3 from, vec3& pos, float& strength) const {
    if (cells.empty()) return false;
    vec3 sum(0); float wsum = 0; int n = 0;
    size_t stride = std::max<size_t>(1, cells.size() / 400), i = 0;
    for (auto& kv : cells) {
        if ((i++ % stride) != 0) continue;
        vec3 p = (vec3(unkey(kv.first) * kCell) + 2.f) * VOXEL_SIZE;
        float dist = distance(p, from);
        if (dist > 30.f) continue;
        float wgt = 1.f / (1.f + dist * dist * 0.02f);
        sum += p * wgt; wsum += wgt; ++n;
    }
    if (!n) return false;
    pos = sum / wsum + vec3(0, 0.4f, 0);
    strength = std::min(1.f, (float)(n * stride) / 120.f);
    return true;
}
