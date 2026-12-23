#include "game/Bestiary.h"
#include <cctype>
#include <cstring>

namespace rpg {

namespace {
const uint8_t W = H_WILD, C = H_CAVE, D = H_DUNGEON, T = H_TOWER, Y = H_CITY;
// Kinds the game had before this table existed (ActorKind in Game.h).
const uint8_t AL_L = LAWFUL, AL_N = NEUTRAL, AL_C = CHAOTIC;
const int8_t kGoblin = 1, kSkeleton = 2, kBat = 4;

// Statistics follow the rules; the last three columns of the numbers are attacks per round and flat damage
// added to the first and to the second attack. The second attack is what a K_BOW, K_THROW, K_BOLT, K_SPIT,
// K_FIREBLAST or K_DEATHTOUCH creature uses for that trick; for the others it is a weapon it sometimes swaps to.
//  name                 LV  HP  AC   attack       second        S   D   C   I   W  Ch   undead rg  tr% n  +  +     body       touch      DC  trick        DC pace traits                          where        group  kind  alignment, nature
const Creature kCreatures[] = {
    // ---- level 1 ----
    { "ACOLYTE",        { 1,  4, 12,   1, 1, 6,    0, 0, 0,   {  1, -1,  0, -1,  2,  0 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_MEND,      11, 2, TR_PEACEFUL,                    D | T | W,     2, -1, AL_L, N_PEOPLE },
    { "APPRENTICE",     { 1,  3, 11,   1, 1, 4,    2, 1, 4,   { -1,  1, -1,  2,  0,  0 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOLT,      11, 2, 0,                              D | T,         2, -1, AL_N, N_PEOPLE },
    { "BADGER",         { 1,  5, 11,   2, 1, 4,    0, 0, 0,   {  2,  0,  1, -3,  1, -2 }, false, 0, 20, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_RAGE,       0, 2, TR_SMALL,                       W | C,         2, -1, AL_N, N_BEAST },
    { "BANDIT",         { 1,  4, 13,   1, 1, 4,    0, 1, 4,   {  1,  0,  0, -1,  0, -1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOW,        0, 2, TR_AMBUSH,                      W | C | D | T, 3, -1, AL_C, N_PEOPLE },
    { "BEASTMAN",       { 1,  5, 12,   2, 1, 6,    0, 0, 0,   {  2,  1,  1, -2,  1, -1 }, false, 0, 50, 1, 1, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, 0,                              W | C,         3, -1, AL_C, N_PEOPLE },
    { "GIANT CENTIPEDE",{ 1,  4, 11,   1, 1, 4,    0, 0, 0,   { -3,  1,  0, -4, -3, -4 }, false, 0, 20, 1, 0, 0 }, B_SERPENT, T_PARALYZE, 12, K_NONE,       0, 2, TR_CLIMB | TR_SMALL,            C | D | Y,     3, -1, AL_N, N_VERMIN },
    { "DARKMANTLE",     { 1,  4, 13,   3, 1, 4,    0, 0, 0,   { -2,  3,  0, -3,  0, -3 }, false, 0, 20, 1, 0, 0 }, B_WINGED,  T_NONE,     0, K_DARKNESS,   0, 2, TR_FLY,                         C | D | Y,     3, -1, AL_N, N_BEAST },
    { "FAIRY",          { 1,  4, 13,   3, 0, 0,    0, 0, 0,   { -2,  3,  0,  1,  0,  1 }, false, 0, 50, 1, 1, 0 }, B_BIPED,   T_SLEEP,   12, K_NONE,       0, 2, TR_FLY | TR_PEACEFUL | TR_SMALL, W,            3, -1, AL_N, N_GENTLE },
    { "GOBLIN",         { 1,  5, 11,   0, 1, 4,    0, 0, 0,   {  0,  1,  1, -1, -1, -2 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, 0,                              W | C | D | T | Y, 4, kGoblin, AL_C, N_PEOPLE },
    { "GUARD",          { 1,  4, 15,   1, 1, 6,    1, 1, 8,   {  1,  0,  0,  0,  1,  0 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_PEACEFUL,                    T | W,         2, -1, AL_L, N_PEOPLE },
    { "MASTIFF",        { 1,  4, 11,   1, 1, 6,    0, 0, 0,   {  1,  1,  0, -2,  1, -2 }, false, 0, 20, 1, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 2, 0,                              W | T | D,     3, -1, AL_N, N_BEAST },
    { "ORC",            { 1,  4, 15,   2, 1, 8,    0, 0, 0,   {  2,  0,  0, -1,  0, -1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_RAGE,       0, 2, 0,                              W | C | D | Y, 3, -1, AL_C, N_PEOPLE },
    { "PEASANT",        { 1,  4, 10,   0, 1, 4,    0, 0, 0,   {  0,  0,  0,  0,  0,  0 }, false, 0, 30, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_PEACEFUL,                    W,             2, -1, AL_L, N_PEOPLE },
    { "PIRATE",         { 1,  4, 12,   1, 1, 6,    1, 1, 4,   {  1,  1,  0,  0,  0,  0 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_THROW,      0, 2, TR_SWIM,                        W | C,         3, -1, AL_C, N_PEOPLE },
    { "GIANT RAT",      { 1,  5, 11,   1, 1, 4,    0, 0, 0,   { -2,  1,  1, -2,  1, -2 }, false, 0, 20, 1, 0, 0 }, B_QUAD,    T_DISEASE, 12, K_NONE,       0, 2, TR_SMALL,                       D | C | Y | T, 4, -1, AL_N, N_VERMIN },
    { "COBRA",          { 1,  4, 12,   2, 0, 0,    0, 0, 0,   { -3,  2,  0, -3,  0, -3 }, false, 0, 20, 1, 1, 0 }, B_SERPENT, T_VENOM,   18, K_NONE,       0, 2, TR_SMALL,                       W | D | C,     2, -1, AL_N, N_BEAST },
    { "STINGBAT",       { 1,  4, 12,   2, 1, 4,    0, 0, 0,   { -2,  2,  0, -2,  0, -2 }, false, 0, 20, 1, 0, 0 }, B_WINGED,  T_LATCH,    9, K_NONE,       0, 2, TR_FLY | TR_SMALL,              C | W | D,     4, -1, AL_N, N_BEAST },
    { "THUG",           { 1,  4, 13,   1, 1, 6,    0, 0, 0,   {  1,  0,  0, -1,  1, -1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, 0,                              D | T | W | Y, 3, -1, AL_C, N_PEOPLE },
    { "VULTURE",        { 1,  5, 10,   1, 1, 4,    0, 0, 0,   {  1,  0,  1, -3,  1, -3 }, false, 0, 20, 1, 0, 0 }, B_WINGED,  T_NONE,     0, K_NONE,       0, 2, TR_FLY,                         W,             3, -1, AL_N, N_BEAST },
    // ---- level 2 ----
    { "ANIMATED ARMOR", { 2, 11, 15,   3, 1, 8,    0, 0, 0,   {  3, -1,  2, -1,  1,  0 }, false, 0, 30, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_STATUE,                      T | D | Y,     2, -1, AL_C, N_GUARDIAN },
    { "APE",            { 2, 10, 12,   2, 1, 6,    2, 1, 4,   {  2,  2,  1, -2,  1,  0 }, false, 0, 20, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_THROW,      0, 2, TR_CLIMB,                       W | C,         2, -1, AL_N, N_BEAST },
    { "GIANT BAT",      { 2,  9, 12,   2, 1, 6,    0, 0, 0,   { -1,  2,  0, -3,  1, -3 }, false, 0, 50, 1, 0, 0 }, B_WINGED,  T_NONE,     0, K_NONE,       0, 2, TR_FLY,                         C | D | W | T | Y, 3, kBat, AL_N, N_BEAST },
    { "BERSERKER",      { 2, 10, 12,   2, 1, 10,   2, 1, 6,   {  2,  1,  1,  0,  1,  0 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_RAGE,       0, 2, 0,                              W | C | D,     2, -1, AL_N, N_PEOPLE },
    { "CAMEL",          { 2, 12, 10,   3, 1, 6,    0, 1, 4,   {  3,  0,  3, -2,  1, -3 }, false, 0,  0, 1, 0, 0 }, B_QUAD,    T_NONE,     0, K_SPIT,       0, 4, TR_PEACEFUL,                    W,             2, -1, AL_N, N_GENTLE },
    { "CULTIST",        { 2,  9, 14,   1, 1, 8,    2, 2, 4,   {  1, -1,  0, -1,  2,  0 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_DEATHTOUCH, 12, 2, 0,                              D | T | C,     3, -1, AL_C, N_PEOPLE },
    { "DEEP ONE",       { 2, 10, 13,   2, 1, 6,    0, 0, 0,   {  2,  1,  1, -2,  0, -2 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_SWIM,                        C | D | Y,     2, -1, AL_C, N_PEOPLE },
    { "DRETCH",         { 2, 11, 12,   2, 1, 6,    0, 0, 0,   {  2,  0,  2, -2, -1, -3 }, false, 0, 30, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_GAS,       12, 2, 0,                              D | Y,         2, -1, AL_C, N_FIEND },
    { "IMP",            { 2,  9, 13,   3, 1, 4,    0, 0, 0,   { -2,  3,  0,  1,  0,  2 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_SLEEP,   12, K_NONE,       0, 2, TR_FLY | TR_FIREPROOF | TR_SMALL, D | T | Y,   2, -1, AL_C, N_FIEND },
    { "DROW",           { 2,  9, 16,   1, 1, 8,    3, 1, 4,   {  0,  3,  0,  1,  1,  1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_SLEEP,   15, K_THROW,      0, 2, 0,                              C | Y | D,     2, -1, AL_C, N_PEOPLE },
    { "DUERGAR",        { 2, 12, 15,   2, 1, 6,    0, 0, 0,   {  2,  0,  3,  0, -1, -1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_ENLARGE,    0, 2, 0,                              Y | C | D,     3, -1, AL_C, N_PEOPLE },
    { "GIANT DUNG BEETLE", { 2, 10, 13, 1, 1, 4,   0, 0, 0,   {  1, -1,  1, -3, -1, -3 }, false, 0, 20, 1, 0, 0 }, B_CRAWLER, T_KNOCK,    9, K_NONE,       0, 2, 0,                              W | C | D,     2, -1, AL_N, N_VERMIN },
    { "ELF",            { 2,  9, 13,   1, 1, 8,    3, 1, 8,   {  0,  3,  0,  1,  1,  1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOW,        0, 2, TR_PEACEFUL,                    W | T,         2, -1, AL_L, N_PEOPLE },
    { "GIANT FROG",     { 2, 10, 12,   2, 1, 6,    0, 0, 0,   {  2,  2,  1, -3,  0, -3 }, false, 0, 20, 1, 0, 0 }, B_QUAD,    T_NONE,     0, K_TONGUE,    12, 2, TR_SWIM,                        W | C,         2, -1, AL_N, N_BEAST },
    { "GHOUL",          { 2, 11, 11,   2, 1, 6,    0, 0, 0,   {  2,  1,  2, -3, -1,  0 }, true,  0, 50, 1, 0, 0 }, B_BIPED,   T_PARALYZE, 12, K_NONE,       0, 2, 0,                              D | C | Y,     3, -1, AL_C, N_UNDEAD },
    { "GNOLL",          { 2, 10, 12,   1, 1, 6,    1, 1, 8,   {  1,  1,  1, -1,  0, -1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOW,        0, 2, 0,                              W | C | D,     3, -1, AL_C, N_PEOPLE },
    { "GRAY OOZE",      { 2,  9, 11,   2, 1, 6,    0, 0, 0,   {  1,  1,  0, -4, -3, -4 }, false, 0, 30, 1, 0, 0 }, B_BLOB,    T_NONE,     0, K_NONE,       0, 2, TR_CLIMB | TR_FIREPROOF,        D | C | Y,     2, -1, AL_N, N_MINDLESS },
    { "HOBGOBLIN",      { 2, 10, 15,   3, 1, 8,    0, 1, 8,   {  3,  0,  1,  2,  1,  1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOW,        0, 2, TR_PHALANX,                     D | C | T | Y, 3, -1, AL_C, N_PEOPLE },
    { "HORSE",          { 2, 11, 11,   3, 1, 6,    0, 0, 0,   {  3,  1,  2, -3,  1, -2 }, false, 0,  0, 1, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 4, TR_PEACEFUL,                    W,             3, -1, AL_N, N_GENTLE },
    { "GIANT LEECH",    { 2, 10,  9,   1, 1, 4,    0, 0, 0,   {  1, -1,  1, -3, -1, -3 }, false, 0, 20, 1, 0, 0 }, B_SERPENT, T_LATCH,   12, K_NONE,       0, 2, TR_SWIM | TR_SMALL,             W | C | D,     3, -1, AL_N, N_VERMIN },
    { "LIZARDFOLK",     { 2, 11, 14,   2, 1, 6,    0, 0, 0,   {  1,  1,  2, -1,  1, -2 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_SWIM,                        W | C,         3, -1, AL_C, N_PEOPLE },
    { "MERFOLK",        { 2,  9, 11,   2, 1, 6,    0, 0, 0,   {  1,  1,  0,  0,  1,  1 }, false, 0, 50, 1, 0, 0 }, B_FISH,    T_NONE,     0, K_NONE,       0, 2, TR_AQUATIC | TR_PEACEFUL,       W | C | Y,     2, -1, AL_L, N_PEOPLE },
    { "DIRE RAT",       { 2, 10, 12,   2, 1, 6,    0, 0, 0,   {  1,  2,  1, -2,  1, -2 }, false, 0, 30, 1, 0, 0 }, B_QUAD,    T_DISEASE, 12, K_NONE,       0, 2, 0,                              D | C | Y | T, 3, -1, AL_N, N_VERMIN },
    { "ROT FLOWER",     { 2, 10,  9,   1, 1, 4,    0, 0, 0,   {  1, -3,  1, -4, -3, -4 }, false, 0, 30, 1, 0, 0 }, B_PLANT,   T_SLEEP,   12, K_NONE,       0, 0, TR_ROOTED,                      W | C,         2, -1, AL_N, N_MINDLESS },
    { "SAHUAGIN",       { 2,  9, 14,   1, 1, 6,    0, 0, 0,   {  1,  1,  0, -1,  0, -1 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_SWIM,                        W | C | Y,     3, -1, AL_C, N_PEOPLE },
    { "SKELETON",       { 2, 11, 13,   1, 1, 6,    0, 1, 4,   {  1,  0,  2, -2,  0, -1 }, true,  0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOW,        0, 2, 0,                              D | C | T | Y | W, 3, kSkeleton, AL_C, N_UNDEAD },
    { "SOLDIER",        { 2, 10, 15,   2, 1, 8,    1, 1, 6,   {  1,  0,  1,  0,  0,  0 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOW,        0, 2, TR_PEACEFUL,                    T | W,         2, -1, AL_L, N_PEOPLE },
    { "SPIDER SWARM",   { 2,  9, 13,   3, 1, 4,    0, 0, 0,   { -1,  3,  0, -3,  1, -3 }, false, 0, 20, 1, 0, 0 }, B_SWARM,   T_PARALYZE, 12, K_NONE,       0, 2, TR_CLIMB,                       C | D | T | Y, 1, -1, AL_N, N_VERMIN },
    { "VELOCIRAPTOR",   { 2, 10, 13,   3, 1, 6,    0, 0, 0,   { -1,  3,  1, -2,  1, -3 }, false, 0, 20, 1, 0, 0 }, B_BIRD,    T_NONE,     0, K_NONE,       0, 4, TR_AMBUSH,                      W | C,         3, -1, AL_N, N_BEAST },
    { "VIOLET FUNGUS",  { 2,  9,  7,   0, 1, 4,    0, 0, 0,   { -3, -2,  0, -4, -3, -4 }, false, 0, 30, 2, 0, 0 }, B_PLANT,   T_NONE,     0, K_NONE,       0, 1, 0,                              C | D | Y,     3, -1, AL_N, N_MINDLESS },
    { "GIANT WASP",     { 2,  9, 13,   3, 1, 6,    0, 0, 0,   {  1,  3,  0, -3,  0, -3 }, false, 0, 20, 1, 0, 0 }, B_WINGED,  T_VENOM,    9, K_NONE,       0, 2, TR_FLY,                         W | C,         2, -1, AL_N, N_VERMIN },
    { "WILL-O'-WISP",   { 2, 10, 13,   3, 1, 4,    0, 0, 0,   { -3,  3,  1, -1, -1, -2 }, false, 0, 30, 1, 0, 0 }, B_ORB,     T_DRAIN,    0, K_NONE,       0, 2, TR_FLY,                         W | C | D,     2, -1, AL_C, N_FIEND },
    { "WOLF",           { 2, 10, 12,   2, 1, 6,    0, 0, 0,   {  2,  2,  1, -2,  1,  0 }, false, 0, 20, 1, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 4, TR_PACK,                        W | C,         3, -1, AL_N, N_BEAST },
    { "ZOMBIE",         { 2, 11,  8,   2, 1, 6,    0, 0, 0,   {  2, -2,  2, -2, -2, -3 }, true,  0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_RELENTLESS,                  D | C | Y | T, 4, -1, AL_C, N_UNDEAD },
    // ---- level 3 ----
    { "SERAPH",         { 3, 14, 14,   3, 1, 8,    0, 0, 0,   {  3,  1,  1,  2,  3,  3 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_FLY | TR_PEACEFUL,           T | W,         1, -1, AL_L, N_PEOPLE },
    { "ANKHEG",         { 3, 14, 14,   4, 1, 6,    4, 2, 6,   {  2,  2,  1, -2,  1, -2 }, false, 0, 30, 1, 0, 0 }, B_CRAWLER, T_NONE,     0, K_SPIT,       0, 2, 0,                              C | W | Y,     1, -1, AL_N, N_BEAST },
    { "AZER",           { 3, 15, 15,   3, 1, 10,   0, 1, 6,   {  3,  0,  2,  0,  0,  0 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_IGNITE,   0, K_BOW,        0, 2, TR_FIREPROOF | TR_PEACEFUL,     Y | C,         2, -1, AL_L, N_PEOPLE },
    { "BOAR",           { 3, 14, 12,   3, 1, 6,    0, 0, 0,   {  3,  0,  1, -2,  1, -2 }, false, 0, 20, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 2, 0,                              W,             2, -1, AL_N, N_BEAST },
    { "BUGBEAR",        { 3, 14, 13,   3, 1, 6,    0, 0, 0,   {  3,  0,  1, -1,  0, -2 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_AMBUSH,                      D | C | T | Y, 2, -1, AL_C, N_PEOPLE },
    { "CENTAUR",        { 3, 14, 12,   2, 1, 6,    1, 1, 8,   {  2,  1,  1,  0,  2,  1 }, false, 0, 50, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_BOW,        0, 4, TR_PEACEFUL,                    W,             2, -1, AL_N, N_GENTLE },
    { "COCKATRICE",     { 3, 14, 11,   1, 1, 4,    0, 0, 0,   { -2,  1,  1, -3,  1, -3 }, false, 0, 30, 1, 0, 0 }, B_BIRD,    T_PETRIFY, 12, K_NONE,       0, 2, 0,                              W | C | D,     2, -1, AL_N, N_BEAST },
    { "BARBED DEVIL",   { 3, 14, 13,   3, 1, 6,    3, 1, 8,   {  2,  3,  1,  1,  1,  1 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_BARB,    12, K_FIREBLAST,  0, 2, TR_FIREPROOF,                   D | Y | T,     1, -1, AL_C, N_FIEND },
    { "ETTERCAP",       { 3, 14, 12,   2, 1, 6,    0, 0, 0,   {  0,  2,  1,  0,  0, -1 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_WEB,       12, 2, TR_CLIMB,                       C | D | W,     2, -1, AL_C, N_PEOPLE },
    { "GLADIATOR",      { 3, 15, 16,   3, 1, 8,    3, 1, 6,   {  2,  1,  2,  0,  0,  1 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, 0,                              T | D | W,     2, -1, AL_N, N_PEOPLE },
    { "DEEP GNOME",     { 3, 14, 14,   3, 1, 6,    0, 0, 0,   {  2,  1,  1,  1,  1,  1 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_VANISH,     0, 2, TR_PEACEFUL,                    Y | C,         3, -1, AL_L, N_PEOPLE },
    { "HARPY",          { 3, 14, 13,   3, 1, 6,    0, 0, 0,   {  1,  3,  1,  0,  0,  1 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_SONG,      12, 2, TR_FLY,                         W | C | T,     2, -1, AL_C, N_PEOPLE },
    { "HIPPOGRIFF",     { 3, 14, 13,   3, 1, 8,    0, 0, 0,   {  3,  3,  1, -3,  1, -2 }, false, 0, 30, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 4, TR_FLY,                         W,             1, -1, AL_N, N_BEAST },
    { "KNIGHT",         { 3, 14, 17,   3, 1, 8,    0, 0, 0,   {  3,  0,  1,  0,  0,  1 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_PEACEFUL,                    T | W,         1, -1, AL_L, N_PEOPLE },
    { "KOBOLD SORCERER",{ 3, 13, 13,   1, 1, 4,    2, 1, 6,   { -2,  2,  0, -1,  1,  2 }, false, 0, 50, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_BOLT,      11, 2, TR_DODGE,                       C | D | Y,     2, -1, AL_C, N_PEOPLE },
    { "LION",           { 3, 15, 12,   4, 1, 8,    0, 0, 0,   {  4,  2,  2, -3,  1, -3 }, false, 0, 20, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 2, 0,                              W,             2, -1, AL_N, N_BEAST },
    { "MUSHROOMFOLK",   { 3, 15, 13,   2, 1, 6,    0, 0, 0,   {  2, -1,  2,  0,  1,  0 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_PEACEFUL,                    C | Y,         3, -1, AL_N, N_GENTLE },
    { "PANTHER",        { 3, 14, 14,   3, 1, 6,    0, 0, 0,   {  3,  4,  1, -2,  1, -3 }, false, 0, 20, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 2, TR_CLIMB | TR_AMBUSH,           W | C,         1, -1, AL_N, N_BEAST },
    { "PEGASUS",        { 3, 15, 12,   3, 1, 6,    0, 0, 0,   {  3,  2,  2, -3,  1,  0 }, false, 0,  0, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 4, TR_FLY | TR_PEACEFUL,           W,             1, -1, AL_N, N_GENTLE },
    { "PIRANHA SWARM",  { 3, 13, 12,   2, 1, 6,    0, 0, 0,   { -2,  2,  0, -3,  0, -3 }, false, 0, 20, 2, 0, 0 }, B_SWARM,   T_NONE,     0, K_NONE,       0, 2, TR_AQUATIC,                     W | C | Y,     1, -1, AL_N, N_VERMIN },
    { "SCARAB SWARM",   { 3, 14, 13,   3, 1, 6,    0, 0, 0,   { -1,  3,  1, -3,  0, -3 }, false, 0, 30, 2, 0, 0 }, B_SWARM,   T_NONE,     0, K_NONE,       0, 2, TR_FLY,                         D | C | Y | T, 1, -1, AL_N, N_VERMIN },
    { "SCARECROW",      { 3, 15, 12,   2, 1, 6,    0, 0, 0,   {  2,  2,  2,  0,  0,  2 }, false, 0, 30, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_SCREAM,    12, 2, TR_STATUE,                      W | T,         1, -1, AL_C, N_GUARDIAN },
    { "GIANT SCORPION", { 3, 13, 14,   2, 1, 6,    2, 1, 4,   {  2,  2,  0, -4,  0, -4 }, false, 0, 30, 2, 0, 0 }, B_CRAWLER, T_VENOM,   12, K_NONE,       0, 2, TR_CLIMB,                       W | C | D,     1, -1, AL_N, N_VERMIN },
    { "SHADOW",         { 3, 15, 12,   2, 1, 4,    0, 0, 0,   { -4,  2,  2, -2,  0, -1 }, false, 0, 30, 2, 0, 0 }, B_BIPED,   T_WEAKEN,   0, K_NONE,       0, 2, TR_FLY,                         D | C | T | Y, 2, -1, AL_C, N_UNDEAD },
    { "SHARK",          { 3, 15, 11,   3, 1, 10,   0, 0, 0,   {  3,  1,  2, -3,  1, -3 }, false, 0, 20, 1, 0, 0 }, B_FISH,    T_NONE,     0, K_NONE,       0, 2, TR_AQUATIC,                     W,             1, -1, AL_N, N_BEAST },
    { "SMILODON",       { 3, 14, 12,   3, 1, 6,    0, 0, 0,   {  3,  2,  1, -3,  1, -3 }, false, 0, 20, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 2, 0,                              W | C,         1, -1, AL_N, N_BEAST },
    { "GIANT SPIDER",   { 3, 13, 13,   3, 1, 4,    0, 0, 0,   {  2,  3,  0, -2,  1, -2 }, false, 0, 30, 1, 0, 0 }, B_CRAWLER, T_PARALYZE, 12, K_NONE,       0, 2, TR_CLIMB | TR_AMBUSH,           C | D | W | T | Y, 2, -1, AL_N, N_VERMIN },
    { "STRANGLER",      { 3, 14, 12,   2, 1, 6,    0, 0, 0,   { -2,  2,  1, -2,  0, -2 }, false, 0, 30, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_CLIMB | TR_AMBUSH,           D | C | Y,     1, -1, AL_C, N_PEOPLE },
    { "THIEF",          { 3, 13, 13,   0, 1, 6,    2, 1, 4,   {  0,  2,  0,  0,  0,  1 }, false, 0, 80, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_THROW,      0, 2, TR_AMBUSH,                      D | T | W | Y, 2, -1, AL_N, N_PEOPLE },
    { "VIPERIAN",       { 3, 13, 13,   2, 1, 6,    2, 1, 4,   {  1,  1,  0,  0,  1,  0 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_THROW,      0, 2, 0,                              D | C | W | T, 2, -1, AL_C, N_PEOPLE },
    { "WERERAT",        { 3, 14, 13,   2, 1, 6,    0, 0, 0,   {  1,  2,  1, -1,  1, -1 }, false, 0, 50, 2, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_CLIMB | TR_HALF_MUNDANE,     D | Y | T | C, 2, -1, AL_C, N_PEOPLE },
    { "WIGHT",          { 3, 15, 14,   3, 1, 10,   0, 0, 0,   {  3,  1,  2,  1,  0,  3 }, true,  0, 80, 1, 0, 0 }, B_BIPED,   T_DRAIN,    0, K_NONE,       0, 2, TR_HALF_MUNDANE,                D | T | Y,     1, -1, AL_C, N_UNDEAD },
    { "WORG",           { 3, 14, 11,   3, 1, 6,    0, 0, 0,   {  2,  1,  1, -2,  1, -2 }, false, 0, 20, 1, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 4, TR_PACK,                        W | C | D,     2, -1, AL_C, N_BEAST },
    // ---- the Crypt of Death's own (megadungeons/crypt-of-death): numbers from its key. They live nowhere else
    //      (no habitat), so only a map that names them places them. New kinds go at the end: ids stay as they were.
    { "FLYING SKULL",   { 1,  3, 12,   1, 0, 0,    0, 0, 0,   {  1,  2,  0, -2,  0, -1 }, true,  0,  0, 1, 1, 0 }, B_WINGED,  T_NONE,     0, K_NONE,       0, 2, TR_FLY | TR_SMALL,              0,             3, -1, AL_C, N_UNDEAD },
    { "SKULL CLOUD",    { 2, 10, 12,   2, 1, 6,    0, 0, 0,   {  2,  2,  0, -2,  0, -1 }, true,  0, 20, 1, 0, 0 }, B_SWARM,   T_NONE,     0, K_NONE,       0, 2, TR_FLY,                         0,             1, -1, AL_C, N_UNDEAD },
    { "CRYSTAL OOZE",   { 2,  9, 11,   2, 1, 6,    0, 0, 0,   {  4,  2,  2, -1,  1, -1 }, false, 0, 30, 1, 0, 0 }, B_BLOB,    T_CORRODE,  0, K_NONE,       0, 2, TR_SWIM | TR_FIREPROOF,         0,             1, -1, AL_N, N_MINDLESS },
    { "GUARDIAN STATUE",{ 2, 11, 15,   3, 1, 6,    0, 0, 0,   {  3, -1,  2, -1,  1,  0 }, false, 0,  0, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, TR_STATUE,                      0,             2, -1, AL_C, N_GUARDIAN },
    { "SHADOW GIBBERER",{ 3, 11, 12,   2, 1, 4,    0, 0, 0,   { -2,  2,  1, -3,  0, -4 }, true,  0, 30, 1, 0, 0 }, B_BLOB,    T_WEAKEN,   0, K_SCREAM,    12, 2, TR_FLY,                         0,             1, -1, AL_C, N_UNDEAD },
    { "SPIDER",         { 0,  1, 11,   1, 0, 0,    0, 0, 0,   { -4,  1,  0, -4,  0, -4 }, false, 0,  0, 2, 1, 0 }, B_CRAWLER, T_VENOM,    9, K_NONE,       0, 2, TR_CLIMB | TR_SMALL,            0,             4, -1, AL_N, N_VERMIN },
    { "BEAR",           { 5, 25, 13,   4, 1, 8,    0, 0, 0,   {  4,  1,  3, -2,  1, -2 }, false, 0, 20, 2, 0, 0 }, B_QUAD,    T_NONE,     0, K_NONE,       0, 2, TR_CLIMB | TR_CRUSH,            0,             1, -1, AL_N, N_BEAST },
    { "HEADLESS SKELETON", { 2, 11, 13, 1, 1, 6,   0, 0, 0,   {  1,  0,  2, -2,  0, -1 }, true,  0, 20, 1, 0, 0 }, B_BIPED,   T_NONE,     0, K_NONE,       0, 2, 0,                              0,             2, -1, AL_C, N_UNDEAD },
};
const int kCount = (int)(sizeof(kCreatures) / sizeof(kCreatures[0]));

uint32_t mix(uint32_t h) { h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16; return h; }
}  // namespace

int creatureCount() { return kCount; }
const Creature& creature(int id) { return kCreatures[id >= 0 && id < kCount ? id : 0]; }
const Creature* creatureOf(int kind) {
    if (kind >= kFirstCreatureKind) return kind - kFirstCreatureKind < kCount ? &kCreatures[kind - kFirstCreatureKind] : nullptr;
    for (int i = 0; i < kCount; ++i) if (kCreatures[i].legacyKind == kind) return &kCreatures[i];
    return nullptr;
}
int creatureByName(const char* name) {
    for (int i = 0; i < kCount; ++i) {
        const char* a = kCreatures[i].name; const char* b = name;
        while (*a && *b) {
            char ca = *a, cb = (char)std::toupper((unsigned char)*b);
            if (cb == '_' || cb == '-' || cb == '\'') cb = ' ';
            if (ca == '-' || ca == '\'') ca = ' ';
            if (ca != cb) break;
            ++a; ++b;
        }
        if (!*a && !*b) return i;
    }
    return -1;
}

int reactionShift(const Creature& c) {
    static const int byAlignment[3] = { 3, -1, -4 };
    static const int byNature[N_COUNT] = { 0, -2, 4, -1, 0, 0, 0, 0 };
    return byAlignment[c.alignment] + byNature[c.nature];
}
int dispositionOf(const Creature& c, int reaction) {
    if (c.nature == N_UNDEAD || c.nature == N_FIEND) return DS_AGGRESSIVE;
    if (c.nature == N_MINDLESS || c.nature == N_GUARDIAN) return DS_HOSTILE;
    const int r = reaction + reactionShift(c);
    const int d = r <= 3 ? DS_AGGRESSIVE : (r <= 6 ? DS_HOSTILE : (r <= 8 ? DS_TERRITORIAL : (r <= 10 ? DS_NEUTRAL : DS_FRIENDLY)));
    return c.nature == N_GENTLE && d > DS_TERRITORIAL ? (int)DS_TERRITORIAL : d;
}
float attackReach(int disposition) { static const float m[DS_COUNT] = { 0.f, 0.f, 8.f, 15.f, 22.f }; return m[disposition < 0 || disposition >= DS_COUNT ? (int)DS_HOSTILE : disposition]; }
const char* dispositionName(int d) { static const char* n[DS_COUNT] = { "FRIENDLY", "NEUTRAL", "TERRITORIAL", "HOSTILE", "AGGRESSIVE" }; return n[d < 0 || d >= DS_COUNT ? (int)DS_HOSTILE : d]; }

int tierLevel(int tier) { return tier <= 1 ? 1 : (tier == 2 ? 2 : 3); }

int pickEncounter(int tier, int site, int flags, float far, uint32_t hash, int& count) {
    count = 0;
    uint32_t h = mix(hash ^ 0xB5297A4Du);
    auto roll = [&](int n) { h = mix(h + 0x9E3779B9u); return (int)(h % (uint32_t)n); };
    // The level comes from the depth: floor 1 holds level 1 creatures, floor 2 mostly level 2, floor 3 and
    // below level 3. On open land the wilds grow more dangerous away from where the hero set out.
    int level, r = roll(100);
    if (tier <= 0) {
        if (far < 80.f) level = r < 80 ? 1 : 2;
        else if (far < 160.f) level = r < 35 ? 1 : (r < 85 ? 2 : 3);
        else level = r < 15 ? 1 : (r < 60 ? 2 : 3);
    } else if (tier == 1) level = 1;
    else if (tier == 2) level = r < 25 ? 1 : 2;
    else if (tier == 3) level = r < 25 ? 2 : 3;
    else level = r < 12 ? 2 : 3;
    // (the castle, site 5, is held by what lives in towers and dungeons)
    const uint8_t want = site == 1 ? H_DUNGEON : (site == 2 ? H_CAVE : (site == 3 ? H_TOWER : (site == 4 ? H_CITY : (site == 5 ? (H_TOWER | H_DUNGEON) : H_WILD))));
    const bool water = flags & 1, high = flags & 2, large = flags & 4, fire = flags & 8, air = flags & 16;
    int weights[128], total = 0;
    for (int i = 0; i < kCount && i < 128; ++i) {
        const Creature& c = kCreatures[i];
        int w = 0;
        if (c.foe.level == level && (c.habitat & want)) {
            w = 10;
            if (c.traits & TR_AQUATIC) w = water && air ? 60 : 0;
            else if (water && air) w = 0;                                   // a spot in the water is for swimmers only
            else if (air) w = (c.traits & TR_FLY) ? 10 : 0;                 // a roost
            else if (c.traits & TR_FLY) w = (high || site == 0) ? 8 : 3;
            if (w && (c.traits & TR_SWIM)) w = water ? w * 3 : w / 3 + 1;
            if (w && (c.traits & TR_PEACEFUL)) w = tier > 0 ? w / 4 + 1 : w / 2 + 1;
            if (w && (c.traits & TR_FIREPROOF) && fire) w *= 3;
            if (w && c.group >= 3 && large) w = w * 3 / 2;
        }
        weights[i] = w; total += w;
    }
    if (total == 0) return -1;
    int pick = roll(total), id = 0;
    for (int i = 0; i < kCount && i < 128; ++i) { if (pick < weights[i]) { id = i; break; } pick -= weights[i]; }
    const Creature& c = kCreatures[id];
    count = 1 + roll(c.group);
    if (large && c.group > 1) ++count;
    if (c.foe.level < tierLevel(tier) && tier > 0) ++count;                 // lesser creatures of a deep floor come in numbers
    if (tier > 3) count += (tier - 3 < 3 ? tier - 3 : 3);                   // below the third floor the bands grow
    if (count > 7) count = 7;
    if (air && !(c.traits & TR_AQUATIC) && count > 3) count = 3;
    return id;
}

}  // namespace rpg
