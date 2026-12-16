#pragma once
// Painted renderer (look test): the voxel world stays the game's source of truth; this turns the voxels
// around a point into smooth triangle meshes and draws them with brush-stroke materials, leaf and grass
// cards, a soft sun shadow map, haze and light shafts.
//
//   near ring   5 cm cells (2 voxels), surface nets with relaxed vertices, leaf / grass / litter cards
//   far ring    20 cm cells (one brick), tree crowns as painted blobs
//
// Underground it is lit from the game's baked light volume and the carried lights, like the ray tracer
// (docs/PAINTED.md).
#include <glad/gl.h>
#include <string>
#include <vector>
#include <glm/glm.hpp>

class VoxelWorld;
struct FrameParams;

// Filled every frame from the game's FrameParams: the painted renderer keeps the game's colours.
struct PaintedLook {
    glm::vec3 sunDir{0, 1, 0}, sunColor{1}, ambSky{0.3f}, ambGround{0.2f}, haze{0.5f}, scatter{0.3f}, skyTop{0.3f, 0.5f, 0.95f}, skyLow{0.5f, 0.6f, 0.7f};
    float hazeDensity = 0.007f;      // per meter
};

// CPU side of a falling body's painted mesh (vertex bytes as the land and card shaders take them).
struct PaintedBodyData {
    std::vector<uint8_t> verts, cards; std::vector<uint32_t> idx, cidx;
    bool empty() const { return idx.empty() && cidx.empty(); }
};

struct PaintedJobs;
struct VoxelModel; struct MeshData;
// A hero, creature or item model as one smooth, rounded surface (for VoxelModel's g_smoothMesher).
void paintedModelMesh(const VoxelModel& m, MeshData& md);      // worker threads and their queues (Painted.cpp)

class PaintedWorld {
public:
    PaintedLook look;
    float nearRadius = 48.f, farRadius = 150.f;
    ~PaintedWorld();
    bool init(const std::string& shaderDir);
    void build(VoxelWorld& world, glm::vec3 center);     // blocking: everything around the centre; later frames follow the camera
    // Brings the meshes up to date with where the camera is and what was edited. Meshing runs on worker
    // threads; this only hands out work and uploads what is finished (a few groups a frame).
    void update(glm::vec3 camPos, bool wait = false);
    // Sky, land and cards into the bound framebuffer (colour + depth).
    void drawWorld(const FrameParams& p, const glm::mat4& viewProj, GLuint fbo, int w, int h, GLuint vaoEmpty);
    // Light shafts, paint wobble, tone mapping: scene texture to the window.
    void post(const FrameParams& p, const glm::mat4& viewProj, GLuint colorTex, GLuint depthTex, int rw, int rh, int fbW, int fbH, GLuint vaoEmpty);
    // Falling bodies. meshBody runs on any thread; cells are world voxels, positions come out relative to pivot (meters).
    static void meshBody(const glm::ivec3* cells, const uint8_t* mats, size_t n, glm::vec3 pivot, PaintedBodyData& out);
    int addBody(const PaintedBodyData& d, bool figure = false);   // figure: a hero, creature or item (moves every frame)
    void freeBody(int id);
    void drawBody(int id, const glm::mat4& model, glm::vec4 tint = glm::vec4(0));
    double worstUpdateMs = 0;      // slowest update() since the caller last cleared it
    size_t builtTris = 0, builtCards = 0;
    double drawnTris = 0;
    int pendingJobs = 0, uploadsThisFrame = 0; size_t remeshed = 0;

private:
    // The land is cut into squares of 12.8 m (2 x 2 far chunks). Each is meshed whole, near (5 cm cells with
    // cards) or far (20 cm cells), and swapped when its replacement arrives, so nothing is ever missing.
    struct Group {
        GLuint vao = 0, vbo = 0, ibo = 0, cvao = 0, cvbo = 0, cibo = 0; GLsizei count = 0, ccount = 0;
        glm::vec3 mn{0}, mx{0};
        glm::ivec2 g{0};
        int level = -1;          // what is on the GPU: -1 nothing, 0 near, 1 far
        int asked = -1;          // level of the newest request
        uint32_t serial = 0;     // newest request; older results are dropped
    };
    struct Body { GLuint vao = 0, vbo = 0, ibo = 0, cvao = 0, cvbo = 0, cibo = 0; GLsizei count = 0, ccount = 0; glm::mat4 model{1}; long drawnFrame = -10; bool used = false, figure = false; };
    // figures drawn this frame and last: their shadows go into a small map of their own, redrawn every frame
    std::vector<std::pair<int, glm::mat4>> figNow, figPrev;
    GLuint figFbo = 0, figTex = 0; glm::mat4 figMat{1};
    void figureShadows(const FrameParams& p);
    std::vector<Body> bodies; long frame = 0;
    std::vector<Group> groups;
    PaintedJobs* jobs = nullptr;
    VoxelWorld* world = nullptr;
    void freeGroup(Group& g);
    GLuint progLand = 0, progCard = 0, progSky = 0, progDepth = 0, progCardDepth = 0, progShaft = 0, progPost = 0;
    GLuint brushTex = 0, atlasTex = 0;
    // Two sun shadow maps: one in use, one being redrawn a few groups per frame, then they swap.
    GLuint shadowFbo[2] = {0, 0}, shadowTex[2] = {0, 0}; int shadowSize = 4096, shadowFront = 0;
    bool shadowBuilding = false, shadowReady = false; size_t shadowNext = 0; std::vector<glm::ivec2> shadowList;
    glm::mat4 shadowBuildVP{1}, shadowBuildMat{1}; glm::vec3 shadowBuildSun{0}, shadowBuildCenter{0};
    void shadowStep(double triBudget);
    GLuint shaftFbo = 0, shaftTex = 0; int shaftW = 0, shaftH = 0;
    glm::mat4 shadowMat{1}; glm::vec3 shadowSun{0}; glm::vec3 center{0}, shadowCenter{0};
    bool shadowStale = true; double shadowTime = -1;
    glm::ivec2 lastG{1 << 30};
    void setLook(GLuint prog, const FrameParams& p, const glm::mat4& viewProj);
    // caves and air (phases 2 and 3): the baked light volume's size, ground mist, motes
    glm::ivec3 lightDim{1};
    glm::vec4 mist{0, 0.5f, 0, 0}; float mistGround = -1e9f;
    GLuint progMotes = 0, motesVao = 0; GLsizei motesCount = 0;
};
