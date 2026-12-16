#include "render/SkinnedModel.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_inverse.hpp>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

std::string g_assetDir;

std::string findAssetDir(const char* argv0) {
    std::vector<std::string> c;
    std::string exe = argv0 ? argv0 : "";
    size_t slash = exe.find_last_of("/\\");
    if (slash != std::string::npos) { c.push_back(exe.substr(0, slash) + "/assets"); c.push_back(exe.substr(0, slash) + "/../assets"); }
    c.push_back("assets");
#ifdef VE_SOURCE_ASSET_DIR
    c.push_back(VE_SOURCE_ASSET_DIR);
#endif
    for (auto& d : c) { FILE* f = fopen((d + "/characters/knight.glb").c_str(), "rb"); if (f) { fclose(f); return d; } }
    return "";
}

static bool image(const cgltf_texture* t, std::vector<uint8_t>& out, int& w, int& h) {
    if (!t || !t->image || !t->image->buffer_view) return false;
    const cgltf_buffer_view* bv = t->image->buffer_view;
    int n = 0;
    stbi_uc* px = stbi_load_from_memory((const stbi_uc*)bv->buffer->data + bv->offset, (int)bv->size, &w, &h, &n, 4);
    if (!px) return false;
    out.assign(px, px + (size_t)w * h * 4);
    stbi_image_free(px);
    return true;
}

bool loadSkinned(const std::string& path, SkinnedData& out) {
    static const char* kNames[SJ_COUNT] = { "pelvis", "torso", "head", "upperarm.L", "forearm.L", "upperarm.R", "forearm.R", "thigh.L", "shin.L", "thigh.R", "shin.R" };
    cgltf_options opt = {};
    cgltf_data* g = nullptr;
    if (cgltf_parse_file(&opt, path.c_str(), &g) != cgltf_result_success) return false;
    bool ok = false;
    do {
        if (cgltf_load_buffers(&opt, g, path.c_str()) != cgltf_result_success) break;
        if (g->meshes_count < 1 || g->meshes[0].primitives_count < 1 || g->skins_count < 1) break;
        const cgltf_primitive& pr = g->meshes[0].primitives[0];
        const cgltf_skin& sk = g->skins[0];
        const cgltf_accessor *aP = nullptr, *aN = nullptr, *aT = nullptr, *aJ = nullptr, *aW = nullptr;
        for (size_t i = 0; i < pr.attributes_count; ++i) {
            const cgltf_attribute& a = pr.attributes[i];
            if (a.type == cgltf_attribute_type_position) aP = a.data;
            else if (a.type == cgltf_attribute_type_normal) aN = a.data;
            else if (a.type == cgltf_attribute_type_texcoord && a.index == 0) aT = a.data;
            else if (a.type == cgltf_attribute_type_joints && a.index == 0) aJ = a.data;
            else if (a.type == cgltf_attribute_type_weights && a.index == 0) aW = a.data;
        }
        if (!aP || !aN || !aT || !aJ || !aW || !pr.indices || !sk.inverse_bind_matrices) break;
        // the file's joints, by name, to ours
        std::vector<int> map(sk.joints_count, 0);
        bool found[SJ_COUNT] = {};
        for (size_t j = 0; j < sk.joints_count; ++j) {
            const char* nm = sk.joints[j]->name ? sk.joints[j]->name : "";
            for (int k = 0; k < SJ_COUNT; ++k) if (!strcmp(nm, kNames[k])) {
                map[j] = k; found[k] = true;
                float m[16];
                cgltf_accessor_read_float(sk.inverse_bind_matrices, j, m, 16);
                out.joint[k] = glm::vec3(glm::inverse(glm::make_mat4(m))[3]);
            }
        }
        bool all = true;
        for (bool f : found) all = all && f;
        if (!all) break;
        out.verts.resize(aP->count);
        for (size_t i = 0; i < aP->count; ++i) {
            SkinVertex& v = out.verts[i];
            float w[4] = { 0, 0, 0, 0 };
            cgltf_uint j[4] = { 0, 0, 0, 0 };
            cgltf_accessor_read_float(aP, i, v.pos, 3);
            cgltf_accessor_read_float(aN, i, v.normal, 3);
            cgltf_accessor_read_float(aT, i, v.uv, 2);
            cgltf_accessor_read_uint(aJ, i, j, 4);
            cgltf_accessor_read_float(aW, i, w, 4);
            float sum = w[0] + w[1] + w[2] + w[3];
            if (sum < 1e-5f) { w[0] = 1; sum = 1; }
            int left = 255;
            for (int k = 0; k < 4; ++k) {
                v.joints[k] = (uint8_t)(j[k] < sk.joints_count ? map[j[k]] : 0);
                int q = k == 3 ? left : std::min(left, (int)(w[k] / sum * 255.f + 0.5f));
                if (k == 3 && w[3] <= 0) { q = 0; v.weights[0] = (uint8_t)(v.weights[0] + left); }
                v.weights[k] = (uint8_t)q; left -= q;
            }
        }
        // The middle of each hand: of what the forearm carries, the last stretch beyond the wrist.
        for (int sd = 0; sd < 2; ++sd) {
            const int fa = sd ? SJ_FOREARM_R : SJ_FOREARM_L;
            glm::vec3 mid(0); int cnt = 0;
            for (auto& v : out.verts) if (v.joints[0] == fa && v.weights[0] > 200) { mid += glm::vec3(v.pos[0], v.pos[1], v.pos[2]); ++cnt; }
            out.palm[sd] = out.joint[fa];
            if (!cnt) continue;
            const glm::vec3 ax = glm::normalize(mid / (float)cnt - out.joint[fa]);
            float far = 0;
            for (auto& v : out.verts) if (v.joints[0] == fa && v.weights[0] > 200) far = std::max(far, glm::dot(glm::vec3(v.pos[0], v.pos[1], v.pos[2]) - out.joint[fa], ax));
            glm::vec3 sum(0); int n = 0;
            for (auto& v : out.verts) if (v.joints[0] == fa && v.weights[0] > 200) {
                const glm::vec3 q(v.pos[0], v.pos[1], v.pos[2]);
                const float t = glm::dot(q - out.joint[fa], ax) / far;
                if (t > 0.62f && t < 0.86f) { sum += q; ++n; }          // past the wrist, short of the fingers
            }
            if (n) out.palm[sd] = sum / (float)n;
        }
        out.indices.resize(pr.indices->count);
        for (size_t i = 0; i < pr.indices->count; ++i) out.indices[i] = (uint32_t)cgltf_accessor_read_index(pr.indices, i);
        if (pr.material && pr.material->has_pbr_metallic_roughness) {
            image(pr.material->pbr_metallic_roughness.base_color_texture.texture, out.tex, out.texW, out.texH);
            image(pr.material->pbr_metallic_roughness.metallic_roughness_texture.texture, out.mr, out.mrW, out.mrH);
        }
        ok = !out.tex.empty();
    } while (false);
    cgltf_free(g);
    return ok;
}
