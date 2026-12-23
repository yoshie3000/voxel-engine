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
    MF_METAL = 16,    // (not water) polished or worked metal: mirrors the sky and glints in the sun
    MF_SOFT = 32,     // (not water) skin, fur, cloth: light wraps around it a little
    MF_WATER = 8,     // liquid: not collidable, drawn with moving ripples; bits 4-6 hold the flow direction (45 degree steps)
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
    // castle, river and second detail pass
    Water0, Water1, Water2, Water3, Water4, Water5, Water6, Water7,     // one per flow direction
    CastleStone, CastleStoneDark, CastleStoneLight, Mortar, Cobble, CobbleDark, RoofTile, RoofTileDark, WindowGlow,
    Plank, PlankDark, Hay, HayDark, Reed, ReedHead, LilyPad, LilyFlower, Mud, Sand,
    BatFur, BatFurDark, BatWing, BatWingDark, Birch, BirchMark, Blossom, Ivy, Ember, Thatch, Rope, Tongue, Brass,
    // heroes, dungeon and the southern lands
    ClothPurple, ClothPurpleDark, ClothGreen, ClothGreenDark, HairRed, HairRedDark, Linen, LinenDark, ArcaneGlow, HolyGlow,
    DungeonStone, DungeonStoneDark, DungeonStoneLight, DungeonMortar, DungeonFloor, DungeonFloorDark, RuneGlow, Slime, Blood,
    Heather, HeatherDark, Peat, MarshGrass, StandingStone, StandingStoneDark,
    Ash, AshDark, Charcoal,
    // towers, the mountain and the dwarven city
    DwarfStone, DwarfStoneDark, DwarfStoneLight, DwarfJoint, Basalt, BasaltDark, Lava, LavaCrust, Snow, Copper, Verdigris, MageStone, MageStoneDark,
    // the bestiary: hides, scales, shells and stranger things
    FurBrown, FurBrownDark, FurGrey, FurGreyDark, FurTan, FurTanDark, FurBlack, FurWhite,
    ScaleGreen, ScaleGreenDark, ScaleRed, ScaleRedDark, ScaleSea, ScaleSeaDark,
    SkinGrey, SkinGreyDark, SkinPale, SkinPaleDark, SkinRusset, SkinRussetDark, SkinViolet, SkinVioletDark,
    Chitin, ChitinDark, ChitinRust, ChitinRustDark, WaspYellow, OozeGrey, OozeGreyDark, ShadowStuff, WispGlow, Feather, FeatherDark,
    // the gothic look: black timber frames, grimy plaster, slate, stained glass
    Timber, TimberLight, Plaster, PlasterDark, PlasterOchre, PlasterRed, PlasterGrey, Slate, SlateDark, SlateLight,
    GlassAmber, GlassRed, GlassBlue, GlassDark,
    Waterfall,
    Count
};
}

struct Material {
    glm::vec3 albedo;     // linear
    float variation;      // per-voxel brightness jitter
    glm::vec3 emissive;   // linear, HDR
    uint8_t flags;
    float gloss = 0;      // 0 matt .. 1 polished: how sharply the dry surface throws back sun, sky and lamps (the ray tracer's sheen)
};

const std::array<Material, 256>& materials();
// The look of the world: 1 = gothic (the default: colder, darker, weathered colours), 0 = the bright colours of
// the earlier versions. Must be chosen before the first call of materials().
void setMaterialLook(int look);
int materialLook();
inline bool matPlaster(uint8_t m) { return m >= Mat::Plaster && m <= Mat::PlasterGrey; }
// How a material answers the wind: 0 not at all, 1 rooted (grass, reeds, heather: the two voxels nearest the
// ground stay put), 2 hanging (leaves, needles, blossom: the whole spray moves).
inline int matSway(uint8_t m) {
    using namespace Mat;
    if ((m >= Grass0 && m <= FlowerWhite) || m == Fern || m == FernLight || m == Reed || m == ReedHead || m == Heather || m == HeatherDark || m == MarshGrass) return 1;
    if ((m >= Leaf0 && m <= Needle1) || m == Blossom || m == Fruit) return 2;
    return 0;
}
// The shape a foliage voxel is drawn with near the camera (shaders/common.glsl, shapeHit): -1 a plain cube,
// 0-2 a piece of a blade (wide, middling, thin: grass narrows upward band by band), 3 a tilted plate (a leaf).
// The lowest band of grass and fruit stay cubes; a flower head is a plate (a petal) too.
inline int matShape(uint8_t m) {
    using namespace Mat;
    if (m == Grass1) return 0;
    if (m == Grass2 || m == MarshGrass) return 1;
    if (m == Grass3 || m == GrassDry || m == Reed) return 2;
    if ((m >= Leaf0 && m <= Needle1) || (m >= FlowerRed && m <= FlowerWhite) || m == Blossom || m == Fern || m == FernLight || m == Heather || m == HeatherDark) return 3;
    return -1;
}
inline bool matWater(uint8_t m) { return m >= Mat::Water0 && m <= Mat::Water7; }
inline bool matSolid(uint8_t m) { return m != 0 && (materials()[m].flags & MF_SOLID); }
