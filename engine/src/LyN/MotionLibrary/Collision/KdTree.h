#pragma once

#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Collision/CollisionFilter.h"
#include "MotionLibrary/Math.h"

// KdTree (header): the broadphase's k-d tree of the exe ("Dynamic tree multi-threaded broad phase", constructor
// 0x8E2610 over the base 0x911400, vtable 0xCB2900; docs/formats/motion_library.md 8.3), in the exe's own layout so
// that the order of its lists, the order of its walks and its rebuilds are the exe's:
//   - a node (0x40 bytes) holds a box, the two children, two lists of items (the movable proxies' and the static
//     ones') and the plane that splits it; an item (0x10 bytes) holds a proxy, its neighbours in its node's list and
//     its node. Index 0 of both arrays is the "none" index.
//   - the proxies join a flat list until the first update, which builds the tree from it (0x9150E0); then each joins
//     the node its box fits (0x911E10); an update (0x916A60) moves the proxies that left their boxes (0x9160C0,
//     0x914E50), splits the leaves holding more than three proxies (0x915E10) and collapses the empty ones
//     (0x915710), and balances (0x914F30).
//   - a static node with at least three static proxies keeps one box over them (a "cell", 0x916760), so a walk skips
//     the static list when the query misses it.
//   - the walks take the proxies a box (0x9132D0) or a segment (0x913A60) meets, in the order of the exe's walk:
//     the ancestors of the node the last walk ended in, bottom up, then the path down to the node that holds the
//     whole box, then that node's subtree.
// [I] The exe's refit runs on worker threads (its jobs take the subtrees two levels down, 0x8E3B90, 0x8E3B30) and the
// moves that leave a job's subtree wait in a list for the end; here the jobs run in the order they were queued, one
// thread's order, which is the exe's with one worker (docs/deviations.md).

namespace LyN::MotionLibrary {

class Body;
class Entity;

// A walk's filter (the record's +0x10 block, 0x8E0FC0): the flags 0x200 (cloth only) and 0x400 (no cloth), the
// any-mask of the proxies' query flags or, with 0x80000000, the cast shape's masks against the proxy's (0x90F2B0)
struct KdFilter {
    static constexpr u32 kClothOnly = 0x200;
    static constexpr u32 kNoCloth = 0x400;
    static constexpr u32 kByGroups = 0x80000000;

    u32 flags = 0;
    u64 any = ~0ull;
    FilterMasks masks;                // +8, with kByGroups
    const Entity* entity = nullptr;   // +0x38, with kByGroups

    bool passes(const Body& body) const;  // 0x8E0FC0
};

// What a walk asks of the boxes it meets: a node's (the walk goes below it when it meets), a node's static box (its
// static list is walked when it meets) and a proxy's (it is taken when it meets). The box walk's tests are 0x9103E0's
// and 0x9132D0's, the segment walk's one SAT of a segment against a box (0x913A60, 0x9109F0).
class KdProbe {
public:
    virtual ~KdProbe() = default;
    virtual bool node(const Aabb& box) const = 0;
    virtual bool cell(const Aabb& box) const = 0;
    virtual bool proxy(const Aabb& box) const = 0;
};

// A node (0x40 bytes)
struct KdNode {
    u32 parent = 0;           // +0 (a free node: the next free node)
    Aabb box;                 // +4
    u32 child[2] = {0, 0};    // +0x1C, +0x20
    u32 dynamicHead = 0;      // +0x24: the first item of the movable proxies' list
    u32 dynamicCount = 0;     // +0x28
    u32 staticHead = 0;       // +0x2C
    u32 staticCount = 0;      // +0x30
    f32 split = 0;            // +0x34
    u32 axis = 0;             // +0x38: 1, 2 or 3 (x, y, z); 0 a leaf
    u16 flag = 0;             // +0x3C: balance's mark (1 the subtree holds no movable proxy); 0x3A94 a free node
    u16 cell = 0;             // +0x3E: the index of the static box (0: none)
};

// An item (0x10 bytes)
struct KdItem {
    Body* body = nullptr;  // +0 the proxy (null: free)
    u32 previous = 0;      // +4 (a free item: the next free item)
    u32 next = 0;          // +8
    u32 node = 0;          // +0xC
};

class KdTree {
public:
    static constexpr u16 kFreeNode = 0x3A94;

    KdTree();

    // vt+4 (0x912070): a proxy joins the flat list, or the tree once it is built (0x911F30, 0x911E10)
    void add(Body& body);

    // vt+8's half (0x9154B0): the proxy leaves the flat list or the tree (0x9153B0)
    void remove(Body& body);

    // vt+0x54 (0x8E2B10): a proxy moved, a static one or not
    void moved(bool isStatic) { dirty_ |= isStatic ? 2 : 1; }

    // vt+0x38 / 0x916A60 with the world's step stamp (+4): the build of the first call, then the update of a moved
    // tree
    void update(u32 step);

    // vt+0x44 (0x9132D0): the proxies whose box meets `box` and that pass `filter`, in the walk's order (the caller
    // brings the tree up to date first, vt+0x38 / 0x914F10)
    void walkBox(const Aabb& box, const KdFilter& filter, std::vector<Body*>& out);

    // vt+0x40 (0x913A60): the proxies a box of half extents `extents` swept from `origin` along `direction` over
    // `length` meets (a point's sweep for a ray)
    void walkSegment(Vec3 origin, Vec3 direction, f32 length, const KdFilter& filter, Vec3 extentsMin, Vec3 extentsMax,
                     std::vector<Body*>& out);

    // The structure, for the check against the exe (tools/motion_tree_golden.py): words of the nodes and items
    void dump(std::vector<u32>& words) const;

    bool built() const { return built_; }

    // How many times each kind of change happened (the check's coverage)
    struct Counts {
        u32 splits = 0, collapses = 0, rotations = 0, moves = 0, cells = 0;
    };
    const Counts& counts() const { return counts_; }

private:
    friend class KdTreeCheck;

    // nodes and items (KdTree.cpp)
    u32 newNode(const Aabb& box, u32 parent);               // 0x912220
    void freeNode(u32 index);                               // 0x9130B0
    u32 newItem();                                          // 0x911E10's allocation
    void freeItem(u32 index);                               // 0x9153B0's release
    u32 findNode(const Aabb& box, u32 node) const;          // 0x915BD0
    void moveItem(u32 item, u32 node);                      // 0x914D60 (vt+0x60 with no wait)
    void ascendItem(u32 item, u32 root);                    // 0x914E50
    void insert(Body& body);                                // 0x911E10
    void refit(u32 node, u32 root, u32 depth);              // 0x9160C0
    void refitAll();                                        // 0x8E3B90
    void rehome(u32 node);                                  // 0x912300

    // cells (KdTreeCells.cpp)
    void mergeStatic(u32 node, const Body& body);           // 0x916940
    void rebuildCell(u32 node);                             // 0x916760
    u32 takeCell();                                         // 0x9121E0
    void giveCell(u32 cell);

    // splits and balance (KdTreeSplit.cpp)
    static u32 chooseAxis(Body* const* bodies, u32 count, f32& split);  // 0x9126B0
    void maintain(u32 node);                                // 0x916420
    void split(u32 node);                                   // 0x915E10
    void collapse(u32 node);                                // 0x915710
    void propagateBounds(u32 node);                         // 0x9164B0
    u32 balance(u32 node);                                  // 0x914F30
    u32 rotateRight(u32 node, u32 left, u32 right);         // 0x915AC0
    u32 rotateLeft(u32 node, u32 left, u32 right);          // 0x9159B0

    // the first build (KdTreeBuild.cpp)
    void build(u32 node, Body** bodies, u32 count, u32 depth);       // 0x9150E0
    void fill(u32 node, Body** bodies, u32 count, u32 depth);        // 0x911A70

    // walks (KdTreeWalk.cpp, KdTreeSegment.cpp): the walk of 0x9132D0 and 0x913A60 over the boxes `probe` tests, the
    // query's own box (the segment's, widened) taking it to the node it starts in
    void walk(const Aabb& box, const KdFilter& filter, const KdProbe& probe, std::vector<Body*>& out);
    void gather(u32 node, const KdFilter& filter, const KdProbe& probe, std::vector<Body*>& out) const;

    std::vector<KdNode> nodes_;
    std::vector<KdItem> items_;
    u32 freeNode_ = 0;  // +0x50
    u32 freeItem_ = 0;  // +0x54
    u32 lastNode_ = 1;  // +0x4C: the node the last walk ended in

    struct Cell {
        Aabb box;
        u32 next = 0;  // the free list's link
    };
    std::vector<Cell> cells_;  // +0xC4, 64 cells
    u32 freeCell_ = 0;  // +0x6C4: a cell index + 1 (0: none)

    std::vector<Body*> flat_;  // +0x28
    bool built_ = false;  // +0x24
    u8 dirty_ = 0;  // +0x25: 1 a movable proxy moved, 2 a static one
    u16 depth_ = 0;  // +0x26
    u32 step_ = 0;  // +4
    Counts counts_;

    struct Move {
        u32 item;
        u32 node;
    };
    std::vector<Move> waiting_;  // +0x7E4: the moves that left a job's subtree
    std::vector<u32> jobs_;  // +0x7D4: the nodes two levels down
};

}  // namespace LyN::MotionLibrary
