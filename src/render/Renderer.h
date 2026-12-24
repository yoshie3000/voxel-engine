#pragma once
// OpenGL 4.1 renderer.
//   1. World pass: full-screen fragment shader, one primary ray per pixel through the brick grid.
//   2. Entity pass: rasterized voxel meshes and particle cubes, depth-tested against the traced depth.
//   3. Post: exposure, tone mapping, upscale/blit to the window.
//   4. HUD.
#include <glad/gl.h>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "render/VoxelModel.h"
#include "render/Painted.h"
#include "world/SunShadow.h"
#include "world/VoxelWorld.h"
#include "world/Lighting.h"

// soft: how far (meters, squared) the light carries before it thins out as the square of the distance; 1 is a spark's
// tight glow, a torch or lantern that must light a room uses more.
struct DynLight { glm::vec3 pos; float radius; glm::vec3 color; float soft = 1.f; };   // meters
struct ParticleInst { glm::vec4 posSize; glm::vec4 color; };

float cloudLevel(float cover);     // the level of the cloud noise at which cloud begins, for a share of sky covered

struct FrameParams {
    glm::mat4 view{1}, proj{1};
    glm::vec3 camPos{0};
    glm::vec3 sunDir{0, 1, 0};
    glm::vec3 sunColor{2.8f, 2.5f, 2.1f};
    glm::vec3 skyColor{0.30f, 0.50f, 0.95f};
    glm::vec3 horizonColor{0.50f, 0.60f, 0.70f};
    glm::vec3 fogColor{0.5f, 0.6f, 0.7f};
    float fogDensity = 0.004f;     // per meter
    // The eye is in one of the great caverns (WorldInfo::voids): its box, the thickness of its air per meter, how high
    // the mist over its water reaches and how much thicker that is, and the way (x, z) toward its cold end.
    bool vast = false; glm::vec3 vastA{0}, vastB{0}; float vastDensity = 0, vastMistTop = 0, vastMist = 0; glm::vec2 vastCold{1, 0};
    float viewDist = 640.f;        // meters: land further than this is lost in the haze and not traced
    float seaY = 0;                // meters: beyond the grid the sea goes on to the horizon at this height (0 = none)
    float exposure = 1.0f;
    float damage = 0.0f;
    float mood = 0.0f;           // 1 = the gothic colour grade in the post pass
    float time = 0;
    int aoMode = 1;                    // 0 off, 1 edge neighbours (4 lookups), 2 edges and corners (8 lookups)
    int shadowMode = 1;                // 0 off, 1 sun shadow map, 2 map with traced edges, 3 fully traced
    bool sunMapValid = false;          // the sun shadow map in use is complete and matches sunDir
    glm::ivec2 sunCenter{0}; float sunReach = 0;       // the shadow map's window: texel under the camera, usable radius in texels
    int sunWhich = 0;                  // which of the renderer's two shadow maps that is
    // While the light moves on to its next direction the picture dissolves from one map to the other: a share
    // `sunFade` of the pixels is already lit from sunDirB with the other map.
    float sunFade = 0; glm::vec3 sunDirB{0, 1, 0}; glm::ivec2 sunCenterB{0};
    glm::vec3 orbDir{0, 1, 0};         // where the sun's or the moon's disc stands in the sky (sunDir never sinks to the horizon)
    glm::vec3 orbColor{2.8f, 2.5f, 2.1f};
    glm::vec3 cloudColor{1.0f};        // clouds are tinted by the hour
    float stars = 0;                   // 0 by day, 1 in the dead of night
    // Weather (game/Weather.h). The defaults are the scattered clouds and the still air of the earlier versions.
    float cloudCover = 0.37f;          // share of the sky that is cloud
    glm::vec2 cloudDrift{0};           // how far the cloud layer has travelled (cloud uv)
    float cloudShade = 0;              // share of the sun a cloud takes from the land under it (0: no cloud shadows)
    float rain = 0, wet = 0;           // rain falling 0-1; how wet the land is 0-1
    float flash = 0, bolt = 0, boltShape = 0; glm::vec2 boltDir{1, 0};      // lightning
    glm::vec2 windDir{1, 0}; float windSway = 0, windPhase = 0, wind = 0;   // sway: voxels at the height of a gust (0: off)
    float swayFar = 14.f;              // meters from the camera within which the ray tracer moves grass and leaves
    glm::ivec3 lightMin{0}, lightMax{0}; float lightDeep = 0;   // cells of the light volume window that hold data; see Lighting.h
    // A fight seen from above: within `cut.w` meters of (cut.x, cut.z) nothing above the height cut.y is drawn,
    // so the camera looks through roofs, cave ceilings and tree tops (w = 0: off).
    glm::vec4 cut{0};
    // What the picture is about (the hero): the map of the figures' own shadows is laid around it. w = 0: not said,
    // the renderer takes a point a few meters ahead of the camera.
    glm::vec4 focus{0};
    int debugMode = 0;
    int variant = 0;
    std::vector<DynLight> lights;
    std::vector<glm::vec4> occluders;  // meters xyz, radius
    std::vector<glm::vec3> occluderTops;   // where an occluder is a capsule: its other end (use addCapsule). Missing entries: a sphere
    void addCapsule(glm::vec3 a, glm::vec3 b, float r) {
        while (occluderTops.size() < occluders.size()) occluderTops.push_back(glm::vec3(occluders[occluderTops.size()]));
        occluders.push_back(glm::vec4(a, r)); occluderTops.push_back(b);
    }
};

class Renderer {
public:
    bool init(int renderW, int renderH, const std::string& shaderDir);
    void resizeRender(int w, int h);
    // Temporal pass (shaders/taa.frag): the world is traced at renderW x renderH through pixel positions that shift
    // a fraction of a pixel each frame, and the picture is built at outW x outH from this frame and those before.
    // Off (or with the painted renderer): one ray per pixel of the traced size, stretched to the window, as before.
    bool taa = true;
    float taaBlend = 0.12f, sharpen = 0.25f;
    int taaQuality = 1;            // 1: the history is re-sampled with a sharp filter (five fetches); 0: one fetch, softer in motion. Set before init
    int outW = 0, outH = 0;
    void setOutputSize(int w, int h);
    void resetHistory() { historyValid = false; }
    void uploadWorld(const VoxelWorld& world);
    void syncWorldEdits(VoxelWorld& world);
    // Writes n bytes at dst into the buffer upBuf. (Gathering them into a staging buffer copied on the GPU was
    // tried and measured on the M4: 4% slower than writing straight in.)
    GLuint upBuf = 0;
    void put(size_t dst, size_t n, const void* data);
    void uploadLightVolume(const LightVolume& lv);
    void updateLightBox(const LightVolume& lv, glm::ivec3 cell0, glm::ivec3 size);
    size_t maxBricks() const;          // how many bricks the brick buffers can address on this GPU
    // Two sun shadow maps live on the GPU: the one in use, and the one being baked for where the sun (or the moon)
    // will stand next. `which` is 0 or 1; FrameParams says which one the frame is lit by.
    void setSunMap(int which, const SunShadowMap& m);              // its direction and axes; makes the texture on first use
    // A rectangle of texels (x0, y0, x1, y1 exclusive, unwrapped) of a toroidal map; `data` holds its rows one after another.
    void updateSunMap(int which, glm::ivec4 rect, const float* data);
    int addMesh(const MeshData& md);
    int addPaintedBody(const PaintedBodyData& d);   // painted renderer only: a falling body drawn as painted mesh and cards
    int meshCount() const { return (int)meshes.size(); }
    void setLod(int mesh, int coarse) { if (mesh >= 0 && mesh < (int)meshes.size()) meshes[mesh].lod = coarse; }
    void warmMesh(int mesh);       // draws it as a point: makes the driver ready its buffers before the first real draw
    int lightShadows = 2;              // how many of the frame's first lights (the carried light, a campfire) cast shadows; 0: none
    float shafts = 0.f;                // sunlit air against shaded air (0: off, the default: it costs the Mac 0.5 ms; needs taa)
    bool figureShading = true;         // heroes and creatures: metal that mirrors and glints, wrapped light on skin and cloth, a rim of sky light
    bool bounceLight = true;           // sunlight thrown back by the land, in its colour (off: the even tint of before)
    // Figures throw the shadow of their own shape, on the land, on each other and on themselves: each frame they are
    // drawn once more, from the sun, into a depth map laid `figureMapReach` meters around FrameParams::focus. Figures
    // beyond it keep the capsule shadows below. (Not with the painted renderer.)
    bool figureMap = true;
    float figureMapReach = 14.f;
    bool figureContact = true;         // the land under and beside a figure is darker, also out of the sun (capsules shut out part of the sky)
    int figureShadows = 8;             // how many figures at most throw a shadow (in the order the game lists them, the hero first; each costs every lit pixel a little)
    float bloom = 0.6f;                // glow around what is brighter than white (0: off)
    bool softSun = true;               // sun shadows from the map get edges that widen with the distance from what casts them
    int rainDrops = 9000;              // streaks in the heaviest rain
    int swayClasses = 3;               // foliage the wind moves in the ray tracer: bit 0 grass, bit 1 leaves; 0 leaves the code out of the shader
    bool skipWorldUploads = false;     // the painted renderer does not trace: the voxel buffers stay off the GPU
    PaintedWorld* painted = nullptr;   // set: the land is drawn as painted meshes instead of traced (see Painted.h)
    bool drawCoarse = false;       // draw meshes that have a coarse version with it (set per creature, by distance)

    void beginFrame(const FrameParams& p);                         // world pass
    void freeMesh(int mesh);
    // Characters as skinned textured meshes (SkinnedModel.h). `bones`: model space to world, SJ_COUNT of them.
    int addSkinned(const struct SkinnedData& d);
    const glm::vec3* skinJoints(int skin) const { return skins[skin].joint; }
    const glm::vec3* skinPalms(int skin) const { return skins[skin].palm; }
    void drawSkinned(int skin, const glm::mat4* bones, glm::vec4 tint = glm::vec4(0));
    void freeSkinned(int skin);             // lets a model go; its number is given out again by addSkinned
    int skinsHeld() const { return (int)skins.size() - (int)skinFree.size(); }
    // A thing held or carried (a weapon, a shield) as its own textured model: from now on `mesh` is drawn as the rigid
    // model `skin`, set into the voxel mesh's frame by `fit`, wherever and by whomever that mesh is drawn.
    void setMeshModel(int mesh, int skin, const glm::mat4& fit);
    void drawRigid(int skin, const glm::mat4& model, glm::vec4 tint = glm::vec4(0));
    void drawMeshDepth(int mesh, const glm::mat4& model);   // depth only; follow with drawMesh
    void drawMesh(int mesh, const glm::mat4& model, glm::vec4 tint = glm::vec4(0));
    // The next drawMesh bends its mesh forward by `angle` at `jointY` meters (negative: below the pivot), like a knee
    // or an elbow. Returns the transform of the part below the joint, for what hangs from it.
    glm::mat4 bendNext(float jointY, float angle);
    // The next drawMesh pushes what hangs below `y` out to front and back by `push` metres per metre below it (cloth over striding legs).
    void flareNext(float y, float push) { if (bendLimbs && !painted) nextFlare = glm::vec2(y, push); }
    bool bendLimbs = true;
    bool shapes = true;                // grass and leaves near the camera are drawn as blades and plates, not whole cubes
    float shapeRange = 5.f;            // meters
    int farDetail = 3;                 // sketches of far land: bit 0 coarse cells in 40 cm cells, bit 1 bricks in 5 cm cells
    bool reflections = true;           // water mirrors the land, trees and walls beside it
    bool shine = true;                 // the land: rain-wet ground and worked metal mirror the sky and glint
    bool undersides = true;            // faces turned down take the ground's light, not the sky's
    bool dayWindows = true;            // lit windows are dark glass by day and glow at dusk and night
    bool softShade = true;             // screen pass: soft shading where large shapes meet (land and figures alike)
    bool mirrors = true;               // screen pass: wet streets, water and panes mirror lamps, windows, walls and figures
    bool surfaceSheen = false;         // dry land: worn stone, slate, leaves throw back sun, sky and lamps at a slant, each by its own smoothness
    void drawParticles(const std::vector<ParticleInst>& parts);
    // The streak of a blade: triangles, each corner with its strength. After everything solid.
    struct TrailVert { glm::vec3 pos; float alpha; };
    void drawTrail(const std::vector<TrailVert>& v, glm::vec3 color);
    float meshTop(int mesh) const { return mesh >= 0 && mesh < (int)meshes.size() ? meshes[mesh].top : 0.f; }      // meters from a mesh's pivot to its highest point
    glm::mat4 place{1}; bool placed = false;       // set: moves every figure and mesh drawn until it is taken back
    bool watching = false; std::vector<std::pair<int, glm::mat4>> watched;     // on: nothing is drawn, the places of the meshes are noted instead
    void drawRain();               // the frame's rain, after everything solid (see shaders/rain.vert)
    void endFrame(int fbW, int fbH);                               // post + start HUD

    void hudRect(float x, float y, float w, float h, glm::vec4 color);
    void hudText(float x, float y, float scale, const std::string& s, glm::vec4 color, bool shadow = true);
    void hudTri(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec4 color);
    // Pictures on the HUD (the maps): a texture made from w x h RGBA pixels (id -1: a new one; otherwise that one is
    // filled again), and a rectangle showing it or a part of it, drawn in order with the rectangles and text around it.
    int hudTexture(int id, int w, int h, const uint8_t* rgba, bool smooth = true);
    void hudImage(int tex, float x, float y, float w, float h, glm::vec2 uv0 = glm::vec2(0), glm::vec2 uv1 = glm::vec2(1), glm::vec4 tint = glm::vec4(1));
    static float textWidth(const std::string& s, float scale) { return (float)s.size() * 6.f * scale; }
    void flushHud(int fbW, int fbH);

    bool screenshot(const std::string& path, int fbW, int fbH);
    double lastUploadMs = 0; mutable double statUploadMs = 0, statUploadWorst = 0; mutable int statUploadFrames = 0, statUploadN = 0;   // CPU time in syncWorldEdits
    double lastTraceMs = 0, lastRestMs = 0, lastGameMs = 0, lastDrawMs = 0, lastTris = 0, frameTris = 0;   // most recent frame
    mutable double statGameMs = 0, statDrawMs = 0, statGameWorst = 0, statDrawWorst = 0; mutable int statCpuFrames = 0;   // CPU: game update, creature drawing
    mutable double statTraceMs = 0, statRestMs = 0, statTris = 0; mutable int statFrames = 0;   // sums since the caller last cleared them
    double gpuMs = 0;              // GPU time of the last measured frame
    int renderW = 0, renderH = 0;
    size_t gpuWorldBytes = 0;
    std::string gpuName;

private:
    // Everything drawn after beginFrame is kept in a list and drawn by endFrame: the land is traced there, after the
    // figures' shadow map, which needs to know every figure of the frame first.
    struct DrawCmd { int kind; int id; glm::mat4 model; glm::vec4 tint; glm::vec2 bend, flare; bool coarse; size_t first, count; };
    std::vector<DrawCmd> cmds; std::vector<glm::mat4> cmdBones; std::vector<ParticleInst> cmdParts; std::vector<TrailVert> cmdTrail;
    bool replaying = false;
    void drawScene();                  // the shadow map of the figures, the world pass, then the list
    bool drawFigureMap();
    GLuint figFbo = 0, figTex = 0, progSkinDepth = 0; int figSize = 2048;
    glm::mat4 figMat{1};               // voxels to the map's uv and depth
    bool figOn = false;
    GLuint compile(const std::string& vs, const std::string& fs, bool withCommon, bool noWorld = false);
    void setCommonUniforms(GLuint prog, const FrameParams& p);
    void bindWorldTextures();
    void createBrickBuffers(const VoxelWorld& world, size_t brickCapacity);
    std::string shaderDir;
    GLuint progTrace = 0, progEntity = 0, progParticle = 0, progPost = 0, progHud = 0;
    GLuint progDepth = 0, progRain = 0, progTrail = 0, trailVao = 0, trailVbo = 0, cloudTex = 0;
    GLuint fbo = 0, colorTex = 0, depthTex = 0;
    GLuint vaoEmpty = 0;
    GLuint coarseBuf = 0, coarseTex = 0, pageBuf = 0, pageTex = 0;
    GLuint brickBuf[4] = {0, 0, 0, 0}, brickTex[4] = {0, 0, 0, 0};
    GLuint sunTex[2] = {0, 0}; glm::vec3 sunU[2], sunV[2]; glm::vec4 sunParams[2]; int sunSize = 0;
    glm::ivec3 lightDim{1};
    GLuint surfTex = 0; bool surfOn = false; float surfGain[9] = {1, 1, 1, 1, 1, 1, 1, 1, 1};
    GLuint bounceTex = 0, lightTex = 0, matTex = 0, maskBuf = 0, maskTex = 0;
    GLuint fineBuf = 0, fineTex = 0;
    uint32_t skColsX = 0, skCols = 0, skTable = 0;   // sketches of far land (world/Sketch.h): in maskBuf, behind the masks
    uint32_t fineStart = 0, fineCount = 0;
    bool oneBrickBuffer = false;
    int brickShift = 20;
    size_t bricksPerBuf = 0, pageCapacity = 0, brickCapacity = 0;
    glm::ivec3 coarseDim{0}; glm::vec3 worldDim{0};
    struct Mesh { GLuint vao, vbo, ibo; GLsizei count; float voxelsPerMeter; int lod; int paintedBody = -1; float top = 0; };
    std::vector<Mesh> meshes;
    struct Skin { GLuint vao = 0, vbo = 0, ibo = 0, tex = 0, mr = 0; GLsizei count = 0; glm::vec3 joint[15]; glm::vec3 palm[2]; };
    std::vector<Skin> skins; std::vector<int> skinFree;
    struct Held { int skin = -1; glm::mat4 fit; };
    std::vector<Held> heldModels;            // by mesh id
    std::vector<std::vector<glm::mat4>> skinPrev, skinCur;   // bones of each drawing of each skin, last frame and this
    GLuint progSkinned = 0;
    std::vector<int> freeMeshes;
    GLuint cubeVao = 0, cubeVbo = 0, instVbo = 0;
    GLuint hudVao = 0, hudVbo = 0;
    std::vector<float> hudVerts;
    GLuint progHudTex = 0;
    std::vector<GLuint> hudTex;
    struct HudImg { size_t at; int tex; glm::vec4 rect, uv, tint; };
    std::vector<HudImg> hudImgs;        // pictures, each drawn after the first `at` floats of hudVerts
    GLuint queries[4] = {0, 0, 0, 0}, queries2[4] = {0, 0, 0, 0};   // world pass, then everything rasterized
    int queryFrame = 0;
    FrameParams cur;
    glm::mat4 viewProj{1};
    // temporal pass
    enum { kBloomLevels = 3 };
    GLuint progBloom = 0, bloomFbo[kBloomLevels] = {}, bloomTex[kBloomLevels] = {}; int bloomW[kBloomLevels] = {}, bloomH[kBloomLevels] = {};
    GLuint progScreen = 0, screenFbo = 0, screenTex = 0; glm::mat4 screenInv{1.f}, screenRel{1.f};
    GLuint progTaa = 0, velTex = 0, histFbo[2] = {0, 0}, histTex[2] = {0, 0};
    int histCur = 0, taaFrame = 0;
    bool historyValid = false, taaActive = false, taaSharp = false;
    float camTravel = 0;
    glm::vec2 jitter{0}; glm::mat4 jitterShift{1};
    glm::mat4 viewProjNJ{1}, prevViewProj{1};      // this frame and the last, without the shift
    glm::vec3 prevCam{0};
    glm::dmat4 prevProjRot{1}, nextProjRot{1}; glm::dvec3 prevCamD{0};     // the last frame's projection and rotation, and where its camera stood
    // where each mesh was drawn last frame, by mesh and by how many times it had been drawn in the frame
    std::vector<std::vector<glm::mat4>> prevModels, curModels;
    glm::mat4 prevModelFor(int mesh, const glm::mat4& model);
    std::vector<std::vector<glm::vec2>> prevBends, curBends;   // angle, flare
    glm::vec2 nextFlare = glm::vec2(0);     // height and push for the next drawMesh only
    glm::vec2 nextBend = glm::vec2(0);      // joint height and angle for the next drawMesh only
};
