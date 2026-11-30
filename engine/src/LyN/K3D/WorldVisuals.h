#pragma once

#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Types.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// WorldVisuals: what the scene needs from the K3D side that belongs to no one class.
//   worldVisuals, stateVisuals: the visual instances (.vii) of a level's objects, to prepare while it loads.
//   RenderGlobals and the K3D_* natives that set them: the ratio, the cleared uncovered screen, the LOD offset.
//   renderListKey, renderListDepth, renderListSort: the order the exe sorts a view's draw lists in.
// Was: world_visuals.h / world_visuals.cpp, natives.h / natives.cpp (the K3D_* natives of the render globals),
// render_list.h / render_list.cpp.
// Specified in docs/formats/render_order.md and docs/performance_report.md.

namespace LyN::K3D {

// The visual instances (.vii keys) of every object the worlds list and of the objects their gamecode
// instances' values name (a manager's .reflx lists the objects it spawns from), in order, each once: the
// zombies' heads and accessories are not in the scene, and their visuals are made the first
// time one shows (a frame of 17 to 28 ms each: docs/performance_report.md, F13). The renderer prepares
// these while the level loads (Scene::kitVisuals).
std::vector<u32> worldVisuals(const LyN::BigFile::Library& library, const std::vector<u32>& worldKeys,
                              bool withOutfits = false);

// The visuals of a level state's zombie kit (wor::zombieKitWorlds), by worldVisuals: the heads and the
// accessories. Not the outfits' body parts, which the puppets' tables (.tbl, .grp) name, unless
// ZD_PREWARM_OUTFITS is set (off by default, an experiment and a switch to try): prepared too, the Front Gates
// kit's parts are 117 more visuals and 242 more materials, +410 MiB at the first frame and +3.8 billion
// instructions at the load, and the first-use stalls of the horde's first 600 frames fall from 46 (496 ms) to 16
// (144 ms). Which of them a state's zombies will wear is the gamecode's choice (its family table, the weights and
// the random table), so the kit's list is the best the data says without it. Not the player's own puppet either,
// which the gamecode picks from the profile (docs/performance_report.md, section 15.2).
std::vector<u32> stateVisuals(const LyN::BigFile::Library& library, u32 state);

// The K3D_* natives of the AI function table (Abi/AiFunctionTable.h) that set the renderer's
// globals; the views manager's init and update call them (rabbids::ViewportManager, 0x102E09A0,
// 0x102E0A60). The renderer reads them: the ratio lays the game's viewport in the window
// (View.h), and the uncovered part of the screen is cleared to the colour every frame.
// 603, exe 0x6BE560: the render's ratio (DAT_00D93F68 +4), the AI integer's low word
void K3D_RatioSet(i64 ratio);

// 2413, exe 0x6BE350 -> 0x479180: the screen's uncovered part cleared (+0x2E4: on unless both of
// the integer's words are 0) with that colour (+0x2E8)
void K3D_ClearUncoveredScreenSet(i64 on, u32 colour);

// 2426, exe 0x6BE470: the levels of detail's offset (DAT_00D9717C, a byte)
void K3D_LodOffsetSet(i64 offset);

constexpr u32 kDefaultRatio = 3;  // the display object's constructor (0x48D200) sets +4 to 3

struct RenderGlobals {
    u32 ratio = kDefaultRatio;  // the display object's constructor (0x48D200) sets +4 to 3
    bool clearUncovered = false;
    u32 clearColour = 0;
    u8 lodOffset = 0;
};

const RenderGlobals& renderGlobals();

// The render thread draws a frame with the globals the frame was handed over with, not the ones the game's natives change
// while it draws (docs/after-finishing/render-thread.md 2.2): while a scope lives on a thread, renderGlobals() answers with
// its copy there
class RenderGlobalsScope {
public:
    explicit RenderGlobalsScope(const RenderGlobals& globals);
    ~RenderGlobalsScope();
    RenderGlobalsScope(const RenderGlobalsScope&) = delete;
    RenderGlobalsScope& operator=(const RenderGlobalsScope&) = delete;

private:
    const RenderGlobals* previous_;
};

// A view's draw lists and the order the exe sorts them in (docs/formats/render_order.md, 3): the
// G-buffer list (view +0x10, front to back), the transparency list (+0xEB0, back to front) and the
// others of 0x4A9C40 all go through one sort, 0x4A9F40, which keys each item (0x4D10D0) and sorts the
// keys with 0x4A6BA0. The functions here are those two steps; the lists' contents (an item is a
// render instance: all its draw records are drawn together, 0x480EF0) are the renderer's.
// 0x4D10D0 (the render instance's vt+0x2C) after the item's depth is known: the depth's float bits
// shifted right three, with the item's ZList (+0x92) in the top three bits. A depth behind the
// camera is negative, its sign bit lands in bit 28, so such an item sorts after every item of its
// ZList in front of the camera, whatever the list's direction.
u32 renderListKey(f32 depth, u8 zList);

// The depth 0x4D10D0 keys: the item's centre along the view axis, `x * m02 + y * m12 + z * m22 + m32`
// in the exe's order of operations (the view matrix's third column: the camera's forward axis and the
// translation -dot(position, forward)); for a back-to-front list (the list's sign field +0x14 below
// zero) `2 * far - depth` (0x4A9F40: `far` is the camera's +0x11C times 2.0, DAT_00D250D8).
f32 renderListDepth(Gear::Vec3 centre, Gear::Vec3 forward, f32 translation, bool backToFront, f32 farTwice);

// 0x4A6BA0 over keys in collection order: the entries' order after the sort, as indices into
// `keys`. Fewer than 60 entries go through the exchange sort 0x4A6C30 (each entry in turn against
// every later one, swapped when the later key is smaller: the later of two equal keys can end up
// first); 60 or more through the four-pass byte radix sort 0x4A7860 / 0x4A7790 / 0x4A7930 /
// 0x4A7A00 (stable: equal keys keep their order).
std::vector<u32> renderListSort(const std::vector<u32>& keys);

// The place of a render item in a view's collection (0x47D820): the first pair of the traversal that reaches the item
// (the high word), then the item's index in that pair's sector array (the low word; K3D/SectorItems.h). An item with
// no place (the engine can't tell which sector array holds it) has none.
inline constexpr u64 kNoCollectionRank = ~0ull;
constexpr u64 collectionRank(u32 pair, u32 index) { return (u64(pair) << 32) | index; }

// The items of a list in the order the view collected them, from their collection ranks (entry i of `ranks` is the
// item at position i of the list as the engine built it): the items with a rank take their places in rank order, and
// the items with none stay where they are. Returns the new order as indices into the old.
std::vector<u32> collectionOrder(const std::vector<u64>& ranks);

}  // namespace LyN::K3D
