#pragma once
// Destructible world: cutting voxels, finding pieces that lost their support, and simulating them
// as rigid bodies until they come to rest and are written back into the voxel grid.
//
//  * Cutting removes voxels by material class (a blade cuts plants, wood and soil, never stone).
//  * After a cut a background job floods the touched objects. Wood that no longer reaches the
//    ground becomes a body together with the leaves it carries. A trunk that is only partly cut
//    is checked for bending: the weight above the thinnest layer, times its lever arm over what is
//    left of that layer, against the strength of the remaining wood. When it fails the tree hinges
//    over the edge of the remaining wood, so it falls toward the notch.
//  * Bodies use an inertia tensor computed from their voxels and collide with the world through
//    sample points on their wooden surface (leaves do not hold weight).
#include <cstdint>
#include <future>
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include "render/Renderer.h"
#include "render/VoxelModel.h"
#include "world/Materials.h"
#include "world/VoxelWorld.h"

enum CutClass : uint8_t { CC_AIR = 0, CC_STONE, CC_SOIL, CC_PLANT, CC_LEAF, CC_WOOD };
CutClass cutClass(uint8_t mat);
enum CutMask : int { CUT_PLANT = 1, CUT_LEAF = 2, CUT_WOOD = 4, CUT_SOIL = 8, CUT_STONE = 16, CUT_BLADE = 15, CUT_ALL = 31 };

using BodyVoxel = ModelCell;

struct RigidBody {
    int mesh = -1;
    std::vector<BodyVoxel> vox;          // local grid cells
    glm::vec3 com{0};                    // local grid coordinates (voxels)
    float mass = 1, radius = 1;          // voxel-weights, meters
    glm::mat3 invInertia{1};             // body frame
    std::vector<glm::vec3> samples;      // contact points, body frame, meters from the centre of mass
    glm::vec3 pos{0}, vel{0}, angVel{0}; // centre of mass
    glm::quat rot{1, 0, 0, 0};
    bool hinge = false;                  // still attached along one edge of the stump
    glm::vec3 pivot{0}, axis{1, 0, 0}, pos0{0};
    float theta = 0, omega = 0, hingeInertia = 1;
    float age = 0, restT = 0, impactCooldown = 0;
    float checkT = 0; glm::vec3 checkPos{0}; glm::quat checkRot{1, 0, 0, 0};
    bool stamping = false; size_t stampCursor = 0;
    bool wood = false;
};

struct DebrisChip { glm::vec3 pos; uint8_t mat; };
struct BodyImpact { glm::vec3 pos; float speed; int body; };

class Destruction {
public:
    void init(VoxelWorld* world, Renderer* renderer) { w = world; r = renderer; }
    // Remove voxels of the classes in mask inside a sphere (meters / voxels). Returns the number removed.
    int cut(glm::vec3 center, float radiusVox, int mask, bool chop = false);
    // Blade stroke along a ray: mows plants on the way, chips wood or soil where it lands.
    // Returns the class of what finally stopped the blade (CC_AIR if nothing).
    CutClass slash(glm::vec3 origin, glm::vec3 dir, float range, float woodRadius);
    // Check everything around a sphere that was removed by other means (explosions).
    void checkAround(glm::vec3 center, float radiusVox);
    void update(float dt, bool worldWritable);
    void draw();
    bool busy() const { return job.valid(); }
    bool bodyNear(int body, glm::vec3 p, float radius) const;

    std::vector<RigidBody> bodies;
    // Outputs for the game layer, cleared by the caller.
    std::vector<DebrisChip> chips;
    std::vector<BodyImpact> impacts;
    std::vector<glm::vec4> changed;      // spheres (voxels) whose sun shadows need a refresh
    int felled = 0;

private:
    struct Build {
        std::vector<glm::ivec3> cells; std::vector<uint8_t> mats;
        std::vector<glm::ivec3> splinters;
        bool hinge = false; glm::vec3 pivot{0}, fallDir{1, 0, 0}, push{0};
        RigidBody body; MeshData mesh; glm::ivec3 origin{0};
        PaintedBodyData paint;      // painted renderer: the body as smooth mesh and cards, in place of the cube mesh
        bool debrisOnly = false;
    };
    struct JobResult { std::vector<Build> builds; float ms = 0; };
    float lastJobMs = 0;
    JobResult analyse(std::vector<glm::ivec3> seeds, std::vector<glm::ivec3> chops) const;
    void finishBuild(Build& b) const;
    void applyBuild(Build& b);
    void simulate(RigidBody& b, float dt, int index);
    bool stamp(RigidBody& b, int budget);

    VoxelWorld* w = nullptr;
    Renderer* r = nullptr;
    std::vector<glm::ivec3> seeds, chops;
    std::future<JobResult> job;
    std::vector<Build> ready;
};
