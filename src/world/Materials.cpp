#include "world/Materials.h"
#include <cmath>

static glm::vec3 srgb(uint32_t hex) {
    auto c = [](float v) { v /= 255.f; return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return { c((float)((hex >> 16) & 255)), c((float)((hex >> 8) & 255)), c((float)(hex & 255)) };
}

static int gLook = 1;
void setMaterialLook(int look) { gLook = look; }
int materialLook() { return gLook; }

// The gothic look. The land keeps its materials and only their colours change: everything that grows or is
// built is pulled toward grey, darkened and cooled a little, and a few things are repainted outright (old
// thatch, oxblood tiles, soot-dark stone, tarnished metal on buildings). Heroes, creatures, flames and
// everything that glows keep their colours, so that they stand out against the gloom.
static void gothic(std::array<Material, 256>& m) {
    using namespace Mat;
    auto set = [&](uint8_t id, uint32_t hex) { m[id].albedo = srgb(hex); };
    auto mute = [&](uint8_t a, uint8_t b, float keep, float gain, glm::vec3 tint) {
        for (int i = a; i <= b; ++i) {
            if (m[i].flags & MF_EMISSIVE) continue;
            glm::vec3 c = m[i].albedo;
            float l = glm::dot(c, glm::vec3(0.2126f, 0.7152f, 0.0722f));
            m[i].albedo = glm::mix(glm::vec3(l), c, keep) * gain * tint;
        }
    };
    const glm::vec3 cold(0.96f, 1.0f, 1.05f), sere(1.04f, 1.0f, 0.90f);
    mute(Stone, Clay, 0.65f, 0.68f, cold);                      // rock and earth
    mute(Grass0, GrassDry, 0.50f, 0.46f, sere);                 // grass: sere, olive
    mute(FlowerRed, FlowerWhite, 0.55f, 0.5f, glm::vec3(1));
    mute(Bark, Wood, 0.75f, 0.78f, glm::vec3(1));
    mute(Leaf0, Needle1, 0.60f, 0.60f, glm::vec3(0.98f, 1.0f, 1.03f));   // foliage: deep, almost black-green
    mute(CaveRock, LimestoneDark, 0.80f, 0.85f, cold);
    mute(Lichen, Lichen, 0.6f, 0.8f, glm::vec3(1)); mute(Fern, FernLight, 0.66f, 0.72f, glm::vec3(1));
    mute(Pebble, LeafLitter, 0.75f, 0.8f, glm::vec3(1));
    mute(CastleStone, CobbleDark, 0.65f, 0.58f, cold);          // built stone: soot and rain
    mute(Plank, PlankDark, 0.70f, 0.72f, glm::vec3(1));
    mute(Hay, HayDark, 0.60f, 0.78f, glm::vec3(1));
    mute(Reed, LilyPad, 0.66f, 0.76f, glm::vec3(1)); mute(Mud, Sand, 0.7f, 0.8f, cold);
    mute(Birch, BirchMark, 0.8f, 0.85f, cold); mute(Blossom, Ivy, 0.6f, 0.72f, glm::vec3(1));
    mute(Heather, StandingStoneDark, 0.36f, 0.56f, cold);       // the moor
    mute(DungeonStone, DungeonFloorDark, 0.85f, 0.88f, cold);
    mute(DwarfStone, DwarfJoint, 0.85f, 0.9f, glm::vec3(1)); mute(Basalt, BasaltDark, 0.9f, 0.9f, glm::vec3(1));
    mute(MageStone, MageStoneDark, 0.8f, 0.85f, cold);
    set(LeafAutumn, 0x6e4a1c);                                  // rust, not gold
    set(Thatch, 0x6f6348); set(HayDark, 0x57492f);              // old, rain-grey thatch
    set(RoofTile, 0x5e2c25); set(RoofTileDark, 0x40201c);       // oxblood
    set(Mortar, 0x3a3835); set(Rope, 0x8a7a58);
    set(WindowGlow, 0xe8a850); m[WindowGlow].emissive = glm::vec3(1.5f, 0.72f, 0.17f);     // candle light, deeper amber
    for (int i = 0; i < 8; ++i) m[Water0 + i].albedo = srgb(0x23434c);                     // steel-dark water
}

static std::array<Material, 256> build() {
    std::array<Material, 256> m{};
    for (auto& x : m) x = { glm::vec3(1, 0, 1), 0.f, glm::vec3(0), MF_SOLID };
    auto def = [&](uint8_t id, uint32_t hex, float var, uint8_t flags = MF_SOLID, glm::vec3 em = glm::vec3(0)) {
        m[id] = { srgb(hex), var, em, (uint8_t)(flags | (em != glm::vec3(0) ? MF_EMISSIVE : 0)) };
    };
    using namespace Mat;
    m[Air] = { glm::vec3(0), 0, glm::vec3(0), 0 };
    def(Stone, 0x7d7a74, 0.10f); def(StoneDark, 0x6a6660, 0.10f); def(StoneLight, 0x8d887f, 0.08f);
    def(Dirt, 0x6b4a2f, 0.12f); def(DirtDark, 0x4e3522, 0.12f); def(Soil, 0x5a4a2a, 0.15f);
    def(Litter, 0x7a5a32, 0.20f); def(Path, 0x8b7355, 0.12f); def(Gravel, 0x8a857c, 0.18f);
    def(Moss, 0x4f6b2a, 0.15f); def(Clay, 0xa0805a, 0.08f);
    def(Grass0, 0x2f4a17, 0.12f, MF_FOLIAGE); def(Grass1, 0x44661f, 0.12f, MF_FOLIAGE);
    def(Grass2, 0x4f7a26, 0.12f, MF_FOLIAGE); def(Grass3, 0x69902f, 0.10f, MF_FOLIAGE);
    def(GrassDry, 0x858040, 0.12f, MF_FOLIAGE);
    def(FlowerRed, 0xc8262a, 0.08f, MF_FOLIAGE); def(FlowerYellow, 0xe8c22a, 0.08f, MF_FOLIAGE);
    def(FlowerBlue, 0x5a6ad8, 0.08f, MF_FOLIAGE); def(FlowerWhite, 0xe8e6dc, 0.05f, MF_FOLIAGE);
    def(Bark, 0x5a4330, 0.14f); def(BarkDark, 0x3a2a1e, 0.12f); def(Wood, 0xa07a50, 0.08f);
    def(Leaf0, 0x2c5a1c, 0.16f, MF_FOLIAGE); def(Leaf1, 0x3d7224, 0.16f, MF_FOLIAGE);
    def(Leaf2, 0x568a2e, 0.14f, MF_FOLIAGE); def(LeafAutumn, 0x9a7a24, 0.18f, MF_FOLIAGE);
    def(Needle0, 0x1e3f22, 0.14f, MF_FOLIAGE); def(Needle1, 0x2b5530, 0.14f, MF_FOLIAGE);
    def(CaveRock, 0x5a5650, 0.12f); def(CaveRockDark, 0x494540, 0.12f); def(CaveWet, 0x3c4042, 0.10f);
    def(Limestone, 0xb8ad94, 0.08f); def(LimestoneDark, 0x8e826c, 0.08f);
    def(CrystalBlue, 0x4aa8ff, 0.10f, MF_SOLID, glm::vec3(0.08f, 0.32f, 0.95f));
    def(CrystalPurple, 0xb060ff, 0.10f, MF_SOLID, glm::vec3(0.55f, 0.15f, 0.95f));
    def(CrystalCore, 0xe0f0ff, 0.05f, MF_SOLID, glm::vec3(0.9f, 1.0f, 1.5f));
    def(TorchWood, 0x4a3420, 0.10f); def(Iron, 0x3a3a3e, 0.08f);
    def(Flame, 0xff9a30, 0.15f, MF_FOLIAGE, glm::vec3(6.0f, 2.4f, 0.5f));
    def(FlameCore, 0xfff0a0, 0.05f, MF_FOLIAGE, glm::vec3(10.f, 7.f, 2.5f));
    def(MushCap, 0xb02a20, 0.10f, MF_FOLIAGE); def(MushStem, 0xe0d8c0, 0.05f, MF_FOLIAGE);
    def(MushSpot, 0xf2efe6, 0.03f, MF_FOLIAGE);
    def(GlowShroom, 0x60e0c0, 0.10f, MF_FOLIAGE, glm::vec3(0.12f, 0.7f, 0.5f));
    def(Skin, 0xd8a47e, 0.04f); def(SkinDark, 0xa87452, 0.04f);
    def(Steel, 0xb4bac2, 0.06f); def(SteelDark, 0x6a7078, 0.06f); def(Chain, 0x8a9098, 0.22f);
    def(Leather, 0x7a4a26, 0.08f); def(LeatherDark, 0x4a2c16, 0.08f);
    def(ClothRed, 0x8a1c1c, 0.08f); def(ClothBlue, 0x1e3a7a, 0.08f); def(Gold, 0xd8a838, 0.05f);
    def(GoblinSkin, 0x6a8a32, 0.07f); def(GoblinDark, 0x4a6224, 0.07f);
    def(EyeGlow, 0xffe040, 0.0f, MF_SOLID, glm::vec3(4.f, 3.f, 0.5f));
    def(EyeRed, 0xff3020, 0.0f, MF_SOLID, glm::vec3(5.f, 0.6f, 0.3f));
    def(Bone, 0xd8d0b8, 0.06f); def(BoneDark, 0xa49a80, 0.06f);
    def(BowWood, 0x8a5a2a, 0.06f); def(String, 0xe0dcc8, 0.0f); def(Hair, 0x4a3020, 0.08f);
    def(Black, 0x101010, 0.0f); def(White, 0xeeeeee, 0.0f);
    def(TrollSkin, 0x6c7660, 0.07f); def(TrollDark, 0x48503e, 0.07f);
    def(FireCore, 0xfff4c0, 0.05f, MF_FOLIAGE, glm::vec3(12.f, 9.f, 4.f));
    def(FireOuter, 0xff6a10, 0.15f, MF_FOLIAGE, glm::vec3(8.f, 2.5f, 0.4f));
    def(ArrowFletch, 0xe8e8e0, 0.04f); def(Rust, 0x8a4a2a, 0.12f);
    def(SteelLight, 0xd8dde4, 0.04f); def(GoldDark, 0x9a7420, 0.05f);
    def(ClothRedDark, 0x5a1010, 0.08f); def(ClothBlueDark, 0x122450, 0.08f);
    def(Gem, 0xff3050, 0.0f, MF_SOLID, glm::vec3(2.2f, 0.25f, 0.4f));
    def(WoodRing, 0x86623c, 0.06f); def(Lichen, 0xa9a85a, 0.14f);
    def(Fruit, 0xc0281c, 0.06f, MF_FOLIAGE);
    def(Fern, 0x2a6428, 0.14f, MF_FOLIAGE); def(FernLight, 0x4c8c34, 0.14f, MF_FOLIAGE);
    def(Cobweb, 0xd4d4d0, 0.05f, MF_FOLIAGE);
    def(Ore, 0xd0a040, 0.20f, MF_SOLID, glm::vec3(0.10f, 0.07f, 0.02f));
    def(Pebble, 0x9a968c, 0.20f); def(LeafLitter, 0x8a5a26, 0.22f);
    for (int i = 0; i < 8; ++i) m[Water0 + i] = { srgb(0x2a5a66), 0.f, glm::vec3(0), (uint8_t)(MF_WATER | (i << 4)) };
    def(CastleStone, 0x8f8a80, 0.07f); def(CastleStoneDark, 0x77726a, 0.07f); def(CastleStoneLight, 0xa39d90, 0.06f);
    def(Mortar, 0x5c5850, 0.06f); def(Cobble, 0x86817a, 0.12f); def(CobbleDark, 0x625e58, 0.10f);
    def(RoofTile, 0x8a3a2a, 0.10f); def(RoofTileDark, 0x6a2a20, 0.10f);
    def(WindowGlow, 0xffc860, 0.05f, MF_SOLID, glm::vec3(2.6f, 1.5f, 0.5f));
    def(Plank, 0x8a6a42, 0.08f); def(PlankDark, 0x5e4630, 0.08f);
    def(Hay, 0xc8a84a, 0.16f, MF_FOLIAGE); def(HayDark, 0x9a7c34, 0.16f, MF_FOLIAGE);
    def(Reed, 0x6a8a3a, 0.14f, MF_FOLIAGE); def(ReedHead, 0x5a3a22, 0.08f, MF_FOLIAGE);
    def(LilyPad, 0x3a7a34, 0.10f, MF_FOLIAGE); def(LilyFlower, 0xf0d8e4, 0.04f, MF_FOLIAGE);
    def(Mud, 0x4a3c2a, 0.10f); def(Sand, 0xb8a47a, 0.10f);
    def(BatFur, 0x3a2e2a, 0.10f); def(BatFurDark, 0x221a18, 0.08f); def(BatWing, 0x4a3232, 0.06f); def(BatWingDark, 0x2c1e20, 0.06f);
    def(Birch, 0xd8d4c4, 0.06f); def(BirchMark, 0x3a3630, 0.08f);
    def(Blossom, 0xf0b4c8, 0.10f, MF_FOLIAGE); def(Ivy, 0x2e5e26, 0.16f, MF_FOLIAGE);
    def(Ember, 0xff5a18, 0.2f, MF_SOLID, glm::vec3(3.0f, 0.8f, 0.15f));
    def(Thatch, 0xa88a48, 0.16f); def(Rope, 0xb09a6a, 0.08f); def(Tongue, 0xc04a5a, 0.04f); def(Brass, 0xc09a48, 0.06f);
    def(ClothPurple, 0x4a2a7a, 0.08f); def(ClothPurpleDark, 0x2e1850, 0.08f);
    def(ClothGreen, 0x2e5a34, 0.08f); def(ClothGreenDark, 0x1c3a22, 0.08f);
    def(HairRed, 0xa8421c, 0.10f); def(HairRedDark, 0x74280e, 0.10f);
    def(Linen, 0xe4e0d2, 0.04f); def(LinenDark, 0xb4b0a0, 0.05f);
    def(ArcaneGlow, 0x70c8ff, 0.05f, MF_SOLID, glm::vec3(0.5f, 1.6f, 3.2f));
    def(HolyGlow, 0xfff0b0, 0.03f, MF_SOLID, glm::vec3(3.0f, 2.3f, 0.9f));
    def(DungeonStone, 0x6a6862, 0.08f); def(DungeonStoneDark, 0x4e4c48, 0.08f); def(DungeonStoneLight, 0x848078, 0.07f);
    def(DungeonMortar, 0x34322e, 0.06f); def(DungeonFloor, 0x5c5a56, 0.09f); def(DungeonFloorDark, 0x42403c, 0.09f);
    def(RuneGlow, 0x50ffc0, 0.05f, MF_SOLID, glm::vec3(0.15f, 1.3f, 0.8f));
    def(Slime, 0x5a8a2a, 0.12f); def(Blood, 0x5a1410, 0.10f);
    def(Heather, 0x8a5a9a, 0.16f, MF_FOLIAGE); def(HeatherDark, 0x5e4470, 0.14f, MF_FOLIAGE);
    def(Peat, 0x2e241a, 0.10f); def(MarshGrass, 0x7a8a40, 0.16f, MF_FOLIAGE);
    def(StandingStone, 0x7c8078, 0.10f); def(StandingStoneDark, 0x5c605a, 0.10f);
    def(Ash, 0x8c8a84, 0.14f); def(AshDark, 0x4c4a46, 0.14f); def(Charcoal, 0x1a1816, 0.20f);
    def(DwarfStone, 0x616a78, 0.06f); def(DwarfStoneDark, 0x424956, 0.06f); def(DwarfStoneLight, 0x8490a0, 0.05f);
    def(DwarfJoint, 0x262a32, 0.05f); def(Basalt, 0x33312f, 0.10f); def(BasaltDark, 0x211f1e, 0.10f);
    def(Lava, 0xff8a28, 0.25f, MF_SOLID, glm::vec3(5.5f, 1.7f, 0.25f));
    def(LavaCrust, 0x5a1c0a, 0.25f, MF_SOLID, glm::vec3(0.9f, 0.16f, 0.02f));
    def(Snow, 0xeef2f8, 0.04f); def(Copper, 0xb8703e, 0.06f); def(Verdigris, 0x4e9c88, 0.10f);
    def(MageStone, 0x6c6480, 0.07f); def(MageStoneDark, 0x4a4460, 0.07f);
    def(FurBrown, 0x6a4a2c, 0.14f); def(FurBrownDark, 0x3e2a18, 0.12f); def(FurGrey, 0x77746e, 0.14f); def(FurGreyDark, 0x45433f, 0.12f);
    def(FurTan, 0xb89460, 0.12f); def(FurTanDark, 0x8a6a3c, 0.12f); def(FurBlack, 0x1c1a1e, 0.14f); def(FurWhite, 0xe2ddd0, 0.08f);
    def(ScaleGreen, 0x4a7a3a, 0.14f); def(ScaleGreenDark, 0x2c4c26, 0.12f); def(ScaleRed, 0xa83a22, 0.12f); def(ScaleRedDark, 0x6a2014, 0.12f);
    def(ScaleSea, 0x3a8a7a, 0.12f); def(ScaleSeaDark, 0x1f5650, 0.12f);
    def(SkinGrey, 0x7c8088, 0.08f); def(SkinGreyDark, 0x4e525a, 0.08f); def(SkinPale, 0x9aa890, 0.10f); def(SkinPaleDark, 0x5e6a58, 0.10f);
    def(SkinRusset, 0xa0522c, 0.08f); def(SkinRussetDark, 0x6c3418, 0.08f); def(SkinViolet, 0x7a4a9a, 0.10f); def(SkinVioletDark, 0x4a2a66, 0.10f);
    def(Chitin, 0x2a2622, 0.10f); def(ChitinDark, 0x141210, 0.08f); def(ChitinRust, 0x8a4a22, 0.12f); def(ChitinRustDark, 0x552a12, 0.10f);
    def(WaspYellow, 0xe0b020, 0.08f); def(OozeGrey, 0x74787a, 0.05f); def(OozeGreyDark, 0x54585c, 0.05f);
    def(ShadowStuff, 0x08080c, 0.03f);
    def(WispGlow, 0xc8f0ff, 0.04f, MF_SOLID, glm::vec3(1.2f, 2.6f, 3.4f));
    def(Feather, 0xe8e4d8, 0.08f); def(FeatherDark, 0x4a3a2e, 0.12f);
    def(Timber, 0x3b2e25, 0.10f); def(TimberLight, 0x4c3c30, 0.10f);
    def(Plaster, 0xa39b88, 0.05f); def(PlasterDark, 0x736c5e, 0.07f); def(PlasterOchre, 0x8c7648, 0.06f);
    def(PlasterRed, 0x643028, 0.06f); def(PlasterGrey, 0x7c7f7d, 0.05f);
    def(Slate, 0x3b4149, 0.08f); def(SlateDark, 0x2a2e35, 0.08f); def(SlateLight, 0x4e5660, 0.07f);
    def(GlassAmber, 0xd89a40, 0.04f, MF_SOLID, glm::vec3(1.5f, 0.8f, 0.22f));
    def(GlassRed, 0xa02820, 0.04f, MF_SOLID, glm::vec3(1.3f, 0.16f, 0.1f));
    def(GlassBlue, 0x2a48a0, 0.04f, MF_SOLID, glm::vec3(0.14f, 0.35f, 1.3f));
    def(GlassDark, 0x1a1c20, 0.03f);
    def(Waterfall, 0xb8dcec, 0.18f, MF_SOLID, glm::vec3(0.10f, 0.26f, 0.42f));
    {
        using namespace Mat;
        for (uint8_t id : { Steel, SteelDark, SteelLight, Iron, Gold, GoldDark, Chain, Brass }) m[id].flags |= MF_METAL;
        for (int id = 0; id < 256; ++id) {
            const bool soft = (id >= Skin && id <= SkinDark) || id == Leather || id == LeatherDark || (id >= ClothRed && id <= ClothBlue) || id == GoblinSkin || id == GoblinDark
                || id == Hair || id == TrollSkin || id == TrollDark || id == ClothRedDark || id == ClothBlueDark || (id >= BatFur && id <= BatWingDark)
                || (id >= ClothPurple && id <= LinenDark) || (id >= FurBrown && id <= FurWhite) || (id >= SkinGrey && id <= SkinVioletDark);
            if (soft && !(m[id].flags & MF_WATER)) m[id].flags |= MF_SOFT;
        }
    }
    {   // How smooth things are when dry. Worn paving, slate and glazed tiles shine at a slant; waxy leaves glint;
        // plaster, earth, bark and cloth stay matt.
        using namespace Mat;
        auto gl = [&](std::initializer_list<uint8_t> ids, float g) { for (uint8_t id : ids) m[id].gloss = g; };
        gl({ Stone, StoneDark, StoneLight, Gravel, Pebble, StandingStone, StandingStoneDark, Limestone, LimestoneDark, CaveRock, CaveRockDark }, 0.14f);
        gl({ CastleStone, CastleStoneDark, CastleStoneLight, DungeonStone, DungeonStoneDark, DungeonStoneLight, MageStone, MageStoneDark }, 0.18f);
        gl({ Cobble, CobbleDark, DungeonFloor, DungeonFloorDark, Path }, 0.30f);
        gl({ DwarfStone, DwarfStoneDark, DwarfStoneLight, Basalt, BasaltDark, LavaCrust }, 0.38f);
        gl({ Slate, SlateDark, SlateLight }, 0.45f);
        gl({ RoofTile, RoofTileDark }, 0.32f);
        gl({ Leaf0, Leaf1, Leaf2, Ivy, LilyPad, Fern, FernLight }, 0.34f);
        gl({ LeafAutumn, Needle0, Needle1, Grass0, Grass1, Grass2, Grass3, MarshGrass, Reed }, 0.20f);
        gl({ Plank, PlankDark, Wood, Timber, TimberLight, Bone, BoneDark, Snow }, 0.16f);
        gl({ CaveWet, Mud, Slime, Blood, Ore }, 0.60f);
        gl({ CrystalBlue, CrystalPurple, Gem, GlassDark, GlassAmber, GlassRed, GlassBlue, WindowGlow }, 0.85f);
    }
    if (gLook == 1) gothic(m);
    return m;
}

const std::array<Material, 256>& materials() {
    static const std::array<Material, 256> table = build();
    return table;
}
