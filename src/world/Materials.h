#pragma once
// Global material palette. A voxel is one byte: its material id. 0 = air.
// Colors are authored in sRGB and converted to linear for the GPU.
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

enum MatFlags : uint8_t {
    MF_SOLID   = 1,  // blocks characters and projectiles
    MF_FOLIAGE = 2,  // soft: grass, leaves (rays still hit it)
    MF_EMISSIVE = 4,
};

namespace Mat {
enum : uint8_t {
    Air = 0,
    // terrain
    Stone, StoneDark, StoneLight, Dirt, DirtDark, Soil, Litter, Path, Gravel, Moss, Clay,
    // grass and flowers
    Grass0, Grass1, Grass2, Grass3, GrassDry, FlowerRed, FlowerYellow, FlowerBlue, FlowerWhite,
    // trees
    Bark, BarkDark, Wood, Leaf0, Leaf1, Leaf2, LeafAutumn, Needle0, Needle1,
    // cave
    CaveRock, CaveRockDark, CaveWet, Limestone, LimestoneDark, CrystalBlue, CrystalPurple, CrystalCore,
    TorchWood, Flame, FlameCore, Iron, MushCap, MushStem, MushSpot, GlowShroom,
    // characters / items
    Skin, SkinDark, Steel, SteelDark, Leather, LeatherDark, ClothRed, ClothBlue, Gold,
    GoblinSkin, GoblinDark, EyeGlow, EyeRed, Bone, BoneDark, BowWood, String, Hair, Black, White,
    TrollSkin, TrollDark, FireCore, FireOuter, ArrowFletch, Rust, Chain,
    // detail pass (appended so ids stored in world caches stay valid)
    SteelLight, GoldDark, ClothRedDark, ClothBlueDark, Gem, WoodRing, Lichen, Fruit, Fern, FernLight, Cobweb, Ore, Pebble, LeafLitter,
    Count
};
}

struct Material {
    glm::vec3 albedo;     // linear
    float variation;      // per-voxel brightness jitter
    glm::vec3 emissive;   // linear, HDR
    uint8_t flags;
};

const std::array<Material, 256>& materials();
inline bool matSolid(uint8_t m) { return m != 0 && (materials()[m].flags & MF_SOLID); }
