#pragma once
// A character as one textured mesh with a skeleton (a .glb made by tools/characters/rig.py), instead of voxel parts.
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <cstdint>

enum SkinJoint { SJ_PELVIS, SJ_TORSO, SJ_HEAD, SJ_UPPERARM_L, SJ_FOREARM_L, SJ_UPPERARM_R, SJ_FOREARM_R,
                 SJ_THIGH_L, SJ_SHIN_L, SJ_THIGH_R, SJ_SHIN_R,
                 SJ_HAND_L, SJ_FINGERS_L, SJ_HAND_R, SJ_FINGERS_R, SJ_COUNT };

// ao[0]: how much of the sky above its surface the model itself leaves open there (255 = all), found once when it is read
struct SkinVertex { float pos[3]; float normal[3]; float uv[2]; uint8_t joints[4]; uint8_t weights[4]; uint8_t ao[4]; };

struct SkinnedData {
    std::vector<SkinVertex> verts;
    std::vector<uint32_t> indices;
    glm::vec3 joint[SJ_COUNT];              // where each joint turns, in the model's space (1 unit tall, feet at -0.5, +z front, +x its left)
    glm::vec3 palm[2] = { glm::vec3(0), glm::vec3(0) };   // which way the left and right palm face (zero = not found)
    glm::vec3 lo, hi;                       // the box the model fills
    bool rigid = false;                     // no skeleton in the file: a thing held or carried, moved as one piece
    int texW = 0, texH = 0, mrW = 0, mrH = 0;
    std::vector<uint8_t> tex, mr;           // base colour (RGBA) and metal/roughness (RGBA: g roughness, b metal), may be empty
};

extern std::string g_assetDir;              // where assets/ was found ("" = not found)
std::string findAssetDir(const char* argv0);
bool loadSkinned(const std::string& path, SkinnedData& out);
