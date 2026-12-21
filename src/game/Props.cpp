// Set pieces of the great rooms (a throne, a rack, a tomb ...) as smooth textured models. The world generator builds
// each piece as a plain core of voxels, which is what the hero bumps into, and lists it in WorldInfo::props; here the
// model from assets/props/ is stood over that core. A piece whose model is missing shows its core.
#include "game/Game.h"
#include "game/GameUtil.h"
#include "render/SkinnedModel.h"
#include "render/VoxelModel.h"
#include "world/Materials.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cstdio>

using namespace glm;
using namespace gameutil;

namespace {
// file, and how the model is set into the piece's frame: `byLength` fits its longer side on the floor to the size the
// generator gives (else its height), and lays that side across the way the piece faces; turn: quarter turns to bring
// the model's front (as it was made) to +Z.
struct PropDef { const char* file; bool byLength; int turn; float sink; };
const PropDef kProps[PK_COUNT] = {
    { "throne.glb", false, 0, 0.f }, { "rack.glb", true, 0, 0.f }, { "still.glb", false, 0, 0.f }, { "tomb.glb", true, 0, 0.f },
    { "hoard.glb", true, 0, 0.02f }, { "altar.glb", false, 0, 0.f }, { "cage.glb", false, 0, 0.f }, { "forge.glb", false, 0, 0.f },
    { "shrooms.glb", false, 0, 0.05f }, { "stalagmites.glb", false, 0, 0.06f }, { "statue.glb", false, 0, 0.f }, { "anvil.glb", false, 0, 0.f }, { "cart.glb", true, 0, 0.f } };
}

void Game::initProps() {
    for (int& m : propMesh) m = -1;
    if (g_assetDir.empty() || !info || info->props.empty()) return;
    for (int k = 0; k < PK_COUNT; ++k) {
        const std::string path = g_assetDir + "/props/" + kProps[k].file;
        { FILE* f = fopen(path.c_str(), "rb"); if (!f) continue; fclose(f); }
        SkinnedData sd;
        if (!loadSkinned(path, sd) || !sd.rigid) { fprintf(stderr, "[props] could not load %s\n", kProps[k].file); continue; }
        propMesh[k] = 1;
        propSkin[k] = r->addSkinned(sd); propLo[k] = sd.lo; propHi[k] = sd.hi;
        printf("[props] %s: %zu triangles, %.2f x %.2f x %.2f\n", kProps[k].file, sd.indices.size() / 3, sd.hi.x - sd.lo.x, sd.hi.y - sd.lo.y, sd.hi.z - sd.lo.z);
    }
}

void Game::drawProps() {
    if (!info) return;
    for (size_t i = 0; i + 1 < info->props.size(); i += 2) {
        const vec3 pos = info->props[i], e = info->props[i + 1];
        const int k = (int)e.x;
        if (k < 0 || k >= PK_COUNT || propMesh[k] < 0) continue;
        if (glm::distance(pos, camPos) > 60.f) continue;
        const PropDef& d = kProps[k];
        const vec3 lo = propLo[k], hi = propHi[k], ext = hi - lo;
        float turn = (float)d.turn * 1.5708f;
        float fitTo = ext.y;
        if (d.byLength) { fitTo = std::max(ext.x, ext.z); if (ext.z > ext.x) turn += 1.5708f; }        // its long side across the way it faces
        const float s = e.z / std::max(fitTo, 1e-3f);
        const vec3 at((lo.x + hi.x) * 0.5f, lo.y, (lo.z + hi.z) * 0.5f);
        const mat4 fit = rotY(turn) * glm::scale(mat4(1), vec3(s)) * glm::translate(mat4(1), -at);
        r->drawRigid(propSkin[k], glm::translate(mat4(1), pos - vec3(0, d.sink, 0)) * rotY(e.y) * fit);
    }
}
