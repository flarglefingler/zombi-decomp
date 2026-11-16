#include <cmath>

#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Library/Interfaces.h"

// BunnyPuppetActions (source): two parts of rabbids::BunnyPuppet (the class is in BunnyPuppet.h), in this order:
//   the generic actions   the puppet's map of generic actions (vt+0x144, 0x10086A70 -> 0x100872F0): the kit's actions
//                         behind each generic id, and the hit map (which action answers a hit on which bone)
//   the anti-penetration  0x1008CD50, the first step of the after-physics callback 0x100867A0: a zombie's hips are
//                         pushed out of a keyframed body its limbs lean into
// Specified in docs/gameplay/zombies.md 7.4 (the generic actions) and 2.3 (the anti-penetration, deviation T309).
// Was: bunny_puppet_generic_actions.cpp, bunny_puppet_anti_penetration.cpp (wave 4.2)

namespace Rabbids {

// rabbids::BunnyPuppet's generic actions: its map (vt+0x144, 0x10086A70 -> 0x100872F0), global map 0,
// which PlayGenericAction (vt+0x140, Puppet 0x10273790) reads. docs/gameplay/zombies.md 7.4.
namespace {

// The bone hashes of the hit map's keys (the skeleton's bone ids)
constexpr u32 kSpine = 0x530EC1CB;
constexpr u32 kHead = 0x07C159A2;
constexpr u32 kLeftLeg = 0x060DF401;
constexpr u32 kRightLeg = 0x863D09FC;
constexpr u32 kLeftForeArm = 0x89B93A80;
constexpr u32 kRightForeArm = 0x7257A1AA;

// 0x100872F0's hit map entries in order (its 90 calls of 0x10086020, among the adds below):
// {severity, from behind, bone, dead, fall} -> the generic action. [V: transcribed from the calls'
// stack stores]
// Columns: {level, back, bone, dead, fall, generic}
constexpr struct {
    i32 level, back;
    u32 bone;
    bool dead;
    i32 fall;
    i32 generic;
} kHitActions[] = {
    {1, 0, kLeftForeArm, false, 0, 0x80001},  {1, 1, kLeftForeArm, false, 0, 0x80004},
    {2, 0, kLeftForeArm, false, 0, 0x80002},  {2, 1, kLeftForeArm, false, 0, 0x80005},
    {3, 0, kLeftForeArm, false, 0, 0x80003},  {3, 1, kLeftForeArm, false, 0, 0x80006},
    {1, 0, kLeftForeArm, false, 2, 0x80031},  {1, 1, kLeftForeArm, false, 2, 0x80037},
    {1, 0, kLeftForeArm, false, 3, 0x8003D},  {1, 0, kLeftForeArm, true, 0, 0x100001},
    {1, 1, kLeftForeArm, true, 0, 0x100003},  {3, 0, kLeftForeArm, true, 0, 0x100002},
    {3, 1, kLeftForeArm, true, 0, 0x100004},  {1, 0, kRightForeArm, false, 0, 0x80007},
    {1, 1, kRightForeArm, false, 0, 0x8000A}, {2, 0, kRightForeArm, false, 0, 0x80008},
    {2, 1, kRightForeArm, false, 0, 0x8000B}, {3, 0, kRightForeArm, false, 0, 0x80009},
    {3, 1, kRightForeArm, false, 0, 0x8000C}, {1, 0, kRightForeArm, false, 2, 0x80032},
    {1, 1, kRightForeArm, false, 2, 0x80038}, {1, 0, kRightForeArm, false, 3, 0x8003E},
    {1, 0, kRightForeArm, true, 0, 0x100005}, {1, 1, kRightForeArm, true, 0, 0x100007},
    {3, 0, kRightForeArm, true, 0, 0x100006}, {3, 1, kRightForeArm, true, 0, 0x100008},
    {1, 0, kLeftLeg, false, 0, 0x8000D},      {1, 1, kLeftLeg, false, 0, 0x80010},
    {2, 0, kLeftLeg, false, 0, 0x8000E},      {2, 1, kLeftLeg, false, 0, 0x80011},
    {3, 0, kLeftLeg, false, 0, 0x8000F},      {3, 1, kLeftLeg, false, 0, 0x80012},
    {1, 0, kLeftLeg, false, 2, 0x80033},      {1, 1, kLeftLeg, false, 2, 0x80039},
    {1, 0, kLeftLeg, false, 3, 0x8003F},      {1, 0, kLeftLeg, true, 0, 0x100009},
    {1, 1, kLeftLeg, true, 0, 0x10000B},      {3, 0, kLeftLeg, true, 0, 0x10000A},
    {3, 1, kLeftLeg, true, 0, 0x10000C},      {1, 0, kRightLeg, false, 0, 0x80013},
    {1, 1, kRightLeg, false, 0, 0x80016},     {2, 0, kRightLeg, false, 0, 0x80014},
    {2, 1, kRightLeg, false, 0, 0x80017},     {3, 0, kRightLeg, false, 0, 0x80015},
    {3, 1, kRightLeg, false, 0, 0x80018},     {1, 0, kRightLeg, false, 2, 0x80034},
    {1, 1, kRightLeg, false, 2, 0x8003A},     {1, 0, kRightLeg, false, 3, 0x80040},
    {1, 0, kRightLeg, true, 0, 0x10000D},     {1, 1, kRightLeg, true, 0, 0x10000F},
    {3, 0, kRightLeg, true, 0, 0x10000E},     {3, 1, kRightLeg, true, 0, 0x100010},
    {1, 0, kSpine, false, 0, 0x80019},        {1, 1, kSpine, false, 0, 0x8001C},
    {2, 0, kSpine, false, 0, 0x8001A},        {2, 1, kSpine, false, 0, 0x8001D},
    {3, 0, kSpine, false, 0, 0x8001B},        {3, 1, kSpine, false, 0, 0x8001E},
    {1, 0, kSpine, false, 2, 0x80035},        {1, 1, kSpine, false, 2, 0x8003B},
    {1, 0, kSpine, false, 3, 0x80041},        {1, 0, kSpine, true, 0, 0x100011},
    {1, 1, kSpine, true, 0, 0x100013},        {3, 0, kSpine, true, 0, 0x100012},
    {3, 1, kSpine, true, 0, 0x100014},        {1, 0, kHead, false, 0, 0x8001F},
    {1, 1, kHead, false, 0, 0x80022},         {2, 0, kHead, false, 0, 0x80020},
    {2, 1, kHead, false, 0, 0x80023},         {3, 0, kHead, false, 0, 0x80021},
    {3, 1, kHead, false, 0, 0x80024},         {1, 0, kHead, false, 2, 0x80036},
    {1, 1, kHead, false, 2, 0x8003C},         {1, 0, kHead, false, 3, 0x80042},
    {1, 0, kHead, true, 0, 0x100015},         {1, 1, kHead, true, 0, 0x100017},
    {3, 0, kHead, true, 0, 0x100016},         {3, 1, kHead, true, 0, 0x100018},
    {1, 0, kLeftLeg, false, 1, 0x80046},      {1, 1, kLeftLeg, false, 1, 0x8004C},
    {2, 0, kLeftLeg, false, 1, 0x80048},      {2, 1, kLeftLeg, false, 1, 0x8004E},
    {3, 0, kLeftLeg, false, 1, 0x8004A},      {3, 1, kLeftLeg, false, 1, 0x80050},
    {1, 0, kRightLeg, false, 1, 0x80047},     {1, 1, kRightLeg, false, 1, 0x8004D},
    {2, 0, kRightLeg, false, 1, 0x80049},     {2, 1, kRightLeg, false, 1, 0x8004F},
    {3, 0, kRightLeg, false, 1, 0x8004B},     {3, 1, kRightLeg, false, 1, 0x80051},
};

// 0x100872F0's adds in order: {replace, generic id, kit action, category, reuse}. replace: 0x100D1650
// (the entry emptied first, its reuse flag set), else 0x100D13F0 (added to the entry, made with the
// reuse flag when new). [V: the 576 calls of 0x100872F0, transcribed]
// Columns: {replace, generic, action, category, reuse}
constexpr struct {
    bool replace;
    u32 generic;
    i32 action;
    i32 category;
    bool reuse;
} kGenericActions[] = {
    {false, 0x10000, 180, 0, false},    {false, 0x10001, 181, 0, false},    {false, 0x5000000, 183, 0, false},
    {false, 0x5000001, 182, 0, false},  {false, 0x5000002, 183, 0, false},  {false, 0x5000003, 184, 0, false},
    {false, 0x5000004, 185, 0, false},  {false, 0x5000005, 186, 0, false},  {false, 0x5000006, 187, 0, false},
    {false, 0x6000000, 193, 0, false},  {false, 0x6000001, 188, 0, false},  {false, 0x6000002, 189, 0, false},
    {false, 0x6000003, 190, 0, false},  {false, 0x6000004, 191, 0, false},  {false, 0x6000005, 192, 0, false},
    {false, 0x20057, 194, 0, false},    {false, 0x2004F, 195, 0, false},    {false, 0x20058, 196, 0, false},
    {false, 0x20050, 197, 0, false},    {false, 0x20051, 198, 0, false},    {false, 0x10000, 180, 10, false},
    {false, 0x10001, 181, 10, false},   {false, 0x5000000, 183, 10, false}, {false, 0x5000001, 182, 10, false},
    {false, 0x5000002, 183, 10, false}, {false, 0x5000003, 184, 10, false}, {false, 0x5000004, 185, 10, false},
    {false, 0x5000005, 186, 10, false}, {false, 0x5000006, 187, 10, false}, {false, 0x6000000, 193, 10, false},
    {false, 0x6000001, 188, 10, false}, {false, 0x6000002, 189, 10, false}, {false, 0x6000003, 190, 10, false},
    {false, 0x6000004, 191, 10, false}, {false, 0x6000005, 192, 10, false}, {false, 0x20057, 194, 10, false},
    {false, 0x2004F, 195, 10, false},   {false, 0x20058, 196, 10, false},   {false, 0x20050, 197, 10, false},
    {false, 0x20051, 198, 10, false},   {false, 0x10000, 200, 11, false},   {false, 0x10001, 201, 11, false},
    {false, 0x5000000, 203, 11, false}, {false, 0x5000001, 202, 11, false}, {false, 0x5000002, 203, 11, false},
    {false, 0x5000003, 204, 11, false}, {false, 0x5000004, 205, 11, false}, {false, 0x5000005, 206, 11, false},
    {false, 0x5000006, 207, 11, false}, {false, 0x6000000, 213, 11, false}, {false, 0x6000001, 208, 11, false},
    {false, 0x6000002, 209, 11, false}, {false, 0x6000003, 210, 11, false}, {false, 0x6000004, 211, 11, false},
    {false, 0x6000005, 212, 11, false}, {false, 0x20057, 214, 11, false},   {false, 0x2004F, 215, 11, false},
    {false, 0x20058, 216, 11, false},   {false, 0x20050, 217, 11, false},   {false, 0x20051, 218, 11, false},
    {false, 0x10000, 220, 12, false},   {false, 0x10001, 221, 12, false},   {false, 0x5000000, 223, 12, false},
    {false, 0x5000001, 222, 12, false}, {false, 0x5000002, 223, 12, false}, {false, 0x5000003, 224, 12, false},
    {false, 0x5000004, 225, 12, false}, {false, 0x5000005, 226, 12, false}, {false, 0x5000006, 227, 12, false},
    {false, 0x6000000, 233, 12, false}, {false, 0x6000001, 228, 12, false}, {false, 0x6000002, 229, 12, false},
    {false, 0x6000003, 230, 12, false}, {false, 0x6000004, 231, 12, false}, {false, 0x6000005, 232, 12, false},
    {false, 0x20057, 234, 12, false},   {false, 0x2004F, 235, 12, false},   {false, 0x20058, 236, 12, false},
    {false, 0x20050, 237, 12, false},   {false, 0x20051, 238, 12, false},   {false, 0x10000, 250, 24, false},
    {false, 0x10001, 251, 24, false},   {false, 0x5000000, 253, 24, false}, {false, 0x5000001, 252, 24, false},
    {false, 0x5000002, 253, 24, false}, {false, 0x5000003, 254, 24, false}, {false, 0x5000004, 255, 24, false},
    {false, 0x5000005, 256, 24, false}, {false, 0x5000006, 257, 24, false}, {false, 0x6000000, 263, 24, false},
    {false, 0x6000001, 258, 24, false}, {false, 0x6000002, 259, 24, false}, {false, 0x6000003, 260, 24, false},
    {false, 0x6000004, 261, 24, false}, {false, 0x6000005, 262, 24, false}, {false, 0x20057, 264, 24, false},
    {false, 0x2004F, 265, 24, false},   {false, 0x20058, 266, 24, false},   {false, 0x20050, 267, 24, false},
    {false, 0x20051, 268, 24, false},   {false, 0x10000, 270, 25, false},   {false, 0x10001, 271, 25, false},
    {false, 0x5000000, 273, 25, false}, {false, 0x5000001, 272, 25, false}, {false, 0x5000002, 273, 25, false},
    {false, 0x5000003, 274, 25, false}, {false, 0x5000004, 275, 25, false}, {false, 0x5000005, 276, 25, false},
    {false, 0x5000006, 277, 25, false}, {false, 0x6000000, 283, 25, false}, {false, 0x6000001, 278, 25, false},
    {false, 0x6000002, 279, 25, false}, {false, 0x6000003, 280, 25, false}, {false, 0x6000004, 281, 25, false},
    {false, 0x6000005, 282, 25, false}, {false, 0x20057, 284, 25, false},   {false, 0x2004F, 285, 25, false},
    {false, 0x20058, 286, 25, false},   {false, 0x20050, 287, 25, false},   {false, 0x20051, 288, 25, false},
    {false, 0x10000, 290, 26, false},   {false, 0x10001, 291, 26, false},   {false, 0x5000000, 293, 26, false},
    {false, 0x5000001, 292, 26, false}, {false, 0x5000002, 293, 26, false}, {false, 0x5000003, 294, 26, false},
    {false, 0x5000004, 295, 26, false}, {false, 0x5000005, 296, 26, false}, {false, 0x5000006, 297, 26, false},
    {false, 0x6000000, 303, 26, false}, {false, 0x6000001, 298, 26, false}, {false, 0x6000002, 299, 26, false},
    {false, 0x6000003, 300, 26, false}, {false, 0x6000004, 301, 26, false}, {false, 0x6000005, 302, 26, false},
    {false, 0x20057, 304, 26, false},   {false, 0x2004F, 305, 26, false},   {false, 0x20058, 306, 26, false},
    {false, 0x20050, 307, 26, false},   {false, 0x20051, 308, 26, false},   {false, 0x10000, 310, 27, false},
    {false, 0x10001, 311, 27, false},   {false, 0x5000000, 313, 27, false}, {false, 0x5000001, 312, 27, false},
    {false, 0x5000002, 313, 27, false}, {false, 0x5000003, 314, 27, false}, {false, 0x5000004, 315, 27, false},
    {false, 0x5000005, 316, 27, false}, {false, 0x5000006, 317, 27, false}, {false, 0x6000000, 323, 27, false},
    {false, 0x6000001, 318, 27, false}, {false, 0x6000002, 319, 27, false}, {false, 0x6000003, 320, 27, false},
    {false, 0x6000004, 321, 27, false}, {false, 0x6000005, 322, 27, false}, {false, 0x20057, 324, 27, false},
    {false, 0x2004F, 325, 27, false},   {false, 0x20058, 326, 27, false},   {false, 0x20050, 327, 27, false},
    {false, 0x20051, 328, 27, false},   {false, 0x10000, 310, 38, false},   {false, 0x10001, 311, 38, false},
    {false, 0x5000000, 313, 38, false}, {false, 0x5000001, 312, 38, false}, {false, 0x5000002, 313, 38, false},
    {false, 0x5000003, 314, 38, false}, {false, 0x5000004, 315, 38, false}, {false, 0x5000005, 316, 38, false},
    {false, 0x5000006, 317, 38, false}, {false, 0x6000000, 323, 38, false}, {false, 0x6000001, 318, 38, false},
    {false, 0x6000002, 319, 38, false}, {false, 0x6000003, 320, 38, false}, {false, 0x6000004, 321, 38, false},
    {false, 0x6000005, 322, 38, false}, {false, 0x20057, 324, 38, false},   {false, 0x2004F, 325, 38, false},
    {false, 0x20058, 326, 38, false},   {false, 0x20050, 327, 38, false},   {false, 0x20051, 328, 38, false},
    {false, 0x10000, 330, 39, false},   {false, 0x10001, 331, 39, false},   {false, 0x5000000, 333, 39, false},
    {false, 0x5000001, 332, 39, false}, {false, 0x5000002, 333, 39, false}, {false, 0x5000003, 334, 39, false},
    {false, 0x5000004, 335, 39, false}, {false, 0x5000005, 336, 39, false}, {false, 0x5000006, 337, 39, false},
    {false, 0x6000000, 343, 39, false}, {false, 0x6000001, 338, 39, false}, {false, 0x6000002, 339, 39, false},
    {false, 0x6000003, 340, 39, false}, {false, 0x6000004, 341, 39, false}, {false, 0x6000005, 342, 39, false},
    {false, 0x20057, 344, 39, false},   {false, 0x2004F, 345, 39, false},   {false, 0x20058, 346, 39, false},
    {false, 0x20050, 347, 39, false},   {false, 0x20051, 348, 39, false},   {false, 0x10000, 350, 40, false},
    {false, 0x10001, 351, 40, false},   {false, 0x5000000, 353, 40, false}, {false, 0x5000001, 352, 40, false},
    {false, 0x5000002, 353, 40, false}, {false, 0x5000003, 354, 40, false}, {false, 0x5000004, 355, 40, false},
    {false, 0x5000005, 356, 40, false}, {false, 0x5000006, 357, 40, false}, {false, 0x6000000, 363, 40, false},
    {false, 0x6000001, 358, 40, false}, {false, 0x6000002, 359, 40, false}, {false, 0x6000003, 360, 40, false},
    {false, 0x6000004, 361, 40, false}, {false, 0x6000005, 362, 40, false}, {false, 0x20057, 364, 40, false},
    {false, 0x2004F, 365, 40, false},   {false, 0x20058, 366, 40, false},   {false, 0x20050, 367, 40, false},
    {false, 0x20051, 368, 40, false},   {false, 0x10000, 471, 4, false},    {false, 0x10000, 379, 7, false},
    {false, 0x10000, 394, 6, false},    {false, 0x10000, 390, 8, false},    {false, 0x10000, 394, 9, false},
    {false, 0x10000, 398, 14, false},   {false, 0x10000, 402, 15, false},   {false, 0x10000, 406, 16, false},
    {false, 0x10000, 412, 41, false},   {false, 0x10000, 409, 43, false},   {false, 0x10000, 415, 17, false},
    {false, 0x10000, 394, 2, false},    {false, 0x10000, 390, 18, false},   {false, 0x10000, 394, 19, false},
    {false, 0x10000, 398, 20, false},   {false, 0x10000, 402, 21, false},   {false, 0x10000, 406, 22, false},
    {false, 0x10000, 412, 42, false},   {false, 0x10000, 409, 44, false},   {false, 0x10000, 415, 23, false},
    {false, 0x10000, 240, 13, false},   {false, 0x10001, 471, 4, false},    {false, 0x10001, 240, 13, false},
    {false, 0x5000000, 380, 7, false},  {false, 0x5000000, 241, 13, false}, {false, 0x0, 381, 7, false},
    {false, 0x0, 396, 6, false},        {false, 0x0, 392, 8, false},        {false, 0x0, 396, 9, false},
    {false, 0x0, 400, 14, false},       {false, 0x0, 404, 15, false},       {false, 0x0, 408, 16, false},
    {false, 0x0, 414, 41, false},       {false, 0x0, 411, 43, false},       {false, 0x0, 417, 17, false},
    {false, 0x0, 422, 2, false},        {false, 0x0, 421, 18, false},       {false, 0x0, 422, 19, false},
    {false, 0x0, 423, 20, false},       {false, 0x0, 424, 21, false},       {false, 0x0, 425, 22, false},
    {false, 0x0, 425, 42, false},       {false, 0x0, 425, 44, false},       {false, 0x0, 426, 23, false},
    {false, 0x0, 421, 4, false},        {false, 0x1, 378, 0, false},        {false, 0x1, 393, 2, false},
    {false, 0x1, 397, 19, false},       {false, 0x1, 401, 20, false},       {false, 0x1, 405, 21, false},
    {false, 0x1, 418, 23, false},       {false, 0x10000, 373, 29, false},   {false, 0x10000, 374, 30, false},
    {false, 0x10000, 375, 31, false},   {false, 0x10000, 376, 32, false},   {false, 0x100021, 641, 2, false},
    {false, 0x100022, 642, 2, false},   {false, 0x100023, 643, 2, false},   {false, 0x100024, 644, 2, false},
    {false, 0x4000000, 464, 0, false},  {false, 0x4000001, 465, 0, false},  {false, 0x4000002, 520, 0, false},
    {false, 0x4000003, 521, 0, false},  {false, 0x4000004, 522, 0, false},  {false, 0x7, 419, 2, false},
    {false, 0x4000005, 655, 0, false},  {false, 0x4000006, 673, 0, false},  {false, 0x4000007, 675, 0, false},
    {false, 0x4000008, 674, 0, false},  {false, 0x4000009, 683, 0, false},  {false, 0x400000A, 682, 0, false},
    {false, 0x400000B, 681, 0, false},  {false, 0x400000C, 679, 0, false},  {false, 0x400000D, 678, 0, false},
    {false, 0x400000E, 677, 0, false},  {false, 0x200000, 170, 0, false},   {false, 0x200000, 171, 4, false},
    {false, 0x200001, 430, 0, false},   {false, 0x200018, 561, 0, false},   {false, 0x200014, 563, 0, false},
    {false, 0x20000B, 431, 0, false},   {false, 0x200016, 565, 0, false},   {false, 0x20000C, 432, 0, false},
    {false, 0x20000F, 433, 0, false},   {false, 0x200001, 548, 4, false},   {false, 0x200018, 562, 4, false},
    {false, 0x200014, 564, 4, false},   {false, 0x200014, 564, 2, false},   {false, 0x20000B, 549, 4, false},
    {false, 0x200016, 566, 4, false},   {false, 0x20000C, 550, 4, false},   {false, 0x20000F, 551, 4, false},
    {false, 0x20001C, 573, 0, false},   {false, 0x20001C, 573, 7, false},   {false, 0x200028, 574, 7, false},
    {false, 0x200029, 575, 0, false},   {false, 0x200029, 575, 7, false},   {false, 0x20002A, 576, 0, false},
    {false, 0x20002A, 576, 7, false},   {false, 0x20001D, 635, 0, false},   {false, 0x20001E, 636, 0, false},
    {false, 0x20001F, 637, 0, false},   {false, 0x20001D, 635, 7, false},   {false, 0x20001E, 636, 7, false},
    {false, 0x20001F, 637, 7, false},   {false, 0x20002B, 638, 7, false},   {false, 0x20002C, 639, 0, false},
    {false, 0x20002C, 639, 7, false},   {false, 0x20002D, 640, 0, false},   {false, 0x20002D, 640, 7, false},
    {false, 0x200022, 577, 4, false},   {false, 0x200023, 578, 4, false},   {false, 0x200024, 579, 4, false},
    {false, 0x200025, 580, 4, false},   {false, 0x200026, 581, 4, false},   {false, 0x200027, 582, 4, false},
    {false, 0x20002E, 539, 0, false},   {false, 0x20002F, 540, 0, false},   {false, 0x200030, 541, 0, false},
    {false, 0x200031, 542, 0, false},   {false, 0x200010, 543, 0, false},   {false, 0x200032, 544, 0, false},
    {false, 0x200033, 545, 0, false},   {false, 0x200034, 546, 0, false},   {false, 0x200035, 547, 0, false},
    {false, 0x200036, 557, 0, false},   {false, 0x200037, 558, 0, false},   {false, 0x200038, 559, 0, false},
    {false, 0x200039, 560, 0, false},   {false, 0x20004A, 660, 0, false},   {false, 0x20004B, 661, 0, false},
    {false, 0x20004C, 662, 0, false},   {false, 0x20004D, 663, 0, false},   {false, 0x200040, 666, 0, false},
    {false, 0x200041, 667, 0, false},   {false, 0x200042, 668, 0, false},   {false, 0x200043, 669, 0, false},
    {false, 0x200040, 666, 3, false},   {false, 0x200041, 667, 3, false},   {false, 0x200042, 668, 3, false},
    {false, 0x200043, 669, 3, false},   {false, 0x20000F, 433, 3, false},   {false, 0x400000, 172, 0, false},
    {false, 0x80001, 1, 0, false},      {false, 0x80004, 49, 0, false},     {false, 0x80002, 26, 0, false},
    {false, 0x80005, 68, 0, false},     {false, 0x80003, 39, 0, false},     {false, 0x80006, 80, 0, false},
    {false, 0x80031, 3, 0, false},      {false, 0x80037, 51, 0, false},     {false, 0x8003D, 4, 0, false},
    {false, 0x100001, 120, 0, false},   {false, 0x100003, 134, 0, false},   {false, 0x100002, 126, 0, false},
    {false, 0x100004, 140, 0, false},   {false, 0x80007, 5, 0, false},      {false, 0x8000A, 52, 0, false},
    {false, 0x80008, 28, 0, false},     {false, 0x8000B, 70, 0, false},     {false, 0x80009, 40, 0, false},
    {false, 0x8000C, 81, 0, false},     {false, 0x80032, 7, 0, false},      {false, 0x80038, 54, 0, false},
    {false, 0x8003E, 8, 0, false},      {false, 0x100005, 121, 0, false},   {false, 0x100007, 135, 0, false},
    {false, 0x100006, 127, 0, false},   {false, 0x100008, 141, 0, false},   {false, 0x8000D, 9, 0, false},
    {false, 0x80010, 55, 0, false},     {false, 0x8000E, 30, 0, false},     {false, 0x80011, 72, 0, false},
    {false, 0x8000F, 41, 0, false},     {false, 0x80012, 82, 0, false},     {false, 0x80033, 12, 0, false},
    {false, 0x80039, 58, 0, false},     {false, 0x8003F, 13, 0, false},     {false, 0x100009, 122, 0, false},
    {false, 0x10000B, 136, 0, false},   {false, 0x10000A, 128, 0, false},   {false, 0x10000C, 142, 0, false},
    {false, 0x80013, 14, 0, false},     {false, 0x80016, 59, 0, false},     {false, 0x80014, 32, 0, false},
    {false, 0x80017, 74, 0, false},     {false, 0x80015, 43, 0, false},     {false, 0x80018, 84, 0, false},
    {false, 0x80034, 17, 0, false},     {false, 0x8003A, 62, 0, false},     {false, 0x80040, 18, 0, false},
    {false, 0x10000D, 123, 0, false},   {false, 0x10000F, 137, 0, false},   {false, 0x10000E, 129, 0, false},
    {false, 0x100010, 143, 0, false},   {false, 0x80019, 19, 0, false},     {false, 0x8001C, 63, 0, false},
    {false, 0x8001A, 34, 0, false},     {false, 0x8001D, 76, 0, false},     {false, 0x8001B, 45, 0, false},
    {false, 0x8001E, 86, 0, false},     {false, 0x80035, 21, 0, false},     {false, 0x8003B, 65, 0, false},
    {false, 0x80041, 22, 0, false},     {false, 0x100011, 124, 0, false},   {false, 0x100013, 138, 0, false},
    {false, 0x100012, 130, 0, false},   {false, 0x100014, 144, 0, false},   {false, 0x8001F, 23, 0, false},
    {false, 0x80022, 66, 0, false},     {false, 0x80020, 37, 0, false},     {false, 0x80023, 78, 0, false},
    {false, 0x80021, 47, 0, false},     {false, 0x80024, 87, 0, false},     {false, 0x80036, 24, 0, false},
    {false, 0x8003C, 67, 0, false},     {false, 0x80042, 25, 0, false},     {false, 0x100015, 125, 0, false},
    {false, 0x100017, 139, 0, false},   {false, 0x100016, 131, 0, false},   {false, 0x100018, 145, 0, false},
    {false, 0x80046, 10, 0, false},     {false, 0x8004C, 57, 0, false},     {false, 0x80048, 31, 0, false},
    {false, 0x8004E, 73, 0, false},     {false, 0x8004A, 42, 0, false},     {false, 0x80050, 83, 0, false},
    {false, 0x80047, 15, 0, false},     {false, 0x8004D, 61, 0, false},     {false, 0x80049, 33, 0, false},
    {false, 0x8004F, 75, 0, false},     {false, 0x8004B, 44, 0, false},     {false, 0x80051, 85, 0, false},
    {false, 0x8002C, 160, 1, false},    {false, 0x8002D, 162, 1, false},    {false, 0x8002A, 93, 0, false},
    {false, 0x8002B, 95, 0, false},     {false, 0x80028, 97, 0, false},     {false, 0x80029, 99, 0, false},
    {false, 0x80025, 101, 0, false},    {false, 0x80026, 103, 0, false},    {false, 0x80027, 428, 0, false},
    {false, 0x80000, 89, 4, false},     {false, 0x80000, 395, 6, false},    {false, 0x80000, 391, 8, false},
    {false, 0x80000, 395, 9, false},    {false, 0x80000, 399, 14, false},   {false, 0x80000, 403, 15, false},
    {false, 0x80000, 407, 16, false},   {false, 0x80000, 413, 41, false},   {false, 0x80000, 410, 43, false},
    {false, 0x80000, 416, 17, false},   {false, 0x8002E, 106, 0, false},    {false, 0x8002E, 111, 34, false},
    {false, 0x8002E, 112, 35, false},   {false, 0x8002E, 114, 4, false},    {false, 0x80044, 113, 35, false},
    {false, 0x80045, 116, 0, false},    {false, 0x80045, 111, 34, false},   {false, 0x80045, 112, 35, false},
    {false, 0x80045, 114, 4, false},    {true, 0x80052, 110, 0, false},     {true, 0x80053, 110, 0, false},
    {false, 0x8002F, 602, 0, false},    {false, 0x10001E, 583, 0, false},   {false, 0x10001F, 584, 0, false},
    {false, 0x10001E, 583, 2, false},   {false, 0x10001F, 584, 2, false},   {false, 0x100019, 146, 0, false},
    {false, 0x10001A, 148, 0, false},   {false, 0x10001B, 151, 0, false},   {false, 0x100000, 150, 4, false},
    {false, 0x100000, 395, 6, false},   {false, 0x100000, 391, 8, false},   {false, 0x100000, 395, 9, false},
    {false, 0x100000, 399, 14, false},  {false, 0x100000, 403, 15, false},  {false, 0x100000, 407, 16, false},
    {false, 0x100000, 413, 41, false},  {false, 0x100000, 410, 43, false},  {false, 0x100000, 416, 17, false},
    {false, 0x1000003, 439, 4, false},  {false, 0x1000003, 439, 18, false}, {false, 0x1000003, 439, 28, false},
    {false, 0x1000003, 439, 7, false},  {false, 0x1000003, 439, 0, false},  {false, 0x1000003, 115, 37, false},
    {false, 0x20001, 450, 0, false},    {false, 0x20002, 451, 0, false},    {false, 0x20003, 457, 0, false},
    {false, 0x20059, 492, 3, false},    {false, 0x20001, 472, 4, false},    {false, 0x20057, 473, 4, false},
    {false, 0x20052, 467, 0, false},    {false, 0x20053, 468, 0, false},    {false, 0x20057, 284, 13, false},
    {false, 0x2004F, 285, 13, false},   {false, 0x20058, 284, 13, false},   {false, 0x20050, 287, 13, false},
    {false, 0x20051, 288, 13, false},   {true, 0x6000002, 476, 4, false},   {true, 0x6000003, 477, 4, false},
    {true, 0x6000004, 478, 4, false},   {true, 0x6000005, 479, 4, false},   {false, 0x2000000, 434, 0, false},
    {false, 0x2000001, 435, 0, false},  {false, 0x2000002, 436, 0, false},  {false, 0x2000003, 251, 0, false},
    {false, 0x2000003, 271, 0, false},  {false, 0x2000003, 291, 0, false},  {false, 0x2000004, 437, 0, false},
    {false, 0x2000005, 438, 0, false},  {false, 0x2000006, 567, 0, false},  {false, 0x20001A, 569, 0, true},
    {false, 0x2000006, 571, 4, false},  {false, 0x20001A, 572, 4, false},   {false, 0x2000000, 552, 4, false},
    {false, 0x2000001, 553, 4, false},  {false, 0x2000002, 554, 4, false},  {false, 0x2000003, 471, 4, false},
    {false, 0x2000004, 555, 4, false},  {false, 0x2000005, 556, 4, false},  {false, 0x2000007, 538, 0, false},
    {false, 0x3, 440, 0, false},        {false, 0x6, 443, 0, false},        {false, 0x4, 441, 0, false},
    {false, 0x5, 442, 0, false},        {false, 0x200020, 523, 0, false},   {false, 0x200021, 524, 0, false},
    {false, 0x20003C, 648, 0, false},   {false, 0x20003C, 650, 4, false},   {false, 0x20003E, 649, 0, false},
    {false, 0x20003E, 650, 4, false},   {false, 0x20003D, 651, 0, false},   {false, 0x20003D, 651, 4, false},
    {false, 0x20003F, 652, 0, false},   {false, 0x20003F, 651, 4, false},   {false, 0x20003A, 525, 0, false},
    {false, 0x20003B, 526, 0, false},   {false, 0x10003, 274, 2, false},    {false, 0x7000000, 624, 0, false},
    {false, 0x7000001, 624, 0, false},  {false, 0x7000002, 625, 0, false},  {false, 0x7000005, 626, 0, false},
    {false, 0x7000006, 628, 0, false},  {false, 0x7000003, 630, 0, false},  {false, 0x7000004, 631, 0, false},
    {false, 0x7000003, 630, 0, false},  {false, 0x7000007, 645, 0, false},  {false, 0x7000008, 646, 0, false},
    {false, 0x7000009, 647, 0, false},  {false, 0x700000A, 622, 0, false},  {false, 0x700000B, 623, 0, false},
    {false, 0x700000C, 632, 0, false},  {false, 0xC, 633, 7, false},        {false, 0xD, 634, 7, false},
};

}  // namespace

GenericActionMap* BunnyPuppet::genericActionsGet(MDF* kit) {
    // 0x100872F0: the global map 0 (0x10273CF0) and the hit map (0x10273EF0, the puppet's +0x94C),
    // filled once (0x100D1490: while the first is empty) from the kit (the variations of each
    // action, 0x100D12F0) and the hit map's 90 keys
    GenericActionMap& map = GenericActionMap::get(0);
    if (map.empty()) {
        for (const auto& entry : kGenericActions) {
            if (entry.replace)
                map.replace(kit, entry.generic, entry.action, entry.category, entry.reuse);
            else
                map.add(kit, entry.generic, entry.action, entry.category, entry.reuse);
        }

        HitActionMap& hits = HitActionMap::get();
        for (const auto& hit : kHitActions) hits.set({hit.level, hit.back, hit.bone, hit.dead, hit.fall}, hit.generic);
    }

    return &map;
}

// rabbids::BunnyPuppet's anti-penetration (0x1008CD50, the first step of the after-physics callback
// 0x100867A0): a zombie's hips pushed out of a keyframed body its limbs lean into.
// docs/gameplay/zombies.md 2.3, docs/deviations.md T309.
namespace {

// The bones that push (the skeleton's bone ids; the arm and leg ones are the hit map's above)
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kLeftHand = 0xB675F36C;
constexpr u32 kRightHand = 0x75F94D30;
constexpr u32 kHips = 0xDED10611;  // the bone the shift moves

// How far from its bone a push reaches: the neck, the hands and forearms, the legs (m)
constexpr f32 kNeckRadius = 0.4f;
constexpr f32 kArmRadius = 0.2f;
constexpr f32 kLegRadius = 0.3f;

// The physics query of the ray: the world's query mask (the one of ZombieNavigation's rays)
constexpr u32 kRayQueryMask = 0x1002;

constexpr f32 kEpsilon = 0.01f;        // DAT_103199f4: a push direction's smallest component
constexpr f32 kScoreMin = 1e-4f;       // DAT_1031afd0
constexpr f32 kReachHeightMin = 0.2f;  // DAT_1031afdc
constexpr f32 kReachRate = 6.0f;       // DAT_1031ee4c
constexpr f32 kShiftRateMin = 3.0f;    // DAT_1031ee40
constexpr f32 kShiftRateStill = 0.5f;  // DAT_10319a04
constexpr f32 kShiftMin = 0.001f;      // DAT_10320588

}  // namespace

void BunnyPuppet::antiPenetrationInit() {
    // The bones' lists of 0x1008E180 (before its tail): +0xAD0 for a body on its feet (the neck 0.4 m,
    // four hand and forearm bones 0.2 m, two leg bones 0.3 m), +0xAE0 for the others (the neck and the
    // four 0.2 m bones); the correction cleared; the pending cast and the ray's and the params' state
    // let go (the ray and the params are the constructor's, 0x10085A50: made here, as the obstacle
    // avoidance's)
    penetrationBones_ = {{kNeck, kNeckRadius},       {kLeftHand, kArmRadius},     {kRightHand, kArmRadius},
                         {kLeftForeArm, kArmRadius}, {kRightForeArm, kArmRadius}, {kLeftLeg, kLegRadius},
                         {kRightLeg, kLegRadius}};
    penetrationBonesLow_ = {{kNeck, kNeckRadius},
                            {kLeftHand, kArmRadius},
                            {kRightHand, kArmRadius},
                            {kLeftForeArm, kArmRadius},
                            {kRightForeArm, kArmRadius}};
    penetrationShift_ = {};
    physics::Interface& physics = *g_physics_Interface;
    if (penetrationResult_) {
        physics.resultRelease(penetrationResult_);  // vt+0xB8
        penetrationResult_ = nullptr;
    }

    if (!penetrationRay_) penetrationRay_ = physics.rayNew();
    if (!penetrationParams_) penetrationParams_ = physics.queryParamsNew();
    penetrationParams_->reset();  // vt+4 ([I] the ray's own vt+4: the stand-in's is set afresh on each cast)
}

void BunnyPuppet::antiPenetrationRelease() {
    if (!g_physics_Interface) return;
    if (penetrationResult_) g_physics_Interface->resultRelease(penetrationResult_);
    if (penetrationParams_) g_physics_Interface->queryParamsRelease(penetrationParams_);
    if (penetrationRay_) g_physics_Interface->rayRelease(penetrationRay_);
    penetrationResult_ = nullptr;
    penetrationParams_ = nullptr;
    penetrationRay_ = nullptr;
}

void BunnyPuppet::antiPenetration(f32 dt) {
    // 0x1008CD50
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& physics = *g_physics_Interface;

    // Which bones push: with the DYN's flag 2 clear, those of the body's stance (the second list in
    // category 7 or 4); with it set, no push-out is measured and the second list stands
    bool measure = false;
    bool low = false;
    if ((ai.DYN_ZDMFlagsGet(dyn_, 0) & 2) == 0) {
        measure = true;
        low = category(7) || category(4);  // 0x102720B0
    } else {
        low = true;
    }

    // The direction the animation's magic box ends in (+0x124): any component past 0.01
    const Gear::Vec3 direction = actions_.mbFinal();
    const bool hasDirection =
        kEpsilon < std::fabs(direction.x) || kEpsilon < std::fabs(direction.y) || kEpsilon < std::fabs(direction.z);

    // The bone whose horizontal offset, taken out to its radius, lies most along the direction (or,
    // without one, is the longest): that offset (x, y; z 0) and the bone's height above the object
    f32 best = 0.0f;

    // (the original's stack, unread unless a bone scored)
    f32 wantedX = 0.0f;
    f32 wantedY = 0.0f;
    f32 wantedZ = 0.0f;
    Gear::Mat4 matrix;

    object->matrixGetM44(&matrix);  // vt+0x3C
    if (measure) {
        const std::vector<PenetrationBone>& bones = low ? penetrationBonesLow_ : penetrationBones_;
        for (const PenetrationBone& bone : bones) {
            Gear::Vec3 position{};
            ai.SKL_GlobalTranslationGet(skeleton(), i64(i32(bone.bone)), &position);
            f32 x = position.x - matrix.m[12];
            f32 y = position.y - matrix.m[13];
            const f32 height = position.z - matrix.m[14];
            f32 length = std::sqrt(y * y + x * x);
            f32 scale = (bone.radius + length) / length;

            x = x * scale;
            y = y * scale;
            const f32 z = scale * 0.0f;
            f32 score;
            if (!hasDirection)
                score = y * y + x * x + z * z;
            else
                score = y * direction.y + x * direction.x + direction.z * z;

            if (best < score) {
                wantedX = x;
                wantedY = y;
                best = score;
                wantedZ = height;
                if (0.0f <= kReachHeightMin - height) wantedZ = kReachHeightMin;
            }
        }
    }

    // The last cast's answer (context 1, read a frame late): the first keyframed body it hit, the
    // reach (+0xAF0) taken out by what the hit lies short of it
    Gear::Vec3 target{};  // the correction wanted (local_34, local_28, local_18)
    if (penetrationResult_ && penetrationResult_->countGet() != 0) {
        const i32 count = penetrationResult_->countGet();
        for (i32 i = 0; i < count; i++) {
            const physics::CastHit* hit = penetrationResult_->hitGet(i);
            if (!hit->bodyKeyframedGet()) continue;  // vt+0x100
            const f32 beyond = hit->distance - std::sqrt(penetrationReach_.y * penetrationReach_.y +
                                                         penetrationReach_.x * penetrationReach_.x);
            target = {penetrationReach_.x * beyond, penetrationReach_.y * beyond, beyond * 0.0f};

            break;
        }
    }

    const Gear::Vec3 shift = penetrationShift_;  // (local_20, local_24, local_1c)
    if (penetrationResult_) {
        physics.resultRelease(penetrationResult_);  // vt+0xB8
        penetrationResult_ = nullptr;
    }

    penetrationParams_->reset();  // vt+4 (and the ray's: the stand-in's is set afresh below)

    // The reach: back to nothing, and, when a bone scored, moved 6 m/s toward the wanted offset (its
    // height the ray's) and the ray cast from the object along it, for the next frame's answer
    const Gear::Vec3 reach = penetrationReach_;
    penetrationReach_ = {};
    if (kScoreMin < best) {
        const f32 dx = wantedX - reach.x;
        const f32 dy = wantedY - reach.y;
        const f32 dz = wantedZ - reach.z;
        f32 inverseLength = dy * dy + dx * dx + dz * dz;  // (the squared length until the next line)

        if (inverseLength != 0.0f) inverseLength = 1.0f / std::sqrt(inverseLength);
        f32 t = dt * kReachRate * inverseLength;
        if (1.0f - t < 0.0f) t = 1.0f;
        f32 clamped = t;
        if (t < 0.0f) clamped = 0.0f;
        if (1.0f - t < 0.0f) clamped = 1.0f;
        penetrationReach_.y = clamped * dy + reach.y;
        penetrationReach_.x = clamped * dx + reach.x;
        penetrationReach_.z = clamped * dz + reach.z;

        // The ray from the object's position, at the reach's height, along the reach (z 0)
        const Gear::Vec3 origin{matrix.m[12], matrix.m[13], penetrationReach_.z};
        const Gear::Vec3 delta{penetrationReach_.x, penetrationReach_.y, 0.0f};
        penetrationRay_->set(&origin, &delta);  // vt+8
        penetrationParams_->queryMaskSet(kRayQueryMask, 0);
        penetrationParams_->ignoreObject(object);  // vt+0xC
        physics::World* world = physics.worldGet(0);
        penetrationRay_->commit();     // vt+0x10
        penetrationParams_->commit();  // vt+8
        if (penetrationResult_) physics.resultRelease(penetrationResult_);
        penetrationResult_ = physics.castRayWorld(1, world, penetrationRay_, 3, penetrationParams_);
    }

    // The shift (+0xAFC) moves toward the wanted one: 0.5 m/s, or with a direction the larger of 3 and
    // twice the maximum speed
    if (target.x != shift.x || target.y != shift.y || target.z != shift.z) {
        f32 rate = kShiftRateStill;
        if (hasDirection) {
            const f32 speed = maxSpeed();  // vt+0xA4
            rate = kShiftRateMin;
            if (kShiftRateMin - speed * 2.0f < 0.0f) rate = speed * 2.0f;
        }

        const f32 dx = target.x - shift.x;
        const f32 dy = target.y - shift.y;
        const f32 dz = target.z - shift.z;
        f32 inverseLength = dy * dy + dx * dx + dz * dz;  // (the squared length until the next line)

        if (inverseLength != 0.0f) inverseLength = 1.0f / std::sqrt(inverseLength);
        f32 t = rate * dt * inverseLength;
        if (1.0f - t < 0.0f) t = 1.0f;
        f32 clamped = t;
        if (t < 0.0f) clamped = 0.0f;
        if (1.0f - t < 0.0f) clamped = 1.0f;
        penetrationShift_ = {clamped * dx + shift.x, clamped * dy + shift.y, clamped * dz + shift.z};
    }

    // The hips moved by it
    if (kShiftMin < std::fabs(penetrationShift_.x) || kShiftMin < std::fabs(penetrationShift_.y) ||
        kShiftMin < std::fabs(penetrationShift_.z)) {
        Gear::Vec3 hips{};
        ai.SKL_GlobalTranslationGet(skeleton(), i64(i32(kHips)), &hips);
        hips = {penetrationShift_.x + hips.x, penetrationShift_.y + hips.y, hips.z + penetrationShift_.z};
        ai.SKL_GlobalTranslationSet(skeleton(), i64(i32(kHips)), &hips);
    }
}

}  // namespace Rabbids
