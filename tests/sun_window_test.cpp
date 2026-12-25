// The sun shadow map's window (src/world/SunShadow.h): how far from the camera it may be used while it fills.
#include "world/SunShadow.h"
#include <cstdio>
#include <cstdlib>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    const int T = SunShadowMap::TILE;
    for (glm::ivec2 centre : { glm::ivec2(0, 0), glm::ivec2(5000, -731), glm::ivec2(-40001, 255) }) {
        VoxelWorld w;
        SunShadowMap m;
        m.init(w, glm::vec3(0.4f, 0.8f, 0.3f));
        m.center = centre;
        CHECK(m.usable() == 0);
        // the tiles come in nearest first: the usable part never shrinks and never holds a missing tile
        std::vector<glm::ivec2> list;
        m.wanted(list);
        int before = 0;
        while (!list.empty()) {
            m.markBaked(list.back()); list.pop_back();
            const int r = m.usable();
            CHECK(r >= before && r <= m.reach());
            before = r;
            if (list.size() % 97) continue;
            for (glm::ivec2 t : list) {
                const bool apart = t.x * T > centre.x + r || (t.x + 1) * T < centre.x - r || t.y * T > centre.y + r || (t.y + 1) * T < centre.y - r;
                CHECK(apart || r == 0);
            }
        }
        CHECK(m.usable() == m.reach());
        // out of date still serves; a tile that belongs elsewhere does not
        const glm::ivec2 mid = centre >> 8;
        m.slotState[m.slot(mid)] = 2;
        CHECK(m.usable() == m.reach());
        m.slotTile[m.slot(mid)] = mid + glm::ivec2(m.tiles(), 0);
        CHECK(m.usable() == 0);
        // once the whole window has been in, the shader keeps its full reach
        m.complete = true;
        CHECK(m.usable() == m.reach());
    }
    printf(failures ? "%d checks failed\n" : "sun window: all checks pass\n", failures);
    return failures ? 1 : 0;
}
