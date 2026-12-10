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

struct PaintedLook {
    glm::vec3 sunDir = glm::normalize(glm::vec3(-0.55f, 0.42f, -0.72f));
    glm::vec3 sunColor{2.7f, 1.85f, 0.95f};
    glm::vec3 ambSky{0.26f, 0.25f, 0.38f};       // light from above, in shadow
    glm::vec3 ambGround{0.16f, 0.10f, 0.14f};    // light from below
    glm::vec3 haze{0.42f, 0.34f, 0.32f};         // air that the sun does not reach
    glm::vec3 scatter{0.85f, 0.58f, 0.30f};      // what sunlit air adds
    float hazeDensity = 0.016f;                  // per meter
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
