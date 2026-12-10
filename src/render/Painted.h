#pragma once
// Painted renderer (look test): the voxel world stays the game's source of truth; this turns the voxels
// around a point into smooth triangle meshes and draws them with brush-stroke materials, leaf and grass
// cards, a soft sun shadow map, haze and light shafts.
//
//   near ring   5 cm cells (2 voxels), surface nets with relaxed vertices, leaf / grass / litter cards
//   far ring    20 cm cells (one brick), tree crowns as painted blobs
//
// What it does not do yet: follow the camera (the meshes are built once around the start), follow edits
// (felled trees, fire), light caves from the light volume, or restyle creatures.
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

class PaintedWorld {
public:
    PaintedLook look;
    float nearRadius = 48.f, farRadius = 150.f;
    bool init(const std::string& shaderDir);
    void build(const VoxelWorld& world, glm::vec3 center);     // blocking, uses all cores
    // Sky, land and cards into the bound framebuffer (colour + depth).
    void drawWorld(const FrameParams& p, const glm::mat4& viewProj, GLuint fbo, int w, int h, GLuint vaoEmpty);
    // Light shafts, paint wobble, tone mapping: scene texture to the window.
    void post(const FrameParams& p, const glm::mat4& viewProj, GLuint colorTex, GLuint depthTex, int rw, int rh, int fbW, int fbH, GLuint vaoEmpty);
    size_t builtTris = 0, builtCards = 0;
    double drawnTris = 0;

private:
    struct Group { GLuint vao = 0, vbo = 0, ibo = 0, cvao = 0, cvbo = 0, cibo = 0; GLsizei count = 0, ccount = 0; glm::vec3 mn{0}, mx{0}; bool nearRing = false; };
    std::vector<Group> groups;
    GLuint progLand = 0, progCard = 0, progSky = 0, progDepth = 0, progCardDepth = 0, progShaft = 0, progPost = 0;
    GLuint brushTex = 0, atlasTex = 0;
    GLuint shadowFbo = 0, shadowTex = 0; int shadowSize = 4096;
    GLuint shaftFbo = 0, shaftTex = 0; int shaftW = 0, shaftH = 0;
    glm::mat4 shadowMat{1}; glm::vec3 shadowSun{0}; glm::vec3 center{0};
    void renderShadow();
    void setLook(GLuint prog, const FrameParams& p, const glm::mat4& viewProj);
};
