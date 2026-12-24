#include <cstdlib>
#include "render/Renderer.h"
#include "world/Materials.h"
#include "render/SkinnedModel.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <glm/gtc/type_ptr.hpp>
#include <GLFW/glfw3.h>
#define STBI_NO_STDIO
#include "stb_image.h"

using namespace glm;

// VX_UPLOADS=1 prints, once a second, how often and how much world data was sent to the GPU.
static void noteUpload(const char* what, size_t bytes) {
    static const bool on = getenv("VX_UPLOADS") != nullptr;
    if (!on) return;
    struct Acc { const char* n; size_t calls, bytes; };
    static Acc acc[8] = {}; static double last = 0;
    for (Acc& a : acc) { if (!a.n) a.n = what; if (a.n == what || !strcmp(a.n, what)) { a.calls++; a.bytes += bytes; break; } }
    double now = glfwGetTime();
    if (now - last >= 1.0) {
        printf("[uploads]");
        for (Acc& a : acc) if (a.n) { printf(" %s %zu calls %.2f MB;", a.n, a.calls, a.bytes / 1048576.0); a.calls = a.bytes = 0; }
        printf("\n"); fflush(stdout); last = now;
    }
}

// VX_UPLOADS: time, calls and bytes per kind of buffer within one syncWorldEdits, printed for the slow ones
static struct PutStat { double ms; size_t calls, bytes; } gPut[5];
static const bool gPutTrace = getenv("VX_UPLOADS") != nullptr;

static std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { fprintf(stderr, "cannot open %s\n", path.c_str()); return ""; }
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}

static GLuint compileStage(GLenum type, const std::string& src, const char* name) {
    GLuint s = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[8192];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        fprintf(stderr, "shader compile error in %s:\n%s\n", name, log);
    }
    return s;
}

GLuint Renderer::compile(const std::string& vsName, const std::string& fsName, bool withCommon, bool noWorld) {
    const std::string header = std::string("#version 410 core\n") + (oneBrickBuffer ? "#define ONE_BRICK_BUFFER\n" : "") + (noWorld ? "#define NO_WORLD\n" : "") + (getenv("VX_NOFINE") ? "#define NO_FINE\n" : "") + (swayClasses ? "" : "#define NO_SWAY\n") + (taaSharp ? "#define HIST_SHARP\n" : "");
    std::string common = withCommon ? readFile(shaderDir + "/common.glsl") : "";
    std::string vs = header + readFile(shaderDir + "/" + vsName);
    std::string fs = header + common + "\n#line 1\n" + readFile(shaderDir + "/" + fsName);
    GLuint v = compileStage(GL_VERTEX_SHADER, vs, vsName.c_str());
    GLuint f = compileStage(GL_FRAGMENT_SHADER, fs, fsName.c_str());
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[8192];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        fprintf(stderr, "program link error (%s + %s):\n%s\n", vsName.c_str(), fsName.c_str(), log);
        return 0;
    }
    glDeleteShader(v); glDeleteShader(f);
    return p;
}

static GLint U(GLuint p, const char* n) { return glGetUniformLocation(p, n); }

float cloudLevel(float cover) { return 0.86f - 1.02f * cover; }

bool Renderer::init(int w, int h, const std::string& dir) {
    shaderDir = dir;
    gpuName = (const char*)glGetString(GL_RENDERER);
    // With four words per texel one buffer holds maxTexels / 32 bricks. Where that is four million or more
    // (every desktop GPU), the shaders are built for a single brick buffer.
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    oneBrickBuffer = (size_t)maxTexels / 32 >= ((size_t)1 << 22);
    progTrace = compile("fullscreen.vert", "trace.frag", true);
    // rasterized things only shade: built without the world buffers, which make every draw call expensive on macOS
    progEntity = compile("entity.vert", "entity.frag", true, true);
    progDepth = compile("entity.vert", "depth.frag", false);
    progSkinned = compile("skinned.vert", "skinned.frag", true, true);
    progSkinDepth = compile("skinned.vert", "depth.frag", false);
    {   // the figures' own shadow map: depth only, compared and blended between texels by the sampler
        glGenTextures(1, &figTex); glBindTexture(GL_TEXTURE_2D, figTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, figSize, figSize, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &figFbo); glBindFramebuffer(GL_FRAMEBUFFER, figFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, figTex, 0);
        glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "the figures' shadow map could not be made; they keep their capsule shadows\n"); glDeleteFramebuffers(1, &figFbo); figFbo = 0; }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    progParticle = compile("particle.vert", "particle.frag", true, true);
    progPost = compile("fullscreen.vert", "post.frag", false);
    taaSharp = taaQuality != 0;
    progTaa = compile("fullscreen.vert", "taa.frag", false);
    progScreen = compile("fullscreen.vert", "screen.frag", false);
    progBloom = compile("fullscreen.vert", "bloom.frag", false);
    progRain = compile("rain.vert", "rain.frag", false);
    progTrail = compile("trail.vert", "trail.frag", false);
    glGenVertexArrays(1, &trailVao); glBindVertexArray(trailVao);
    glGenBuffers(1, &trailVbo); glBindBuffer(GL_ARRAY_BUFFER, trailVbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(TrailVert), (void*)0);
    glBindVertexArray(0);
    {   // The cloud layer: four octaves of value noise that tile, stretched to the full range. The sky and the
        // cloud shadows on the land read the same texture, so a shadow belongs to a cloud that can be seen.
        const int N = 256;
        std::vector<float> f((size_t)N * N, 0.f);
        auto lat = [](int x, int y, int period, uint32_t salt) {
            uint32_t h = (uint32_t)((x % period + period) % period) * 0x8da6b343u ^ (uint32_t)((y % period + period) % period) * 0xd8163841u ^ salt * 0xcb1ab31fu;
            h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
            return (float)(h & 0xFFFFu) / 65535.f;
        };
        const int per[4] = { 8, 16, 32, 64 }; const float wgt[4] = { 0.52f, 0.27f, 0.14f, 0.07f };
        float lo = 1e9f, hi = -1e9f;
        for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
            float v = 0;
            for (int o = 0; o < 4; ++o) {
                float fx = (float)x * per[o] / N, fy = (float)y * per[o] / N;
                int ix = (int)fx, iy = (int)fy;
                float tx = fx - ix, ty = fy - iy;
                tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
                float a = lat(ix, iy, per[o], o), b = lat(ix + 1, iy, per[o], o), c = lat(ix, iy + 1, per[o], o), d = lat(ix + 1, iy + 1, per[o], o);
                v += wgt[o] * ((a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty);
            }
            f[(size_t)y * N + x] = v; lo = std::min(lo, v); hi = std::max(hi, v);
        }
        std::vector<uint8_t> px((size_t)N * N);
        for (size_t i = 0; i < px.size(); ++i) px[i] = (uint8_t)(255.f * (f[i] - lo) / (hi - lo) + 0.5f);
        glGenTextures(1, &cloudTex);
        glBindTexture(GL_TEXTURE_2D, cloudTex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, N, N, 0, GL_RED, GL_UNSIGNED_BYTE, px.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    progHud = compile("hud.vert", "hud.frag", false);
    progHudTex = compile("hud_tex.vert", "hud_tex.frag", false);
    if (!progTrace || !progEntity || !progParticle || !progPost || !progHud) return false;

    glGenVertexArrays(1, &vaoEmpty);
    glGenFramebuffers(1, &fbo);
    resizeRender(w, h);

    // material table: row 0 albedo + variation, row 1 emissive + flags
    std::vector<float> mt(256 * 2 * 4);
    const auto& mats = materials();
    for (int i = 0; i < 256; ++i) {
        mt[i * 4 + 0] = mats[i].albedo.r; mt[i * 4 + 1] = mats[i].albedo.g; mt[i * 4 + 2] = mats[i].albedo.b; mt[i * 4 + 3] = mats[i].variation;
        int j = 256 + i;
        mt[j * 4 + 0] = mats[i].emissive.r; mt[j * 4 + 1] = mats[i].emissive.g; mt[j * 4 + 2] = mats[i].emissive.b; mt[j * 4 + 3] = (float)mats[i].flags + glm::clamp(mats[i].gloss, 0.f, 0.98f) * 0.5f;     // the whole part: flags; twice the rest: gloss
    }
    glGenTextures(1, &matTex);
    glBindTexture(GL_TEXTURE_2D, matTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 256, 2, 0, GL_RGBA, GL_FLOAT, mt.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    // Pictures of stonework for dungeon walls, floors and vaults (assets/textures/dungeon_*.jpg, made with 3D AI
    // Studio). Any missing, or VX_SURF=0: the masonry keeps its plain colours.
    {
        // Three sets of three (wall, floor, what is overhead): dungeon masonry, dwarven masonry, the natural rock of caves.
        static const char* names[9] = {"dungeon_wall.jpg", "dungeon_floor.jpg", "dungeon_ceiling.jpg", "dwarf_wall.jpg", "dwarf_floor.jpg", "dwarf_wall.jpg", "cave_wall.jpg", "cave_floor.jpg", "cave_wall.jpg"};
        static const int plain[9] = {Mat::DungeonStone, Mat::DungeonFloor, Mat::DungeonStone, Mat::DwarfStone, Mat::DwarfStone, Mat::DwarfStone, Mat::CaveRock, Mat::CaveRock, Mat::CaveRock};
        const int S = 1024, NL = 9;
        std::vector<unsigned char> px((size_t)S * S * 3 * NL);
        bool ok = !(getenv("VX_SURF") && atoi(getenv("VX_SURF")) == 0);
        for (int l = 0; l < NL && ok; ++l) {
            int w = 0, h = 0, c = 0;
            std::ifstream f((g_assetDir.empty() ? shaderDir + "/../assets" : g_assetDir) + "/textures/" + names[l], std::ios::binary);
            std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            unsigned char* d = bytes.empty() ? nullptr : stbi_load_from_memory((const unsigned char*)bytes.data(), (int)bytes.size(), &w, &h, &c, 3);
            if (!d || w != S || h != S) ok = false;
            else {
                memcpy(&px[(size_t)l * S * S * 3], d, (size_t)S * S * 3);
                double sum = 0;
                for (size_t i = 0; i < (size_t)S * S * 3; ++i) { double v = d[i] / 255.0; sum += v * v; }
                glm::vec3 a = mats[(int)plain[l]].albedo;
                surfGain[l] = (float)((a.r + a.g + a.b) / 3.0 / std::max(sum / ((double)S * S * 3), 1e-4));
            }
            if (d) stbi_image_free(d);
        }
        glGenTextures(1, &surfTex);
        glBindTexture(GL_TEXTURE_2D_ARRAY, surfTex);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGB8, ok ? S : 1, ok ? S : 1, NL, 0, GL_RGB, GL_UNSIGNED_BYTE, ok ? px.data() : nullptr);
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
        surfOn = ok;
        if (ok) printf("[surfaces] stonework pictures on dungeon masonry, dwarven masonry and cave rock\n");
    }

    // unit cube for particles
    static const float cube[] = {
        // pos, normal
        0.5f,-0.5f,-0.5f, 1,0,0,  0.5f,0.5f,-0.5f, 1,0,0,  0.5f,0.5f,0.5f, 1,0,0,  0.5f,-0.5f,-0.5f, 1,0,0,  0.5f,0.5f,0.5f, 1,0,0,  0.5f,-0.5f,0.5f, 1,0,0,
        -0.5f,-0.5f,-0.5f, -1,0,0, -0.5f,0.5f,0.5f, -1,0,0, -0.5f,0.5f,-0.5f, -1,0,0, -0.5f,-0.5f,-0.5f, -1,0,0, -0.5f,-0.5f,0.5f, -1,0,0, -0.5f,0.5f,0.5f, -1,0,0,
        -0.5f,0.5f,-0.5f, 0,1,0,  -0.5f,0.5f,0.5f, 0,1,0,  0.5f,0.5f,0.5f, 0,1,0,  -0.5f,0.5f,-0.5f, 0,1,0,  0.5f,0.5f,0.5f, 0,1,0,  0.5f,0.5f,-0.5f, 0,1,0,
        -0.5f,-0.5f,-0.5f, 0,-1,0, 0.5f,-0.5f,0.5f, 0,-1,0, -0.5f,-0.5f,0.5f, 0,-1,0, -0.5f,-0.5f,-0.5f, 0,-1,0, 0.5f,-0.5f,-0.5f, 0,-1,0, 0.5f,-0.5f,0.5f, 0,-1,0,
        -0.5f,-0.5f,0.5f, 0,0,1,  0.5f,-0.5f,0.5f, 0,0,1,  0.5f,0.5f,0.5f, 0,0,1,  -0.5f,-0.5f,0.5f, 0,0,1,  0.5f,0.5f,0.5f, 0,0,1,  -0.5f,0.5f,0.5f, 0,0,1,
        -0.5f,-0.5f,-0.5f, 0,0,-1, 0.5f,0.5f,-0.5f, 0,0,-1, 0.5f,-0.5f,-0.5f, 0,0,-1, -0.5f,-0.5f,-0.5f, 0,0,-1, -0.5f,0.5f,-0.5f, 0,0,-1, 0.5f,0.5f,-0.5f, 0,0,-1,
    };
    glGenVertexArrays(1, &cubeVao);
    glBindVertexArray(cubeVao);
    glGenBuffers(1, &cubeVbo);
    glBindBuffer(GL_ARRAY_BUFFER, cubeVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(cube), cube, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
    glGenBuffers(1, &instVbo);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 32, (void*)0); glVertexAttribDivisor(2, 1);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 32, (void*)16); glVertexAttribDivisor(3, 1);

    glGenVertexArrays(1, &hudVao);
    glBindVertexArray(hudVao);
    glGenBuffers(1, &hudVbo);
    glBindBuffer(GL_ARRAY_BUFFER, hudVbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 24, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 24, (void*)8);
    glBindVertexArray(0);

    glGenQueries(4, queries);
    glGenQueries(4, queries2);
    return true;
}

void Renderer::setOutputSize(int w, int h) {
    if (w == outW && h == outH) return;
    outW = w; outH = h; historyValid = false;
    for (int i = 0; i < kBloomLevels; ++i) {       // the glow: a quarter of the picture's size, then halved twice
        bloomW[i] = std::max(1, (w / 4) >> i); bloomH[i] = std::max(1, (h / 4) >> i);
        if (bloomTex[i]) glDeleteTextures(1, &bloomTex[i]);
        if (!bloomFbo[i]) glGenFramebuffers(1, &bloomFbo[i]);
        glGenTextures(1, &bloomTex[i]);
        glBindTexture(GL_TEXTURE_2D, bloomTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, bloomW[i], bloomH[i], 0, GL_RGB, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTex[i], 0);
    }
    for (int i = 0; i < 2; ++i) {
        if (histTex[i]) glDeleteTextures(1, &histTex[i]);
        if (!histFbo[i]) glGenFramebuffers(1, &histFbo[i]);
        glGenTextures(1, &histTex[i]);
        glBindTexture(GL_TEXTURE_2D, histTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, histFbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, histTex[i], 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// Where this mesh stood in the last frame. Meshes carry no identity beyond their number, so the n-th drawing of a
// mesh in this frame is matched with its n-th drawing in the last; a mismatch (a creature gone) costs one soft frame.
glm::mat4 Renderer::prevModelFor(int mesh, const glm::mat4& model) {
    if ((size_t)mesh >= curModels.size()) curModels.resize(mesh + 1);
    size_t n = curModels[mesh].size();
    curModels[mesh].push_back(model);
    if ((size_t)mesh < prevModels.size() && n < prevModels[mesh].size()) {
        const glm::mat4& pm = prevModels[mesh][n];
        glm::vec3 d = glm::vec3(pm[3]) - glm::vec3(model[3]);
        if (glm::dot(d, d) < 4.f) return pm;        // further than 2 m in a frame: not the same thing
    }
    return model;
}

void Renderer::resizeRender(int w, int h) {
    renderW = w; renderH = h; historyValid = false;
    if (colorTex) { glDeleteTextures(1, &colorTex); glDeleteTextures(1, &depthTex); glDeleteTextures(1, &velTex); }
    glGenTextures(1, &velTex);
    glBindTexture(GL_TEXTURE_2D, velTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenTextures(1, &colorTex);
    glBindTexture(GL_TEXTURE_2D, colorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenTextures(1, &depthTex);
    glBindTexture(GL_TEXTURE_2D, depthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, velTex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "framebuffer incomplete\n");
    if (screenTex) glDeleteTextures(1, &screenTex);
    if (!screenFbo) glGenFramebuffers(1, &screenFbo);
    glGenTextures(1, &screenTex);
    glBindTexture(GL_TEXTURE_2D, screenTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, screenFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, screenTex, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void makeTbo(GLuint& buf, GLuint& tex, size_t bytes, const void* data, GLenum format = GL_R32UI) {
    if (!buf) { glGenBuffers(1, &buf); glGenTextures(1, &tex); }
    glBindBuffer(GL_TEXTURE_BUFFER, buf);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)bytes, data, GL_DYNAMIC_DRAW);
    glBindTexture(GL_TEXTURE_BUFFER, tex);
    glTexBuffer(GL_TEXTURE_BUFFER, format, buf);
}

size_t Renderer::maxBricks() const {
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    int shift = 0;
    while (((size_t)1 << (shift + 1)) <= (size_t)maxTexels / 32 && shift < 24) ++shift;
    return ((size_t)1 << shift) * (oneBrickBuffer ? 1 : 4);
}

void Renderer::createBrickBuffers(const VoxelWorld& world, size_t capacity) {
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    // Bricks are stored four words to a texel (RGBA32UI), so one buffer addresses four times as many bricks as
    // the texel limit suggests and the whole pool sits in the first buffer. That matters: the shader's choice
    // between buffers compiles to a fetch from each, and a second large buffer doubles the cache misses.
    size_t maxB = (size_t)maxTexels / 32;
    brickShift = 0;
    while (((size_t)1 << (brickShift + 1)) <= maxB && brickShift < 24) ++brickShift;
    bricksPerBuf = (size_t)1 << brickShift;
    if (capacity > bricksPerBuf * (oneBrickBuffer ? 1 : 4)) fprintf(stderr, "WARNING: the brick pool (%zu) is larger than this GPU can address (%zu)\n", capacity, bricksPerBuf * (oneBrickBuffer ? 1 : 4));
    capacity = std::min(capacity, bricksPerBuf * (oneBrickBuffer ? 1 : 4));
    brickCapacity = capacity;
    for (int i = 0; i < 4; ++i) {
        size_t first = (size_t)i * bricksPerBuf;
        size_t cap = capacity > first ? std::min(bricksPerBuf, capacity - first) : 1;
        makeTbo(brickBuf[i], brickTex[i], cap * 512, nullptr, GL_RGBA32UI);
    }
}

// The pools are created at their full size once; their contents arrive through syncWorldEdits as regions load.
void Renderer::uploadWorld(const VoxelWorld& world) {
    coarseDim = world.cdim;
    worldDim = vec3(world.dim);
    if (skipWorldUploads) return;
    // four cells to a texel (see coarseAt in common.glsl); the grid's x size is a multiple of 16, so nothing is left over
    makeTbo(coarseBuf, coarseTex, world.coarse.size() * 4, world.coarse.data(), GL_RGBA32UI);
    { GLint maxTexels = 0; glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
      if (world.coarse.size() / 4 > (size_t)maxTexels) fprintf(stderr, "WARNING: the land (%zu coarse cells) is larger than this GPU can address (%d texels of four)\n", world.coarse.size(), maxTexels); }
    pageCapacity = world.pageCap;
    makeTbo(pageBuf, pageTex, pageCapacity * 512 * 4, nullptr);
    if (world.pagesUsed > 1) glBufferSubData(GL_TEXTURE_BUFFER, 0, (GLsizeiptr)(world.pagesUsed * 512 * 4), world.pages.data());
    createBrickBuffers(world, world.brickCap);
    // (the sketches of far land share the buffer of the masks: see below)
    makeTbo(maskBuf, maskTex, (brickCapacity + world.sk.size() / 4) * 16, nullptr, GL_RGBA32UI);
    fineStart = world.fineStart; fineCount = (uint32_t)world.fineCount() - 1;
    makeTbo(fineBuf, fineTex, world.fineBits.size() * 4, nullptr, GL_RGBA32UI);
    // sketches: the table and the land's own are sent now, the bricks' as regions enter the middle tier
    skColsX = world.skColsX; skCols = world.skCols; skTable = world.skTable;
    glBindBuffer(GL_TEXTURE_BUFFER, maskBuf);
    if (world.sk.size()) glBufferSubData(GL_TEXTURE_BUFFER, (GLintptr)(brickCapacity * 16), (GLsizeiptr)((size_t)(world.skTable + world.skStatic) * 16), world.sk.data());
    { GLint maxTexels = 0; glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
      if (brickCapacity + world.sk.size() / 4 > (size_t)maxTexels) fprintf(stderr, "WARNING: the sketches of far land (%zu) are more than this GPU can address (%d)\n", world.sk.size() / 4, maxTexels); }
    gpuWorldBytes = world.coarse.size() * 4 + pageCapacity * 2048 + brickCapacity * (512 + 8) + world.fineBits.size() * 4 + world.sk.size() * 4;
    printf("[renderer] room on the GPU: %.0f MB (%zu bricks, %zu per buffer, %zu pages)\n", gpuWorldBytes / 1048576.0, brickCapacity, bricksPerBuf, pageCapacity);
}

void Renderer::syncWorldEdits(VoxelWorld& world) {
    if (skipWorldUploads) { world.clearDirty(); return; }
    if (world.dirtyBricks.empty() && world.dirtyPages.empty() && !world.coarseDirty && world.dirtyCoarse.empty() && world.uploadRuns.empty() && world.skUploads.empty()) return;
    const double tSync = glfwGetTime();
    noteUpload("edits", world.dirtyBricks.size() * 512 + world.dirtyPages.size() * 2048 + world.dirtyCoarse.size() * 4 + (world.coarseDirty ? world.coarse.size() * 4 : 0));
    auto uniq = [](std::vector<uint32_t>& v) { std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end()); };
    // whole runs of bricks from regions that are loading
    for (auto run : world.uploadRuns) {
        uint32_t b = run.first, n = run.second;
        if ((size_t)b + n > brickCapacity) continue;
        for (uint32_t at = b; at < b + n;) {                     // a run may cross from one brick buffer into the next
            int bi = (int)(at >> brickShift);
            uint32_t local = at & (uint32_t)(bricksPerBuf - 1), cnt = (uint32_t)std::min<size_t>(b + n - at, bricksPerBuf - local);
            upBuf = brickBuf[bi];
            put((GLintptr)((size_t)local * 512), (GLsizeiptr)((size_t)cnt * 512), &world.bricks[(size_t)at * 512]);
            at += cnt;
        }
        upBuf = maskBuf;
        put((GLintptr)((size_t)b * 16), (GLsizeiptr)((size_t)n * 16), &world.masks[(size_t)b * 4]);
        if (b + n > world.fineStart) {
            uint32_t f0 = world.fineOf(std::max(b, world.fineStart)), f1 = world.fineOf(b + n - 1);
            upBuf = fineBuf;
            put((GLintptr)((size_t)f0 * VoxelWorld::FINE_WORDS * 4), (GLsizeiptr)((size_t)(f1 - f0 + 1) * VoxelWorld::FINE_WORDS * 4), &world.fineBits[(size_t)f0 * VoxelWorld::FINE_WORDS]);
        }
    }
    if (!world.skUploads.empty()) {
        // sketches and the table entries of their pages, before the page entries that name them. Runs that lie
        // close together go up in one call (a call costs the same whatever its size).
        auto& su = world.skUploads;
        std::sort(su.begin(), su.end());
        upBuf = maskBuf;
        for (size_t i = 0; i < su.size();) {
            uint32_t a = su[i].first, b = a + su[i].second;
            size_t j = i + 1;
            while (j < su.size() && su[j].first <= b + 256u) { b = std::max(b, su[j].first + su[j].second); ++j; }
            if ((size_t)b * 4 <= world.sk.size()) put((GLintptr)((brickCapacity + (size_t)a) * 16), (GLsizeiptr)((size_t)(b - a) * 16), &world.sk[(size_t)a * 4]);
            i = j;
        }
    }
    uniq(world.dirtyBricks);
    world.releaseEmptyBricks();
    uniq(world.dirtyPages);
    for (uint32_t b : world.dirtyBricks) world.updateBrickMask(b);
    // Upload in runs: neighbouring dirty bricks (a felled tree touches thousands) go up in one call,
    // small gaps included, because many tiny buffer updates stall some drivers.
    const std::vector<uint32_t>& db = world.dirtyBricks;
    for (size_t i = 0; i < db.size();) {
        size_t j = i;
        while (j + 1 < db.size() && db[j + 1] - db[j] <= 16 && (db[j + 1] >> brickShift) == (db[i] >> brickShift)) ++j;
        int bi = (int)(db[i] >> brickShift);
        size_t local = db[i] & (bricksPerBuf - 1), count = db[j] - db[i] + 1;
        upBuf = brickBuf[bi];
        put((GLintptr)(local * 512), (GLsizeiptr)(count * 512), &world.bricks[(size_t)db[i] * 512]);
        i = j + 1;
    }
    upBuf = maskBuf;
    for (size_t i = 0; i < db.size();) {
        size_t j = i;
        while (j + 1 < db.size() && db[j + 1] - db[j] <= 256) ++j;
        put((GLintptr)((size_t)db[i] * 16), (GLsizeiptr)((size_t)(db[j] - db[i] + 1) * 16), &world.masks[(size_t)db[i] * 4]);
        i = j + 1;
    }
    if (!world.dirtyFine.empty()) {
        uniq(world.dirtyFine);
        upBuf = fineBuf;
        for (uint32_t f : world.dirtyFine)
            if ((size_t)(f + 1) * VoxelWorld::FINE_WORDS <= world.fineBits.size())
                put((GLintptr)((size_t)f * VoxelWorld::FINE_WORDS * 4), VoxelWorld::FINE_WORDS * 4, &world.fineBits[(size_t)f * VoxelWorld::FINE_WORDS]);
    }
    upBuf = pageBuf;
    const std::vector<uint32_t>& dp = world.dirtyPages;
    for (size_t i = 0; i < dp.size();) {
        size_t j = i;
        while (j + 1 < dp.size() && dp[j + 1] - dp[j] <= 2) ++j;
        if (dp[j] < pageCapacity)
            put((GLintptr)((size_t)dp[i] * 2048), (GLsizeiptr)((size_t)(dp[j] - dp[i] + 1) * 2048), &world.pages[(size_t)dp[i] * 512]);
        i = j + 1;
    }
    if (world.coarseDirty) {
        glBindBuffer(GL_TEXTURE_BUFFER, coarseBuf);
        glBufferSubData(GL_TEXTURE_BUFFER, 0, (GLsizeiptr)(world.coarse.size() * 4), world.coarse.data());
    } else if (!world.dirtyCoarse.empty()) {
        // Single cells, sent in runs. A call costs about 25 microseconds on the M4 whatever its size, and a region
        // that gains or gives up its pages touches a few cells in each of hundreds of rows, so runs are joined
        // along x and over the few rows of height between them (one call per z row of a region instead of one per
        // row of cells). They are not joined across z: that made megabytes of upload out of one region.
        uniq(world.dirtyCoarse);
        upBuf = coarseBuf;
        const std::vector<uint32_t>& dc = world.dirtyCoarse;
        static const int gapRows = getenv("VX_COARSE_GAP") ? atoi(getenv("VX_COARSE_GAP")) : 6;
        const uint32_t gap = 256u + (uint32_t)(gapRows * coarseDim.x);
        for (size_t i = 0; i < dc.size();) {
            size_t j = i;
            while (j + 1 < dc.size() && dc[j + 1] - dc[j] <= gap) ++j;
            if (dc[j] < world.coarse.size())
                put((GLintptr)((size_t)dc[i] * 4), (GLsizeiptr)((size_t)(dc[j] - dc[i] + 1) * 4), &world.coarse[dc[i]]);
            i = j + 1;
        }
    }
    world.clearDirty();
    if (gPutTrace) {
        double all = (glfwGetTime() - tSync) * 1000;
        if (all > 3.0) {
            static const char* nm[5] = { "bricks", "masks", "fine", "pages", "coarse" };
            printf("[upload] t=%.1f s, %.1f ms:", glfwGetTime(), all);
            for (int i = 0; i < 5; ++i) if (gPut[i].calls) printf(" %s %.1f ms in %zu calls, %.0f KB;", nm[i], gPut[i].ms, gPut[i].calls, gPut[i].bytes / 1024.0);
            printf("\n");
        }
        for (PutStat& q : gPut) q = PutStat{};
    }
}

void Renderer::put(size_t dst, size_t n, const void* data) {
    if (!n) return;
    double t0 = gPutTrace ? glfwGetTime() : 0;
    glBindBuffer(GL_TEXTURE_BUFFER, upBuf);
    glBufferSubData(GL_TEXTURE_BUFFER, (GLintptr)dst, (GLsizeiptr)n, data);
    if (gPutTrace) {
        PutStat& p = gPut[upBuf == maskBuf ? 1 : (upBuf == fineBuf ? 2 : (upBuf == pageBuf ? 3 : (upBuf == coarseBuf ? 4 : 0)))];
        p.ms += (glfwGetTime() - t0) * 1000; p.calls++; p.bytes += n;
    }
}

void Renderer::uploadLightVolume(const LightVolume& lv) {
    if (!lightTex) { glGenTextures(1, &lightTex); glGenTextures(1, &bounceTex); }
    noteUpload("light", lv.rgba.size() + lv.bounce.size());
    lightDim = lv.dim;
    for (int k = 0; k < 2; ++k) {       // the light, and the colour of sunlight thrown back by the land
        glBindTexture(GL_TEXTURE_3D, k ? bounceTex : lightTex);
        glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, lv.dim.x, lv.dim.y, lv.dim.z, 0, GL_RGBA, GL_UNSIGNED_BYTE, k ? lv.bounce.data() : lv.rgba.data());
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
    }
}

// A box of cells of the (toroidal) light window. It is sent in up to eight pieces where it wraps around.
void Renderer::updateLightBox(const LightVolume& lv, ivec3 c0, ivec3 size) {
    if (!lightTex || size.x <= 0 || size.y <= 0 || size.z <= 0) return;
    noteUpload("lightbox", (size_t)size.x * size.y * size.z * 8);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, lv.dim.x);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, lv.dim.y);
    auto wrap = [](int v, int n) { return ((v % n) + n) % n; };
    for (int z = c0.z; z < c0.z + size.z;) {
        int wz = wrap(z, lv.dim.z), nz = std::min(c0.z + size.z - z, lv.dim.z - wz);
        for (int y = c0.y; y < c0.y + size.y;) {
            int wy = wrap(y, lv.dim.y), ny = std::min(c0.y + size.y - y, lv.dim.y - wy);
            for (int x = c0.x; x < c0.x + size.x;) {
                int wx = wrap(x, lv.dim.x), nx = std::min(c0.x + size.x - x, lv.dim.x - wx);
                const size_t at = 4 * ((size_t)wx + (size_t)lv.dim.x * ((size_t)wy + (size_t)lv.dim.y * wz));
                glBindTexture(GL_TEXTURE_3D, lightTex);
                glTexSubImage3D(GL_TEXTURE_3D, 0, wx, wy, wz, nx, ny, nz, GL_RGBA, GL_UNSIGNED_BYTE, lv.rgba.data() + at);
                glBindTexture(GL_TEXTURE_3D, bounceTex);
                glTexSubImage3D(GL_TEXTURE_3D, 0, wx, wy, wz, nx, ny, nz, GL_RGBA, GL_UNSIGNED_BYTE, lv.bounce.data() + at);
                x += nx;
            }
            y += ny;
        }
        z += nz;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
}

void Renderer::setSunMap(int w, const SunShadowMap& m) {
    if (!sunTex[w]) {
        glGenTextures(1, &sunTex[w]);
        glBindTexture(GL_TEXTURE_2D, sunTex[w]);
        sunSize = m.size;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, m.size, m.size, 0, GL_RED, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    sunU[w] = m.u; sunV[w] = m.v; sunParams[w] = glm::vec4(0, 0, m.top, 1.f / m.texel);
}

void Renderer::updateSunMap(int w, glm::ivec4 r, const float* data) {
    if (!sunTex[w] || r.z <= r.x || r.w <= r.y) return;
    noteUpload("sunrows", (size_t)(r.z - r.x) * (r.w - r.y) * 4);
    glBindTexture(GL_TEXTURE_2D, sunTex[w]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    const int width = r.z - r.x, mask = sunSize - 1;
    glPixelStorei(GL_UNPACK_ROW_LENGTH, width);
    for (int y = r.y; y < r.w;) {
        int wy = y & mask, ny = std::min(r.w - y, sunSize - wy);
        for (int x = r.x; x < r.z;) {
            int wx = x & mask, nx = std::min(r.z - x, sunSize - wx);
            glTexSubImage2D(GL_TEXTURE_2D, 0, wx, wy, nx, ny, GL_RED, GL_FLOAT, data + (size_t)(y - r.y) * width + (x - r.x));
            x += nx;
        }
        y += ny;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

int Renderer::addMesh(const MeshData& md) {
    Mesh m{};
    for (const MeshVertex& v : md.verts) m.top = std::max(m.top, v.y);
    if (painted && !md.smoothIdx.empty()) {          // painted renderer: the smooth form of the model, no cubes
        PaintedBodyData d; d.verts = md.smoothVerts; d.idx = md.smoothIdx;
        m.lod = -1; m.voxelsPerMeter = md.voxelsPerMeter; m.count = (GLsizei)md.smoothIdx.size();
        m.paintedBody = painted->addBody(d, true);
        if (!freeMeshes.empty()) { int id = freeMeshes.back(); freeMeshes.pop_back(); meshes[id] = m; return id; }
        meshes.push_back(m);
        return (int)meshes.size() - 1;
    }
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(md.verts.size() * sizeof(MeshVertex)), md.verts.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(md.indices.size() * 4), md.indices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribIPointer(1, 4, GL_UNSIGNED_BYTE, sizeof(MeshVertex), (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_BYTE, GL_TRUE, sizeof(MeshVertex), (void*)16);
    glBindVertexArray(0);
    m.count = (GLsizei)md.indices.size();
    m.voxelsPerMeter = md.voxelsPerMeter; m.lod = -1;
    if (!freeMeshes.empty()) { int id = freeMeshes.back(); freeMeshes.pop_back(); meshes[id] = m; return id; }
    meshes.push_back(m);
    return (int)meshes.size() - 1;
}

int Renderer::addPaintedBody(const PaintedBodyData& d) {
    Mesh m{};
    m.lod = -1; m.voxelsPerMeter = 40.f;
    m.paintedBody = painted ? painted->addBody(d) : -1;
    if (!freeMeshes.empty()) { int id = freeMeshes.back(); freeMeshes.pop_back(); meshes[id] = m; return id; }
    meshes.push_back(m);
    return (int)meshes.size() - 1;
}

void Renderer::freeMesh(int id) {
    for (DrawCmd& c : cmds) if (c.id == id && (c.kind == 0 || c.kind == 2 || c.kind == 5)) c.id = -1;      // listed for this frame and gone before it is drawn
    if (id >= 0 && id < (int)meshes.size() && meshes[id].paintedBody >= 0) {
        if (painted) painted->freeBody(meshes[id].paintedBody);
        meshes[id] = Mesh{};
        freeMeshes.push_back(id);
        return;
    }
    if (id < 0 || id >= (int)meshes.size() || !meshes[id].vao) return;
    glDeleteVertexArrays(1, &meshes[id].vao);
    glDeleteBuffers(1, &meshes[id].vbo);
    glDeleteBuffers(1, &meshes[id].ibo);
    meshes[id] = Mesh{};
    freeMeshes.push_back(id);
}

void Renderer::bindWorldTextures() {
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_BUFFER, coarseTex);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_BUFFER, pageTex);
    for (int i = 0; i < 4; ++i) { glActiveTexture(GL_TEXTURE2 + i); glBindTexture(GL_TEXTURE_BUFFER, brickTex[i]); }
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_3D, lightTex);
    glActiveTexture(GL_TEXTURE14); glBindTexture(GL_TEXTURE_3D, bounceTex);
    glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, matTex);
    glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_BUFFER, maskTex);
    glActiveTexture(GL_TEXTURE9); glBindTexture(GL_TEXTURE_2D, sunTex[cur.sunWhich & 1]);
    glActiveTexture(GL_TEXTURE11); glBindTexture(GL_TEXTURE_2D, sunTex[(cur.sunWhich & 1) ^ (cur.sunFade > 0 ? 1 : 0)]);
    glActiveTexture(GL_TEXTURE10); glBindTexture(GL_TEXTURE_BUFFER, fineTex);
    glActiveTexture(GL_TEXTURE12); glBindTexture(GL_TEXTURE_2D, cloudTex);
    glActiveTexture(GL_TEXTURE13); glBindTexture(GL_TEXTURE_2D_ARRAY, surfTex);
    glActiveTexture(GL_TEXTURE16); glBindTexture(GL_TEXTURE_2D, figTex);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::setCommonUniforms(GLuint prog, const FrameParams& p) {
    glUseProgram(prog);
    glUniform1i(U(prog, "uCoarse"), 0);
    glUniform1i(U(prog, "uPages"), 1);
    glUniform1i(U(prog, "uBricks0"), 2); glUniform1i(U(prog, "uBricks1"), 3);
    glUniform1i(U(prog, "uBricks2"), 4); glUniform1i(U(prog, "uBricks3"), 5);
    glUniform1i(U(prog, "uLight"), 6);
    glUniform1i(U(prog, "uBounce"), 14);
    glUniform1i(U(prog, "uSurf"), 13);
    { const int sm[6] = { surfOn ? (int)Mat::DungeonStone : -1, (int)Mat::DungeonFloorDark, (int)Mat::DwarfStone, (int)Mat::DwarfJoint, (int)Mat::CaveRock, (int)Mat::LimestoneDark };
      glUniform2iv(U(prog, "uSurfMat"), 3, sm); }
    glUniform1fv(U(prog, "uSurfGain"), 9, surfGain);
    glUniform1f(U(prog, "uBounceGain"), bounceLight ? 1.f : 0.f);
    glUniform1i(U(prog, "uMaterials"), 7);
    glUniform1i(U(prog, "uMasks"), 8);
    glUniform1i(U(prog, "uFine"), 10);
    glUniform4i(U(prog, "uSk"), (int)brickCapacity, (int)(brickCapacity + skCols), (int)(brickCapacity + skTable), (int)skColsX);
    glUniform1i(U(prog, "uSkOn"), farDetail);
    glUniform1ui(U(prog, "uFineStart"), fineStart);
    glUniform1ui(U(prog, "uFineCount"), (p.variant & 4096) ? 0u : fineCount);
    glUniform1i(U(prog, "uSunMap"), 9);
    const int sw = p.sunWhich & 1, so = sw ^ 1;
    glUniform1i(U(prog, "uSunMapOn"), (sunTex[sw] && p.sunMapValid) ? 1 : 0);
    glUniform3fv(U(prog, "uSunMapU"), 1, value_ptr(sunU[sw]));
    glUniform3fv(U(prog, "uSunMapV"), 1, value_ptr(sunV[sw]));
    glUniform4fv(U(prog, "uSunMapParams"), 1, value_ptr(sunParams[sw]));
    glUniform3f(U(prog, "uSunWindow"), (float)p.sunCenter.x, (float)p.sunCenter.y, p.sunReach);
    glUniform1i(U(prog, "uSunMapB"), 11);
    glUniform1f(U(prog, "uSunFade"), sunTex[so] ? p.sunFade : 0.f);
    if (p.sunFade > 0) {
        glUniform3fv(U(prog, "uSunDirB"), 1, value_ptr(p.sunDirB));
        glUniform3fv(U(prog, "uSunMapUB"), 1, value_ptr(sunU[so]));
        glUniform3fv(U(prog, "uSunMapVB"), 1, value_ptr(sunV[so]));
        glUniform4fv(U(prog, "uSunMapParamsB"), 1, value_ptr(sunParams[so]));
        glUniform3f(U(prog, "uSunWindowB"), (float)p.sunCenterB.x, (float)p.sunCenterB.y, p.sunReach);
    }
    glUniform3fv(U(prog, "uOrbDir"), 1, value_ptr(p.orbDir));
    glUniform3fv(U(prog, "uCloudColor"), 1, value_ptr(p.cloudColor));
    glUniform3fv(U(prog, "uOrbColor"), 1, value_ptr(p.orbColor));
    glUniform1f(U(prog, "uStars"), p.stars);
    glUniform1i(U(prog, "uCloudTex"), 12);
    glUniform4f(U(prog, "uCloud"), p.cloudDrift.x, p.cloudDrift.y, cloudLevel(p.cloudCover), p.cloudShade);
    glUniform4f(U(prog, "uWeather"), p.rain, p.wet, p.flash, 0.f);
    glUniform4f(U(prog, "uBolt"), p.boltDir.x, p.boltShape, p.boltDir.y, p.bolt);
    glUniform4f(U(prog, "uWind"), p.windDir.x, p.windDir.y, p.windSway, p.windPhase);
    glUniform1f(U(prog, "uSwayFar"), p.windSway > 0 ? p.swayFar * VOXELS_PER_METER : 0.f);
    {
        static GLuint any[8], leaf[8]; static bool made = false;
        if (!made) {
            made = true;
            for (int m = 0; m < 256; ++m) { int c = matSway((uint8_t)m); if (c && !((swayClasses >> (c - 1)) & 1)) c = 0; if (c) any[m >> 5] |= 1u << (m & 31); if (c == 2) leaf[m >> 5] |= 1u << (m & 31); }
        }
        glUniform1uiv(U(prog, "uSwayBits"), 8, any); glUniform1uiv(U(prog, "uLeafBits"), 8, leaf);
    }
    glUniform1f(U(prog, "uShapeFar"), shapes ? shapeRange * VOXELS_PER_METER : 0.f);
    {
        static GLuint bits[24]; static bool made = false;
        if (!made) {
            made = true;
            for (int m = 0; m < 256; ++m) { int k = matShape((uint8_t)m); if (k < 0) continue; bits[m >> 5] |= 1u << (m & 31); if (k & 1) bits[8 + (m >> 5)] |= 1u << (m & 31); if (k & 2) bits[16 + (m >> 5)] |= 1u << (m & 31); }
        }
        glUniform1uiv(U(prog, "uShapeBits"), 24, bits);
    }
    glUniform3f(U(prog, "uLightMin"), (float)p.lightMin.x, (float)p.lightMin.y, (float)p.lightMin.z);
    glUniform3f(U(prog, "uLightMax"), (float)p.lightMax.x, (float)p.lightMax.y, (float)p.lightMax.z);
    glUniform3f(U(prog, "uLightDim"), (float)lightDim.x, (float)lightDim.y, (float)lightDim.z);
    glUniform1f(U(prog, "uLightDeep"), p.lightDeep);
    glUniform1i(U(prog, "uBrickShift"), brickShift);
    glUniform3i(U(prog, "uCoarseDim"), coarseDim.x, coarseDim.y, coarseDim.z);
    glUniform3fv(U(prog, "uWorldDim"), 1, value_ptr(worldDim));
    glUniform3fv(U(prog, "uSunDir"), 1, value_ptr(p.sunDir));
    glUniform3fv(U(prog, "uSunColor"), 1, value_ptr(p.sunColor));
    glUniform3fv(U(prog, "uSkyColor"), 1, value_ptr(p.skyColor));
    glUniform3fv(U(prog, "uHorizonColor"), 1, value_ptr(p.horizonColor));
    vec4 lp[8], lc[8];
    int nl = std::min((int)p.lights.size(), 8);
    for (int i = 0; i < nl; ++i) {
        lp[i] = vec4(p.lights[i].pos * VOXELS_PER_METER, p.lights[i].radius * VOXELS_PER_METER);
        lc[i] = vec4(p.lights[i].color, 1.f / (1600.f * std::max(p.lights[i].soft, 0.01f)));
    }
    glUniform1i(U(prog, "uNumLights"), nl);
    glUniform1i(U(prog, "uShadowLights"), lightShadows);
    if (nl) { glUniform4fv(U(prog, "uLightPos"), nl, value_ptr(lp[0])); glUniform4fv(U(prog, "uLightCol"), nl, value_ptr(lc[0])); }
    vec4 oc[16];
    int no = std::min((int)p.occluders.size(), std::min(figureShadows, 16));
    vec3 ot[16];
    // Figures inside the shadow map throw their sun shadow there; the capsules of the others come first in the list,
    // and only those are asked about the sun. (Lamps and the darkening of the ground ask all of them.)
    int nSun = 0;
    for (int pass = 0, k = 0; pass < 2; ++pass) for (int i = 0; i < no; ++i) {
        bool inMap = false;
        if (figOn) { vec4 q = figMat * vec4(vec3(p.occluders[i]) * VOXELS_PER_METER, 1.f); inMap = std::max(std::fabs(q.x - 0.5f), std::fabs(q.y - 0.5f)) < 0.40f; }
        if (inMap != (pass == 1)) continue;
        oc[k] = p.occluders[i] * VOXELS_PER_METER;
        ot[k] = (i < (int)p.occluderTops.size() ? p.occluderTops[i] : vec3(p.occluders[i])) * VOXELS_PER_METER;
        ++k; if (pass == 0) nSun = k;
    }
    vec4 om[16];
    for (int i = 0; i < no; ++i) { const float reach = 0.5f * length(ot[i] - vec3(oc[i])) + 3.5f * oc[i].w; om[i] = vec4(0.5f * (ot[i] + vec3(oc[i])), reach * reach); }
    if (no) glUniform4fv(U(prog, "uOccluderMid"), no, value_ptr(om[0]));
    glUniform1i(U(prog, "uNumSunOccluders"), nSun);
    glUniform1i(U(prog, "uFigMap"), 16);
    glUniform1f(U(prog, "uFigOn"), figOn ? 1.f / (float)figSize : 0.f);
    glUniformMatrix4fv(U(prog, "uFigMat"), 1, GL_FALSE, value_ptr(figMat));
    glUniform1f(U(prog, "uFigContact"), figureContact ? 1.f : 0.f);
    glUniform1f(U(prog, "uUnder"), undersides ? 1.f : 0.f);
    glUniform1i(U(prog, "uNumOccluders"), no);
    if (no) { glUniform4fv(U(prog, "uOccluders"), no, value_ptr(oc[0])); glUniform3fv(U(prog, "uOccluderTops"), no, value_ptr(ot[0])); }
    glUniform1i(U(prog, "uFlags"), (p.shadowMode ? 1 : 0) | (p.aoMode ? 2 : 0) | (p.aoMode == 2 ? 16 : 0) | ((p.shadowMode == 1 || p.shadowMode == 2) ? 4 : 0) | (p.shadowMode == 2 ? 8 : 0) | (softSun && p.shadowMode == 1 ? 32 : 0));
    glUniform1f(U(prog, "uTime"), p.time);
    glUniform1f(U(prog, "uSeaY"), p.seaY * VOXELS_PER_METER);
    glUniform1f(U(prog, "uViewDist"), p.viewDist * VOXELS_PER_METER);
    glUniform4f(U(prog, "uCut"), p.cut.x * VOXELS_PER_METER, p.cut.y * VOXELS_PER_METER, p.cut.z * VOXELS_PER_METER, p.cut.w * VOXELS_PER_METER);
    glUniform1i(U(prog, "uSeaMat"), (int)Mat::Water0);
    glUniform1i(U(prog, "uVariant"), p.variant);
    // a cell of two voxels covers one pixel where distance * (2 tan(fov/2) / rows) equals two voxels
    glUniform1f(U(prog, "uFarCells"), 2.0f * (float)renderH * p.proj[1][1] * 0.5f);
    vec3 camVox = p.camPos * VOXELS_PER_METER;
    glUniform3fv(U(prog, "uCamPos"), 1, value_ptr(camVox));
    glUniform3fv(U(prog, "uFogColor"), 1, value_ptr(p.fogColor));
    glUniform1f(U(prog, "uMood"), p.mood);
    glUniform1f(U(prog, "uFogDensity"), p.fogDensity / VOXELS_PER_METER);
    glUniform4f(U(prog, "uVast"), p.vast ? 1.f : 0.f, p.vastDensity / VOXELS_PER_METER, p.vastMistTop * VOXELS_PER_METER, p.vastMist);
    { const vec3 va = p.vastA * VOXELS_PER_METER, vb = p.vastB * VOXELS_PER_METER; glUniform3fv(U(prog, "uVastA"), 1, value_ptr(va)); glUniform3fv(U(prog, "uVastB"), 1, value_ptr(vb)); }
    glUniform2f(U(prog, "uVastCold"), p.vastCold.x, p.vastCold.y);
    glUniform1i(U(prog, "uFallMat"), (int)Mat::Waterfall);
    glUniform1f(U(prog, "uShine"), shine ? 1.f : 0.f);
    glUniform1f(U(prog, "uSheen"), shine && surfaceSheen ? 1.f : 0.f);
    glUniform1f(U(prog, "uReflect"), reflections ? 1.f : 0.f);
    {   // windows: how much of their glow is left against the daylight (sun up)
        const float sunLum = (p.sunColor.r + p.sunColor.g + p.sunColor.b) / 3.f;
        const float day = glm::clamp(1.f - p.stars * 2.5f, 0.f, 1.f) * glm::smoothstep(0.5f, 1.6f, sunLum);
        glUniform1f(U(prog, "uGlowDay"), dayWindows ? 1.f - day : 1.f);
        glUniform1i(U(prog, "uWindowMat"), (int)Mat::WindowGlow);
        if (getenv("VX_DAYLOG")) { static int n = 0; if (n++ % 120 == 0) printf("[day] stars %.2f sun %.2f cloud %.2f day %.2f\n", p.stars, sunLum, p.cloudShade, day); }
    }
    glUniform1f(U(prog, "uShafts"), taaActive ? shafts : 0.f);     // the looks are scattered by lot, which only the temporal pass evens out
    glUniformMatrix4fv(U(prog, "uViewProj"), 1, GL_FALSE, value_ptr(viewProj));
}

void Renderer::beginFrame(const FrameParams& p) {
    cur = p;
    viewProjNJ = p.proj * p.view;
    viewProj = viewProjNJ;
    taaActive = taa && !painted && progTaa && outW > 0;
    if (taaActive) {
        // a 16-step Halton sequence: over those frames the rays of one traced pixel cover it evenly
        auto halton = [](int i, int b) { float f = 1.f, r = 0.f; while (i > 0) { f /= (float)b; r += f * (float)(i % b); i /= b; } return r; };
        int k = taaFrame++ % 16 + 1;
        jitter = vec2(halton(k, 2) - 0.5f, halton(k, 3) - 0.5f);
        mat4 shift(1.f);
        shift[3][0] = 2.f * jitter.x / (float)renderW; shift[3][1] = 2.f * jitter.y / (float)renderH;
        viewProj = shift * viewProjNJ; jitterShift = shift;
        vec3 moved = p.camPos - prevCam;
        if (dot(moved, moved) > 25.f) historyValid = false;      // a jump (respawn, benchmark route): nothing to carry over
        if (!historyValid) prevViewProj = viewProjNJ;
        camTravel = historyValid ? length(moved) : 0.f;
    } else { jitter = vec2(0); prevViewProj = viewProjNJ; jitterShift = mat4(1.f); }
    prevModels.swap(curModels);
    skinPrev.swap(skinCur); for (auto& v : skinCur) v.clear();
    prevBends.swap(curBends); for (auto& v : curBends) v.clear();
    for (auto& v : curModels) v.clear();
    cmds.clear(); cmdBones.clear(); cmdParts.clear(); cmdTrail.clear();
}

// A figure as the sun sees it: the same vertices, into the depth map. Returns false when there is nothing to draw
// or no use for it (no sun shadows, the painted renderer).
bool Renderer::drawFigureMap() {
    if (!figureMap || !figFbo || painted || !cur.shadowMode || !progDepth) return false;
    const vec3 s = normalize(cur.sunDir);
    vec3 focus = cur.focus.w > 0 ? vec3(cur.focus) : cur.camPos + normalize(vec3(inverse(cur.view) * vec4(0, 0, -1, 0))) * 6.f;
    const float R = figureMapReach, D = 40.f;
    const vec3 right = normalize(cross(std::fabs(s.y) > 0.95f ? vec3(1, 0, 0) : vec3(0, 1, 0), s)), up = cross(s, right);
    // the middle moves in whole texels, or the shadows' edges crawl as the hero walks
    const float texel = 2.f * R / (float)figSize;
    focus = right * (std::floor(dot(focus, right) / texel) * texel) + up * (std::floor(dot(focus, up) / texel) * texel) + s * dot(focus, s);
    const mat4 lightVP = glm::ortho(-R, R, -R, R, 0.f, 2.f * D) * glm::lookAt(focus + s * D, focus, up);
    bool any = false;
    auto begin = [&]() {
        if (any) return;
        any = true;
        glBindFramebuffer(GL_FRAMEBUFFER, figFbo);
        glViewport(0, 0, figSize, figSize);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.5f, 3.f);
        glUseProgram(progDepth); glUniformMatrix4fv(U(progDepth, "uViewProj"), 1, GL_FALSE, value_ptr(lightVP));
        if (progSkinDepth) { glUseProgram(progSkinDepth); glUniformMatrix4fv(U(progSkinDepth, "uViewProj"), 1, GL_FALSE, value_ptr(lightVP)); }
    };
    auto near = [&](const vec3& at) { vec3 d = at - focus; d -= s * dot(d, s); return dot(d, d) < (R + 4.f) * (R + 4.f); };
    for (const DrawCmd& c : cmds) {
        if (c.kind == 1) {              // a skinned or rigid model
            if (c.id < 0 || c.id >= (int)skins.size() || !skins[c.id].vao || !progSkinDepth) continue;
            const mat4* bones = &cmdBones[c.first];
            if (!near(vec3(bones[0][3]))) continue;
            begin();
            glUseProgram(progSkinDepth);
            glUniformMatrix4fv(U(progSkinDepth, "uBones"), SJ_COUNT, GL_FALSE, value_ptr(bones[0]));
            glBindVertexArray(skins[c.id].vao);
            glDrawElements(GL_TRIANGLES, skins[c.id].count, GL_UNSIGNED_INT, nullptr);
        } else if (c.kind == 0) {       // a voxel mesh, or the model that stands for it
            int mesh = c.id;
            if (mesh < 0 || !near(vec3(c.model[3]))) continue;
            if (mesh < (int)heldModels.size() && heldModels[mesh].skin >= 0) {
                const int sk = heldModels[mesh].skin;
                if (sk >= (int)skins.size() || !skins[sk].vao || !progSkinDepth) continue;
                mat4 bones[SJ_COUNT];
                for (auto& b : bones) b = c.model * heldModels[mesh].fit;
                begin();
                glUseProgram(progSkinDepth);
                glUniformMatrix4fv(U(progSkinDepth, "uBones"), SJ_COUNT, GL_FALSE, value_ptr(bones[0]));
                glBindVertexArray(skins[sk].vao);
                glDrawElements(GL_TRIANGLES, skins[sk].count, GL_UNSIGNED_INT, nullptr);
                continue;
            }
            if (mesh >= (int)meshes.size() || !meshes[mesh].vao) continue;
            if (meshes[mesh].lod >= 0) mesh = meshes[mesh].lod;      // the coarse version is shape enough for a shadow
            begin();
            glUseProgram(progDepth);
            glUniformMatrix4fv(U(progDepth, "uModel"), 1, GL_FALSE, value_ptr(c.model));
            glUniform4f(U(progDepth, "uBend"), c.bend.x, c.bend.y, c.bend.x != 0.f ? std::fabs(c.bend.x) * 0.22f : 0.f, c.bend.y);
            glUniform3f(U(progDepth, "uFlare"), c.flare.x, c.flare.y, c.flare.y);
            glBindVertexArray(meshes[mesh].vao);
            glDrawElements(GL_TRIANGLES, meshes[mesh].count, GL_UNSIGNED_INT, nullptr);
        }
    }
    if (!any) return false;
    glDisable(GL_POLYGON_OFFSET_FILL);
    glUseProgram(progDepth);
    glUniform4f(U(progDepth, "uBend"), 0, 0, 0, 0); glUniform3f(U(progDepth, "uFlare"), 0, 0, 0);
    // voxels to uv and depth
    figMat = glm::translate(mat4(1.f), vec3(0.5f)) * glm::scale(mat4(1.f), vec3(0.5f)) * lightVP * glm::scale(mat4(1.f), vec3(1.f / VOXELS_PER_METER));
    return true;
}

void Renderer::drawScene() {
    const FrameParams& p = cur;
    replaying = true;
    // read back an old timer query (non-blocking)
    int qi = queryFrame % 4;
    if (queryFrame >= 4) {
        GLint avail = 0;
        glGetQueryObjectiv(queries[qi], GL_QUERY_RESULT_AVAILABLE, &avail);
        GLint avail2 = 0;
        glGetQueryObjectiv(queries2[qi], GL_QUERY_RESULT_AVAILABLE, &avail2);
        if (avail && avail2) {
            GLuint64 ns = 0, ns2 = 0;
            glGetQueryObjectui64v(queries[qi], GL_QUERY_RESULT, &ns);
            glGetQueryObjectui64v(queries2[qi], GL_QUERY_RESULT, &ns2);
            gpuMs = (ns + ns2) / 1e6;
            statTraceMs += ns / 1e6; statRestMs += ns2 / 1e6; ++statFrames;
            lastTraceMs = ns / 1e6; lastRestMs = ns2 / 1e6;
        }
    }
    glBeginQuery(GL_TIME_ELAPSED, queries[qi]);
    figOn = drawFigureMap();

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    {
        const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
        glDrawBuffers(taaActive ? 2 : 1, bufs);
    }
    glViewport(0, 0, renderW, renderH);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);      // every pixel is drawn anyway; this tells a tile-based GPU not to load the old frame first
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_TRUE);
    bindWorldTextures();
    setCommonUniforms(progTrace, p);
    // Rays are built around the camera, not around the world's origin: a kilometre or two from it a float holds a
    // position to a tenth of a millimetre, and an inverse matrix that carries the camera's position loses more. The
    // error was the same every frame and nobody saw it; with rays shifted by fractions of a pixel it is not, and on
    // the full island it smeared the still picture sideways.
    const mat4 viewRot = mat4(mat3(p.view));
    const glm::dmat4 projD = glm::dmat4(jitterShift) * glm::dmat4(p.proj);      // the projection with this frame's shift
    mat4 inv = mat4(inverse(projD * glm::dmat4(viewRot)));
    glUniformMatrix4fv(U(progTrace, "uInvViewProj"), 1, GL_FALSE, value_ptr(inv));
    screenInv = inv; screenRel = mat4(projD * glm::dmat4(viewRot));
    {   // the same for the motion of the land: this frame and the last, both as seen from this frame's camera position
        const mat4 nowRel = p.proj * viewRot;
        if (!historyValid || !taaActive) { prevProjRot = glm::dmat4(p.proj) * glm::dmat4(viewRot); prevCamD = glm::dvec3(p.camPos); }
        const mat4 prevRel = mat4(prevProjRot * glm::translate(glm::dmat4(1.0), glm::dvec3(p.camPos) - prevCamD));
        glUniformMatrix4fv(U(progTrace, "uRelNow"), 1, GL_FALSE, value_ptr(nowRel));
        glUniformMatrix4fv(U(progTrace, "uRelPrev"), 1, GL_FALSE, value_ptr(prevRel));
        nextProjRot = glm::dmat4(p.proj) * glm::dmat4(viewRot);
    }
    glUniform1i(U(progTrace, "uDebug"), p.debugMode);

    glBindVertexArray(vaoEmpty);
    if (painted) painted->drawWorld(p, viewProj, fbo, renderW, renderH, vaoEmpty);
    else glDrawArrays(GL_TRIANGLES, 0, 3);
    glEndQuery(GL_TIME_ELAPSED);
    glBeginQuery(GL_TIME_ELAPSED, queries2[qi]);

    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glUseProgram(progDepth);
    glUniformMatrix4fv(U(progDepth, "uViewProj"), 1, GL_FALSE, value_ptr(viewProj));
    setCommonUniforms(progEntity, p);
    glUniformMatrix4fv(U(progEntity, "uViewProjNJ"), 1, GL_FALSE, value_ptr(viewProjNJ));
    glUniform1f(U(progEntity, "uFigureShade"), figureShading ? 1.f : 0.f);
    glUniformMatrix4fv(U(progEntity, "uPrevViewProj"), 1, GL_FALSE, value_ptr(prevViewProj));
    if (progSkinned && !skins.empty()) {
        setCommonUniforms(progSkinned, p);
        glUniformMatrix4fv(U(progSkinned, "uViewProjNJ"), 1, GL_FALSE, value_ptr(viewProjNJ));
        glUniform1f(U(progSkinned, "uFigureShade"), figureShading ? 1.f : 0.f);
        glUniformMatrix4fv(U(progSkinned, "uPrevViewProj"), 1, GL_FALSE, value_ptr(prevViewProj));
        glUniform1i(U(progSkinned, "uSkinTex"), 13);
        glUniform1i(U(progSkinned, "uSkinMR"), 15);
    }
    setCommonUniforms(progParticle, p);
    glUniformMatrix4fv(U(progParticle, "uViewProjNJ"), 1, GL_FALSE, value_ptr(viewProjNJ));
    glUniformMatrix4fv(U(progParticle, "uPrevViewProj"), 1, GL_FALSE, value_ptr(prevViewProj));
    glUseProgram(progEntity);
    for (const DrawCmd& c : cmds) {
        switch (c.kind) {
        case 0: nextBend = c.bend; nextFlare = c.flare; drawCoarse = c.coarse; drawMesh(c.id, c.model, c.tint); break;
        case 1: drawSkinned(c.id, &cmdBones[c.first], c.tint); break;
        case 2: drawMeshDepth(c.id, c.model); break;
        case 3: { std::vector<ParticleInst> parts(cmdParts.begin() + c.first, cmdParts.begin() + c.first + c.count); drawParticles(parts); } break;
        case 4: drawRain(); break;
        case 5: warmMesh(c.id); break;
        case 6: { std::vector<TrailVert> v(cmdTrail.begin() + c.first, cmdTrail.begin() + c.first + c.count); drawTrail(v, vec3(c.tint)); } break;
        }
    }
    drawCoarse = false;
    replaying = false;
}

glm::mat4 Renderer::bendNext(float jointY, float angle) {
    if (!bendLimbs || painted) return mat4(1.f);
    nextBend = glm::vec2(jointY, angle);
    return glm::translate(mat4(1.f), vec3(0, jointY, 0)) * glm::rotate(mat4(1.f), -angle, vec3(1, 0, 0)) * glm::translate(mat4(1.f), vec3(0, -jointY, 0));
}

void Renderer::drawMesh(int mesh, const mat4& model, vec4 tint) {
    const glm::vec2 bend = nextBend; nextBend = glm::vec2(0);
    const glm::vec2 flare = nextFlare; nextFlare = glm::vec2(0);
    if (!replaying && watching) { watched.push_back({ mesh, placed ? place * model : model }); return; }
    if (!replaying) { cmds.push_back({ 0, mesh, placed ? place * model : model, tint, bend, flare, drawCoarse, 0, 0 }); return; }
    if (painted && mesh >= 0 && mesh < (int)meshes.size() && meshes[mesh].paintedBody >= 0) {
        if (drawCoarse && meshes[mesh].lod >= 0 && meshes[meshes[mesh].lod].paintedBody >= 0) mesh = meshes[mesh].lod;
        painted->drawBody(meshes[mesh].paintedBody, model, tint);
        statTris += meshes[mesh].count / 3; frameTris += meshes[mesh].count / 3;
        return;
    }
    if (!painted && mesh >= 0 && mesh < (int)heldModels.size() && heldModels[mesh].skin >= 0) { drawRigid(heldModels[mesh].skin, model * heldModels[mesh].fit, tint); return; }
    if (mesh < 0 || mesh >= (int)meshes.size() || !meshes[mesh].vao) return;
    if (cur.variant & 2048) { drawMeshDepth(mesh, model); return; }   // cost experiment: geometry only, nothing shaded
    const mat4 before = taaActive ? prevModelFor(mesh, model) : model;
    float bendBefore = bend.y, flareBefore = flare.y;
    if (taaActive) {                               // the same matching as prevModelFor: n-th drawing of this mesh
        if ((size_t)mesh >= curBends.size()) curBends.resize(mesh + 1);
        size_t n = curBends[mesh].size();
        curBends[mesh].push_back(glm::vec2(bend.y, flare.y));
        if ((size_t)mesh < prevBends.size() && n < prevBends[mesh].size()) { bendBefore = prevBends[mesh][n].x; flareBefore = prevBends[mesh][n].y; }
    }
    if (drawCoarse && meshes[mesh].lod >= 0) mesh = meshes[mesh].lod;
    glUseProgram(progEntity);
    glUniform1f(U(progEntity, "uVoxelsPerMeter"), meshes[mesh].voxelsPerMeter);
    glUniformMatrix4fv(U(progEntity, "uModel"), 1, GL_FALSE, value_ptr(model));
    glUniformMatrix4fv(U(progEntity, "uPrevModel"), 1, GL_FALSE, value_ptr(before));
    glUniform4fv(U(progEntity, "uTint"), 1, value_ptr(tint));
    glUniform4f(U(progEntity, "uBend"), bend.x, bend.y, bend.x != 0.f ? std::fabs(bend.x) * 0.22f : 0.f, bendBefore);
    glUniform3f(U(progEntity, "uFlare"), flare.x, flare.y, flareBefore);
    glBindVertexArray(meshes[mesh].vao);
    glDrawElements(GL_TRIANGLES, meshes[mesh].count, GL_UNSIGNED_INT, nullptr);
    statTris += meshes[mesh].count / 3; frameTris += meshes[mesh].count / 3;
}

int Renderer::addSkinned(const SkinnedData& d) {
    Skin k;
    glGenVertexArrays(1, &k.vao); glBindVertexArray(k.vao);
    glGenBuffers(1, &k.vbo); glBindBuffer(GL_ARRAY_BUFFER, k.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(d.verts.size() * sizeof(SkinVertex)), d.verts.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &k.ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, k.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(d.indices.size() * 4), d.indices.data(), GL_STATIC_DRAW);
    const GLsizei st = sizeof(SkinVertex);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)offsetof(SkinVertex, pos));
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)offsetof(SkinVertex, normal));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)offsetof(SkinVertex, uv));
    glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_BYTE, st, (void*)offsetof(SkinVertex, joints));
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)offsetof(SkinVertex, weights));
    glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)offsetof(SkinVertex, ao));
    glBindVertexArray(0);
    k.count = (GLsizei)d.indices.size();
    for (int i = 0; i < SJ_COUNT; ++i) k.joint[i] = d.joint[i];
    k.palm[0] = d.palm[0]; k.palm[1] = d.palm[1];
    auto tex = [](const std::vector<uint8_t>& px, int w, int h, bool colour) -> GLuint {
        if (px.empty()) return 0;
        GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        return t;
    };
    glActiveTexture(GL_TEXTURE13);
    k.tex = tex(d.tex, d.texW, d.texH, true);
    k.mr = tex(d.mr, d.mrW, d.mrH, false);
    glActiveTexture(GL_TEXTURE0);
    if (!skinFree.empty()) { int i = skinFree.back(); skinFree.pop_back(); skins[i] = k; return i; }
    skins.push_back(k);
    return (int)skins.size() - 1;
}

void Renderer::freeSkinned(int skin) {
    if (skin < 0 || skin >= (int)skins.size() || !skins[skin].vao) return;
    for (DrawCmd& c : cmds) if (c.id == skin && c.kind == 1) c.id = -1;
    Skin& k = skins[skin];
    glDeleteVertexArrays(1, &k.vao); glDeleteBuffers(1, &k.vbo); glDeleteBuffers(1, &k.ibo);
    if (k.tex) glDeleteTextures(1, &k.tex);
    if (k.mr) glDeleteTextures(1, &k.mr);
    k = Skin();
    if ((size_t)skin < skinCur.size()) skinCur[skin].clear();
    if ((size_t)skin < skinPrev.size()) skinPrev[skin].clear();
    skinFree.push_back(skin);
}

void Renderer::drawSkinned(int skin, const mat4* bones, vec4 tint) {
    if (skin < 0 || skin >= (int)skins.size() || !progSkinned) return;
    if (!replaying) {
        if (watching) return;
        cmds.push_back({ 1, skin, mat4(1.f), tint, vec2(0), vec2(0), false, cmdBones.size(), (size_t)SJ_COUNT });
        for (int i = 0; i < SJ_COUNT; ++i) cmdBones.push_back(placed ? place * bones[i] : bones[i]);
        return;
    }
    const Skin& k = skins[skin];
    if (!k.vao) return;
    if ((size_t)skin >= skinCur.size()) skinCur.resize(skin + 1);
    const size_t n = skinCur[skin].size() / SJ_COUNT;
    skinCur[skin].insert(skinCur[skin].end(), bones, bones + SJ_COUNT);
    const mat4* before = bones;
    if (taaActive && (size_t)skin < skinPrev.size() && (n + 1) * SJ_COUNT <= skinPrev[skin].size()) {
        const mat4* pb = &skinPrev[skin][n * SJ_COUNT];
        vec3 d = vec3(pb[0][3]) - vec3(bones[0][3]);
        if (dot(d, d) < 4.f) before = pb;
    }
    glUseProgram(progSkinned);
    glUniformMatrix4fv(U(progSkinned, "uBones"), SJ_COUNT, GL_FALSE, value_ptr(bones[0]));
    glUniformMatrix4fv(U(progSkinned, "uPrevBones"), SJ_COUNT, GL_FALSE, value_ptr(before[0]));
    glUniform4fv(U(progSkinned, "uTint"), 1, value_ptr(tint));
    glUniform1f(U(progSkinned, "uHasMR"), k.mr ? 1.f : 0.f);
    glActiveTexture(GL_TEXTURE13); glBindTexture(GL_TEXTURE_2D, k.tex);
    glActiveTexture(GL_TEXTURE15); glBindTexture(GL_TEXTURE_2D, k.mr);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_CULL_FACE);                       // generated models have open shells (a tabard, a loincloth) seen from both sides
    glBindVertexArray(k.vao);
    glDrawElements(GL_TRIANGLES, k.count, GL_UNSIGNED_INT, nullptr);
    glEnable(GL_CULL_FACE);
    statTris += k.count / 3; frameTris += k.count / 3;
    glUseProgram(progEntity);
}

void Renderer::setMeshModel(int mesh, int skin, const mat4& fit) {
    if (mesh < 0) return;
    if ((size_t)mesh >= heldModels.size()) heldModels.resize(mesh + 1);
    heldModels[mesh].skin = skin; heldModels[mesh].fit = fit;
    if (mesh < (int)meshes.size() && meshes[mesh].lod >= 0) setMeshModel(meshes[mesh].lod, skin, fit);
}

void Renderer::drawRigid(int skin, const mat4& model, vec4 tint) {
    mat4 bones[SJ_COUNT];
    for (auto& b : bones) b = model;
    drawSkinned(skin, bones, tint);
}

void Renderer::warmMesh(int mesh) {
    if (mesh < 0 || mesh >= (int)meshes.size() || !meshes[mesh].vao) return;
    if (!replaying) { cmds.push_back({ 5, mesh, mat4(1.f), vec4(0), vec2(0), vec2(0), false, 0, 0 }); return; }
    mat4 none(0.f); none[3][3] = 1.f;
    glUseProgram(progEntity);
    glUniform1f(U(progEntity, "uVoxelsPerMeter"), meshes[mesh].voxelsPerMeter);
    glUniformMatrix4fv(U(progEntity, "uModel"), 1, GL_FALSE, value_ptr(none));
    glUniformMatrix4fv(U(progEntity, "uPrevModel"), 1, GL_FALSE, value_ptr(none));
    glUniform4fv(U(progEntity, "uTint"), 1, value_ptr(vec4(0)));
    glUniform4f(U(progEntity, "uBend"), 0, 0, 0, 0);
    glUniform3f(U(progEntity, "uFlare"), 0, 0, 0);
    glBindVertexArray(meshes[mesh].vao);
    glDrawElements(GL_TRIANGLES, meshes[mesh].count, GL_UNSIGNED_INT, nullptr);
}

void Renderer::drawMeshDepth(int mesh, const mat4& model) {
    if (mesh < 0 || mesh >= (int)meshes.size() || !meshes[mesh].vao || !progDepth) return;
    if (!replaying) { cmds.push_back({ 2, mesh, model, vec4(0), vec2(0), vec2(0), false, 0, 0 }); return; }
    glUseProgram(progDepth);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glUniformMatrix4fv(U(progDepth, "uModel"), 1, GL_FALSE, value_ptr(model));
    glBindVertexArray(meshes[mesh].vao);
    glDrawElements(GL_TRIANGLES, meshes[mesh].count, GL_UNSIGNED_INT, nullptr);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void Renderer::drawParticles(const std::vector<ParticleInst>& parts) {
    if (parts.empty()) return;
    if (!replaying) { cmds.push_back({ 3, 0, mat4(1.f), vec4(0), vec2(0), vec2(0), false, cmdParts.size(), parts.size() }); cmdParts.insert(cmdParts.end(), parts.begin(), parts.end()); return; }
    glUseProgram(progParticle);
    glBindVertexArray(cubeVao);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(parts.size() * sizeof(ParticleInst)), parts.data(), GL_STREAM_DRAW);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 36, (GLsizei)parts.size());
}

void Renderer::drawTrail(const std::vector<TrailVert>& v, vec3 color) {
    if (v.empty() || !progTrail) return;
    if (!replaying) { cmds.push_back({ 6, 0, mat4(1.f), vec4(color, 0), vec2(0), vec2(0), false, cmdTrail.size(), v.size() }); cmdTrail.insert(cmdTrail.end(), v.begin(), v.end()); return; }
    glUseProgram(progTrail);
    glUniformMatrix4fv(U(progTrail, "uViewProj"), 1, GL_FALSE, value_ptr(viewProj));
    glUniform3fv(U(progTrail, "uTrailColor"), 1, value_ptr(color));
    glBindVertexArray(trailVao);
    glBindBuffer(GL_ARRAY_BUFFER, trailVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v.size() * sizeof(TrailVert)), v.data(), GL_STREAM_DRAW);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);      // as the rain is drawn
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisablei(GL_BLEND, 1);
    glColorMaski(1, GL_FALSE, GL_FALSE, GL_TRUE, GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)v.size());
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

void Renderer::drawRain() {
    if (cur.rain <= 0.01f || !progRain) return;
    if (!replaying) { cmds.push_back({ 4, 0, mat4(1.f), vec4(0), vec2(0), vec2(0), false, 0, 0 }); return; }
    glUseProgram(progRain);
    glUniformMatrix4fv(U(progRain, "uViewProj"), 1, GL_FALSE, value_ptr(viewProj));
    glUniform3fv(U(progRain, "uCamPos"), 1, value_ptr(cur.camPos));
    const float slant = 1.5f + 7.f * cur.wind;
    glUniform3f(U(progRain, "uFall"), cur.windDir.x * slant, -9.5f, cur.windDir.y * slant);
    glUniform1f(U(progRain, "uTime"), cur.time);
    const int drops = (int)(cur.rain * (float)rainDrops);
    glUniform1f(U(progRain, "uCount"), (float)drops);
    glUniform1f(U(progRain, "uPixel"), 2.f / (cur.proj[1][1] * (float)renderH));
    glUniform3fv(U(progRain, "uRainColor"), 1, value_ptr(cur.horizonColor * 1.5f + cur.skyColor * 0.4f + vec3(0.01f)));
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_3D, lightTex);
    glUniform1i(U(progRain, "uLight"), 6);
    glUniform3f(U(progRain, "uLightMin"), (float)cur.lightMin.x, (float)cur.lightMin.y, (float)cur.lightMin.z);
    glUniform3f(U(progRain, "uLightMax"), (float)cur.lightMax.x, (float)cur.lightMax.y, (float)cur.lightMax.z);
    glUniform3f(U(progRain, "uLightDim"), (float)lightDim.x, (float)lightDim.y, (float)lightDim.z);
    glUniform1f(U(progRain, "uLightDeep"), cur.lightDeep);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);      // (alpha of the picture is kept: it tells the screen pass what mirrors)
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(vaoEmpty);
    glDisablei(GL_BLEND, 1);
    glColorMaski(1, GL_FALSE, GL_FALSE, GL_TRUE, GL_FALSE);        // streaks leave the motion of what is behind them alone and only mark the pixel
    glDrawArrays(GL_TRIANGLES, 0, drops * 6);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

void Renderer::endFrame(int fbW, int fbH) {
    drawScene();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    GLuint drawn = colorTex;
    if ((softShade || mirrors) && !painted && progScreen && screenTex) {
        glBindFramebuffer(GL_FRAMEBUFFER, screenFbo);
        glViewport(0, 0, renderW, renderH);
        glUseProgram(progScreen);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, depthTex);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, colorTex);
        glUniform1i(U(progScreen, "uColor"), 0); glUniform1i(U(progScreen, "uDepth"), 1);
        glUniformMatrix4fv(U(progScreen, "uInvViewProj"), 1, GL_FALSE, value_ptr(screenInv));
        glUniformMatrix4fv(U(progScreen, "uViewProj"), 1, GL_FALSE, value_ptr(screenRel));
        glUniform2f(U(progScreen, "uTexel"), 1.f / (float)renderW, 1.f / (float)renderH);
        glUniform1f(U(progScreen, "uFocal"), cur.proj[1][1]);
        glUniform1f(U(progScreen, "uAspect"), (float)renderW / (float)renderH);
        glUniform1f(U(progScreen, "uTime"), taaActive ? cur.time : 0.f);
        glUniform1f(U(progScreen, "uAO"), softShade ? 1.f : 0.f);
        glUniform1f(U(progScreen, "uMirror"), mirrors ? 1.f : 0.f);
        glBindVertexArray(vaoEmpty);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        drawn = screenTex;
    }
    GLuint scene = drawn;
    int sceneW = renderW, sceneH = renderH;
    if (taaActive) {
        int dst = 1 - histCur;
        glBindFramebuffer(GL_FRAMEBUFFER, histFbo[dst]);
        glViewport(0, 0, outW, outH);
        glUseProgram(progTaa);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, drawn);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, velTex);
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, histTex[histCur]);
        glUniform1i(U(progTaa, "uCur"), 0); glUniform1i(U(progTaa, "uVel"), 1); glUniform1i(U(progTaa, "uHist"), 3);
        glUniform1f(U(progTaa, "uParallax"), camTravel * cur.proj[1][1] * 0.5f * (float)outH);
        glClear(GL_COLOR_BUFFER_BIT);
        glUniform2f(U(progTaa, "uInSize"), (float)renderW, (float)renderH);
        glUniform2f(U(progTaa, "uOutSize"), (float)outW, (float)outH);
        glUniform2f(U(progTaa, "uJitter"), jitter.x, jitter.y);
        glUniform1f(U(progTaa, "uReset"), historyValid ? 0.f : 1.f);
        glUniform1f(U(progTaa, "uBlend"), taaBlend);
        glBindVertexArray(vaoEmpty);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glActiveTexture(GL_TEXTURE0);
        histCur = dst; historyValid = true;
        prevViewProj = viewProjNJ; prevCam = cur.camPos;
        prevProjRot = nextProjRot; prevCamD = glm::dvec3(cur.camPos);
        scene = histTex[histCur]; sceneW = outW; sceneH = outH;
    }
    const bool glow = bloom > 0.f && !painted && progBloom && bloomTex[0];
    if (glow) {
        glUseProgram(progBloom);
        glUniform1i(U(progBloom, "uSrc"), 0);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(vaoEmpty);
        for (int i = 0; i < kBloomLevels; ++i) {       // down: what is brighter than white, smaller and smaller
            glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo[i]);
            glViewport(0, 0, bloomW[i], bloomH[i]);
            glClear(GL_COLOR_BUFFER_BIT);
            glBindTexture(GL_TEXTURE_2D, i == 0 ? scene : bloomTex[i - 1]);
            const float sw = (float)(i == 0 ? sceneW : bloomW[i - 1]), sh = (float)(i == 0 ? sceneH : bloomH[i - 1]);
            glUniform2f(U(progBloom, "uOff"), 1.f / sw, 1.f / sh);
            glUniform1f(U(progBloom, "uExposure"), i == 0 ? cur.exposure : 1.f);
            glUniform1f(U(progBloom, "uThreshold"), i == 0 ? 1.0f : 0.f);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glUniform1f(U(progBloom, "uExposure"), 1.f);
        glUniform1f(U(progBloom, "uThreshold"), 0.f);
        for (int i = kBloomLevels - 2; i >= 0; --i) {  // up: each size spread over the one above
            glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo[i]);
            glViewport(0, 0, bloomW[i], bloomH[i]);
            glBindTexture(GL_TEXTURE_2D, bloomTex[i + 1]);
            glUniform2f(U(progBloom, "uOff"), 0.5f / (float)bloomW[i + 1], 0.5f / (float)bloomH[i + 1]);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_BLEND);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbW, fbH);
    if (painted) painted->post(cur, viewProj, colorTex, depthTex, renderW, renderH, fbW, fbH, vaoEmpty);
    else {
        glUseProgram(progPost);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, scene);
        glUniform1i(U(progPost, "uScene"), 0);
        glUniform2f(U(progPost, "uTexel"), 1.f / (float)sceneW, 1.f / (float)sceneH);
        glUniform1f(U(progPost, "uSharpen"), taaActive ? sharpen : 0.f);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, bloomTex[0]);
        glUniform1i(U(progPost, "uBloomTex"), 1);
        glUniform1f(U(progPost, "uBloom"), glow ? bloom / (float)kBloomLevels : 0.f);
        glActiveTexture(GL_TEXTURE0);
        glUniform1f(U(progPost, "uExposure"), cur.exposure);
        glUniform1f(U(progPost, "uDamage"), cur.damage);
        glUniform1f(U(progPost, "uMood"), cur.mood);
        glBindVertexArray(vaoEmpty);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glEndQuery(GL_TIME_ELAPSED);
    ++queryFrame;
    lastTris = frameTris; frameTris = 0;
    if (queryFrame % 20 == 0 && getenv("VX_UPLOADS")) {
        static double t0 = 0, r0 = 0, n0 = 0; static int f0 = 0;
        int n = std::max(statFrames - f0, 1);
        printf("[gpu] world %.2f ms, rasterized %.2f ms, %.0f triangles per frame\n", (statTraceMs - t0) / n, (statRestMs - r0) / n, (statTris - n0) / 20.0);
        fflush(stdout); t0 = statTraceMs; r0 = statRestMs; n0 = statTris; f0 = statFrames;
    }
}

// ---------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------
void Renderer::hudRect(float x, float y, float w, float h, vec4 c) {
    float v[] = { x, y, c.r, c.g, c.b, c.a,  x + w, y, c.r, c.g, c.b, c.a,  x + w, y + h, c.r, c.g, c.b, c.a,
                  x, y, c.r, c.g, c.b, c.a,  x + w, y + h, c.r, c.g, c.b, c.a,  x, y + h, c.r, c.g, c.b, c.a };
    hudVerts.insert(hudVerts.end(), v, v + 36);
}

void Renderer::hudTri(vec2 a, vec2 b, vec2 c, vec4 col) {
    float v[] = { a.x, a.y, col.r, col.g, col.b, col.a,  b.x, b.y, col.r, col.g, col.b, col.a,  c.x, c.y, col.r, col.g, col.b, col.a };
    hudVerts.insert(hudVerts.end(), v, v + 18);
}

int Renderer::hudTexture(int id, int w, int h, const uint8_t* rgba, bool smooth) {
    if (id < 0 || id >= (int)hudTex.size()) { GLuint t = 0; glGenTextures(1, &t); hudTex.push_back(t); id = (int)hudTex.size() - 1; }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hudTex[(size_t)id]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}

void Renderer::hudImage(int tex, float x, float y, float w, float h, vec2 uv0, vec2 uv1, vec4 tint) {
    if (tex < 0 || tex >= (int)hudTex.size()) return;
    hudImgs.push_back({ hudVerts.size(), tex, vec4(x, y, w, h), vec4(uv0, uv1), tint });
}

static const uint8_t* glyph(char ch) {
    struct G { char c; uint8_t r[7]; };
    static const G table[] = {
        {'0',{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}}, {'1',{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}}, {'2',{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}},
        {'3',{0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}}, {'4',{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}}, {'5',{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
        {'6',{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}}, {'7',{0x1F,0x01,0x02,0x04,0x08,0x08,0x08}}, {'8',{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}},
        {'9',{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
        {'A',{0x0E,0x11,0x11,0x11,0x1F,0x11,0x11}}, {'B',{0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}}, {'C',{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}},
        {'D',{0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}}, {'E',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}}, {'F',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
        {'G',{0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}}, {'H',{0x11,0x11,0x11,0x1F,0x11,0x11,0x11}}, {'I',{0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}},
        {'J',{0x07,0x02,0x02,0x02,0x02,0x12,0x0C}}, {'K',{0x11,0x12,0x14,0x18,0x14,0x12,0x11}}, {'L',{0x10,0x10,0x10,0x10,0x10,0x10,0x1F}},
        {'M',{0x11,0x1B,0x15,0x15,0x11,0x11,0x11}}, {'N',{0x11,0x11,0x19,0x15,0x13,0x11,0x11}}, {'O',{0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}},
        {'P',{0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}}, {'Q',{0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}}, {'R',{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
        {'S',{0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}}, {'T',{0x1F,0x04,0x04,0x04,0x04,0x04,0x04}}, {'U',{0x11,0x11,0x11,0x11,0x11,0x11,0x0E}},
        {'V',{0x11,0x11,0x11,0x11,0x11,0x0A,0x04}}, {'W',{0x11,0x11,0x11,0x15,0x15,0x15,0x0A}}, {'X',{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
        {'Y',{0x11,0x11,0x11,0x0A,0x04,0x04,0x04}}, {'Z',{0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}},
        {'.',{0,0,0,0,0,0x0C,0x0C}}, {',',{0,0,0,0,0x0C,0x04,0x08}}, {':',{0,0x0C,0x0C,0,0x0C,0x0C,0}}, {'-',{0,0,0,0x1F,0,0,0}},
        {'+',{0,0x04,0x04,0x1F,0x04,0x04,0}}, {'/',{0x01,0x01,0x02,0x04,0x08,0x10,0x10}}, {'%',{0x18,0x19,0x02,0x04,0x08,0x13,0x03}},
        {'(',{0x02,0x04,0x08,0x08,0x08,0x04,0x02}}, {')',{0x08,0x04,0x02,0x02,0x02,0x04,0x08}}, {'!',{0x04,0x04,0x04,0x04,0x04,0,0x04}},
        {'=',{0,0,0x1F,0,0x1F,0,0}}, {'[',{0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}}, {']',{0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}},
        {'\'',{0x04,0x04,0x08,0,0,0,0}}, {'>',{0x08,0x04,0x02,0x01,0x02,0x04,0x08}}, {'<',{0x02,0x04,0x08,0x10,0x08,0x04,0x02}},
        {'?',{0x0E,0x11,0x01,0x02,0x04,0,0x04}}, {'_',{0,0,0,0,0,0,0x1F}}, {'*',{0,0x04,0x15,0x0E,0x15,0x04,0}},
    };
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    for (const G& g : table) if (g.c == ch) return g.r;
    return nullptr;
}

void Renderer::hudText(float x, float y, float s, const std::string& str, vec4 color, bool shadow) {
    if (shadow) hudText(x + s, y + s, s, str, vec4(0, 0, 0, color.a * 0.7f), false);
    float cx = x;
    for (char ch : str) {
        const uint8_t* g = glyph(ch);
        if (g) {
            for (int r = 0; r < 7; ++r) {
                // merge horizontal runs into one quad
                int c = 0;
                while (c < 5) {
                    if (g[r] & (0x10 >> c)) {
                        int e = c;
                        while (e < 5 && (g[r] & (0x10 >> e))) ++e;
                        hudRect(cx + c * s, y + r * s, (e - c) * s, s, color);
                        c = e;
                    } else ++c;
                }
            }
        }
        cx += 6 * s;
    }
}

void Renderer::flushHud(int fbW, int fbH) {
    if (hudVerts.empty() && hudImgs.empty()) return;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbW, fbH);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const size_t have = hudVerts.size();
    if (hudVerts.size() < 36) hudVerts.resize(36, 0.f);      // the buffer is never empty while its arrays are enabled
    glBindVertexArray(hudVao);
    glBindBuffer(GL_ARRAY_BUFFER, hudVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(hudVerts.size() * 4), hudVerts.data(), GL_STREAM_DRAW);
    // rectangles and text up to each picture, the picture, and so on: everything lies over what was drawn before it
    size_t from = 0;
    auto flat = [&](size_t to) {
        if (to <= from) return;
        glUseProgram(progHud);
        glUniform2f(U(progHud, "uScreen"), (float)fbW, (float)fbH);
        glDrawArrays(GL_TRIANGLES, (GLint)(from / 6), (GLsizei)((to - from) / 6));
        from = to;
    };
    for (const HudImg& im : hudImgs) {
        flat(im.at);
        glUseProgram(progHudTex);
        glUniform2f(U(progHudTex, "uScreen"), (float)fbW, (float)fbH);
        glUniform4fv(U(progHudTex, "uRect"), 1, &im.rect.x);
        glUniform4fv(U(progHudTex, "uUv"), 1, &im.uv.x);
        glUniform4fv(U(progHudTex, "uTint"), 1, &im.tint.x);
        glUniform1i(U(progHudTex, "uTex"), 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, hudTex[(size_t)im.tex]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    flat(have);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    hudVerts.clear(); hudImgs.clear();
}

// ---------------------------------------------------------------------------
// PNG screenshot (stored deflate, no external library)
// ---------------------------------------------------------------------------
static uint32_t crc32(const uint8_t* d, size_t n, uint32_t crc = 0) {
    static uint32_t table[256]; static bool init = false;
    if (!init) { for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; table[i] = c; } init = true; }
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ d[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

bool Renderer::screenshot(const std::string& path, int w, int h) {
    std::vector<uint8_t> px((size_t)w * h * 3);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    std::vector<uint8_t> raw;
    raw.reserve((size_t)(w * 3 + 1) * h);
    for (int y = h - 1; y >= 0; --y) { raw.push_back(0); raw.insert(raw.end(), px.begin() + (size_t)y * w * 3, px.begin() + (size_t)(y + 1) * w * 3); }
    std::vector<uint8_t> z = { 0x78, 0x01 };
    uint32_t a = 1, b = 0;
    for (size_t off = 0; off < raw.size();) {
        size_t n = std::min<size_t>(65535, raw.size() - off);
        z.push_back(off + n == raw.size() ? 1 : 0);
        z.push_back(n & 255); z.push_back((n >> 8) & 255); z.push_back(~n & 255); z.push_back((~n >> 8) & 255);
        z.insert(z.end(), raw.begin() + off, raw.begin() + off + n);
        for (size_t i = 0; i < n; ++i) { a = (a + raw[off + i]) % 65521; b = (b + a) % 65521; }
        off += n;
    }
    uint32_t ad = (b << 16) | a;
    for (int i = 3; i >= 0; --i) z.push_back((ad >> (i * 8)) & 255);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    auto be = [](uint32_t v, uint8_t* o) { o[0] = v >> 24; o[1] = (v >> 16) & 255; o[2] = (v >> 8) & 255; o[3] = v & 255; };
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        uint8_t len[4]; be((uint32_t)data.size(), len);
        fwrite(len, 1, 4, f);
        std::vector<uint8_t> td(type, type + 4);
        td.insert(td.end(), data.begin(), data.end());
        fwrite(td.data(), 1, td.size(), f);
        uint8_t c[4]; be(crc32(td.data(), td.size()), c);
        fwrite(c, 1, 4, f);
    };
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    fwrite(sig, 1, 8, f);
    std::vector<uint8_t> ihdr(13);
    be((uint32_t)w, &ihdr[0]); be((uint32_t)h, &ihdr[4]);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    chunk("IHDR", ihdr); chunk("IDAT", z); chunk("IEND", {});
    fclose(f);
    return true;
}
