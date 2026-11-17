// Sweep: the exe's sweep of a fill's edges over integer rows (0xB3F210; docs/formats/fire.md 8.7, item 4). `sweep`
// walks the rows top to bottom with a list of the active edges kept by x; where an edge starts, an edge ends or two
// are out of order, the row is flushed: the fill rule pairs the active edges into trapezoids, and each pair becomes a
// band of the region its edges continue, or of a new one. The `Sweeper` below is the exe's local object and the
// context 0xB3F1E0 makes (its methods are the exe's routines 0xB3FBD0 to 0xB3F680); `RegionList` (Sweep.h) is what a
// fill's sweep leaves for the triangulation of Strip.cpp.
// Specified by docs/formats/fire.md 8.7 (checked to the bit by `zd_fire --tess-check`).
#include "FIRe/Tessellation/Mesh.h"
#include "FIRe/Tessellation/Sweep.h"

#include <algorithm>
#include <vector>

namespace LyN::FIRe::Tessellation {

namespace {

// 16.16 fixed point: an integer row is the row << 16, and a row further down is 0x10000 more
constexpr int kSweepFixedShift = 16;
constexpr i32 kSweepRowStep = 0x10000;

// 0xB3F210: where the lowest row is looked for from (the largest 32-bit integer)
constexpr i32 kSweepNoRowYet = 0x7FFFFFFF;

// EdgeNode::level, the fill rule: 1 even-odd, 2 winding (a flush of level 2 or more pairs by the sum of directions)
constexpr u8 kSweepWindingLevel = 2;

// ActiveEdge::type (+0x36): 0 vertical, 1 line, 2 curve; a vertical edge has nothing to advance
constexpr u8 kSweepEdgeLine = 1;
constexpr u8 kSweepEdgeCurve = 2;

// 0xB3F680: a side of a pair continues a region's last band when it is the very same edge or the edge that starts where
// the band's edge ends (never both: the second is only tested when the first fails), so a count of 2 over the four
// tests means both sides continue the band
constexpr int kSweepSidesContinued = 2;

// The sweep's state (the local object of 0xB3F210 and the context 0xB3F1E0 makes)
struct Sweeper {
    Arena& arena;
    RegionList& out;
    std::vector<EdgeNode*> rows;  // the edges starting in each row, from the row `base`
    i32 base = 0;
    ActiveEdge* head = nullptr;      // the active edges, left to right
    ActiveEdge* freeList = nullptr;  // finished ones, kept to reuse
    Region* open = nullptr;          // ctx[3]: the regions the last flush left open
    Region* building = nullptr;      // ctx[4]: the regions this flush continues or starts
    Region* done = nullptr;          // ctx[5]: the regions that ended

    Sweeper(Arena& edgeArena, RegionList& regions) : arena(edgeArena), out(regions) {}

    EdgeNode*& rowAt(i32 row) { return rows[size_t(row - base)]; }

    // 0xB3FBD0: the edges that end at or before `row` leave the list
    void removeEnded(i32 row);

    // 0xB3FC40, 0xB3FD00: one pass of insertion where an edge is left of the one before it
    void sortPass(bool sameStartOnly);

    // 0xB3FAD0: the edges starting at `row` join the list, each at its place by x
    void addStarting(i32 row);

    // 0xB3F8B0: the active edges paired by the fill rule over [y0, y1)
    void flush(i32 y0, i32 y1);

    // 0xB3F680: a pair's trapezoid over [y0, y1), joined to the region it continues or a new one
    void addPair(i32 y0, i32 y1, EdgeNode* left, EdgeNode* right);

    // 0xB3F9E0: the regions the flush didn't continue are done, the ones it did stay open
    void closeOpen();
};

void Sweeper::removeEnded(i32 row) {
    ActiveEdge* edge = head;
    while (edge) {
        ActiveEdge* following = edge->next;
        if (edge->yEnd <= row) {
            if (!edge->prev) {
                if (head == edge) {
                    head = following;
                    if (following) following->prev = nullptr;
                }
            } else {
                edge->prev->next = following;
            }

            if (edge->next) edge->next->prev = edge->prev;
            edge->next = nullptr;
            edge->prev = nullptr;
            edge->next = freeList;
            freeList = edge;
        }

        edge = following;
    }
}

// 0xB3FC40 (every edge), 0xB3FD00 (only an edge that starts where the one before does: the same
// integer x at its start, ActiveEdge::xInt, and the same x before)
void Sweeper::sortPass(bool sameStartOnly) {
    ActiveEdge* before = head;
    if (!before) return;

    for (ActiveEdge* edge = before->next; edge; edge = edge->next) {
        const bool misplaced = sameStartOnly
                                   ? (before->xInt == edge->xInt && before->xPrev == edge->xPrev && edge->x < before->x)
                                   : edge->x < before->x;

        if (misplaced) {
            coverage().resorts++;

            // take it out of the list
            if (!edge->prev) {
                if (head == edge) {
                    head = edge->next;
                    if (head) head->prev = nullptr;
                }
            } else {
                edge->prev->next = edge->next;
            }

            if (edge->next) edge->next->prev = edge->prev;
            edge->prev = nullptr;
            edge->next = nullptr;

            // and put it after the nearest edge to the left that isn't to its right
            bool placed = false;
            for (ActiveEdge* leftward = before->prev; leftward; leftward = leftward->prev) {
                const bool stop = sameStartOnly ? (leftward->xInt != edge->xInt || leftward->xPrev != edge->xPrev ||
                                                   leftward->x <= edge->x)
                                                : leftward->x <= edge->x;

                if (stop) {
                    ActiveEdge* after = leftward->next;
                    if (after) after->prev = edge;
                    edge->next = after;
                    edge->prev = leftward;
                    leftward->next = edge;
                    placed = true;

                    break;
                }
            }

            if (!placed) {
                if (head) head->prev = edge;
                edge->next = head;
                edge->prev = nullptr;
                head = edge;
            }

            edge = before;
        }

        before = edge;
    }
}

void Sweeper::addStarting(i32 row) {
    EdgeNode* node = rowAt(row);
    ActiveEdge* cursor = head;
    while (node) {
        ActiveEdge* edge;
        if (freeList) {
            edge = freeList;
            freeList = edge->next;
        } else {
            arena.actives.emplace_back();
            edge = &arena.actives.back();
        }

        edge->start(*node, row);
        edge->node = node;
        edge->xInt = i32(i16(u32(edge->xPrev) >> kSweepFixedShift));
        if (!cursor) {
            if (head) head->prev = edge;
            edge->next = head;
            edge->prev = nullptr;
            head = edge;
        } else {
            const i32 startX = edge->x;
            bool atHead = false;
            if (startX < cursor->x) {
                do {
                    cursor = cursor->prev;
                    if (!cursor) {
                        atHead = true;
                        break;
                    }
                } while (startX < cursor->x);
            } else {
                ActiveEdge* following = cursor->next;
                while (following && following->x < startX) {
                    cursor = following;
                    following = following->next;
                }
            }

            if (atHead) {
                if (head) head->prev = edge;
                edge->next = head;
                edge->prev = nullptr;
                head = edge;
            } else {
                ActiveEdge* after = cursor->next;
                if (after) after->prev = edge;
                edge->next = after;
                edge->prev = cursor;
                cursor->next = edge;
            }
        }

        node = node->rec->bucketNext;
        cursor = edge;
    }
}

void Sweeper::closeOpen() {
    if (!done) {
        done = open;
    } else {
        Region* last = done;
        while (last->next) last = last->next;
        last->next = open;
    }

    open = building;
    building = nullptr;
}

void Sweeper::addPair(i32 y0, i32 y1, EdgeNode* left, EdgeNode* right) {
    Region** link = &open;
    while (*link) {
        Region* region = *link;
        Band* latest = region->bands;
        bool sameLeft = latest->left == left;
        bool nearLeft = false;

        if (!sameLeft && latest->left->x1 == left->x0 && latest->left->y1 == left->y0) nearLeft = true;
        bool sameRight = latest->right == right;
        bool nearRight = false;
        if (!sameRight && latest->right->x1 == right->x0 && latest->right->y1 == right->y0) nearRight = true;
        if (int(sameLeft) + int(nearLeft) + int(sameRight) + int(nearRight) == kSweepSidesContinued) {
            if (!sameLeft || !sameRight) {
                out.bands.emplace_back();
                Band* band = &out.bands.back();
                band->yEnd = y1;
                band->left = left;
                band->right = right;
                band->next = region->bands;
                region->bands = band;
                coverage().bandsContinued++;
            } else {
                latest->yEnd = y1;
                coverage().bandsExtended++;
            }

            *link = region->next;
            region->next = building;
            building = region;
            return;
        }

        link = &region->next;
    }

    coverage().regionsNew++;
    out.regions.emplace_back();
    Region* region = &out.regions.back();
    out.bands.emplace_back();
    Band* band = &out.bands.back();
    region->yStart = y0;
    region->bands = band;
    region->next = building;
    building = region;
    band->yEnd = y1;
    band->left = left;
    band->right = right;
    band->next = nullptr;
}

void Sweeper::flush(i32 y0, i32 y1) {
    if (!head) {
        closeOpen();
        return;
    }

    struct Pair {
        EdgeNode* left;
        EdgeNode* right;
    };

    std::vector<Pair> pairs;  // oldest first; the exe takes them newest first
    const u8 level = head->node->level;
    coverage().flushes++;
    if (level >= kSweepWindingLevel) coverage().windingFlushes++;
    ActiveEdge* current = head;
    if (level < kSweepWindingLevel) {
        // even-odd: the active edges in pairs
        bool toggle = true;
        for (ActiveEdge* next = head->next; next; next = next->next) {
            toggle = !toggle;
            if (!toggle) pairs.push_back({current->node, next->node});
            current = next;
        }
    } else {
        // winding: a pair where the sum of the directions comes back to 0; the walk goes on from
        // the edge after it, whose direction the next step adds again
        i32 sum = current->node->direction;
        for (ActiveEdge* next = head->next; next; next = next->next) {
            sum += next->node->direction;
            if (sum == 0) {
                pairs.push_back({current->node, next->node});
                current = next->next;
            }
        }
    }

    for (size_t i = pairs.size(); i-- > 0;) addPair(y0, y1, pairs[i].left, pairs[i].right);
    closeOpen();
}

}  // namespace

bool sweep(Arena& arena, EdgeNode* edges, i32 tolerance, RegionList& out) {
    Sweeper sweeper(arena, out);
    i32 ymin = kSweepNoRowYet;
    i32 ymax = 0;

    for (EdgeNode* node = edges; node; node = node->order) {
        if (!node->rec) {
            arena.recs.emplace_back();
            node->rec = &arena.recs.back();
            node->rec->init(node, tolerance);
        }

        if (node->y0 < ymin) ymin = node->y0;
        if (ymax < node->y1) ymax = node->y1;
    }

    sweeper.base = ymin;
    sweeper.rows.assign(size_t(ymax - ymin) + 1, nullptr);
    for (EdgeNode* node = edges; node; node = node->order) {
        const i32 rowIndex = std::max(0, node->y0 - ymin);
        node->rec->bucketNext = sweeper.rows[size_t(rowIndex)];
        sweeper.rows[size_t(rowIndex)] = node;
    }

    i32 lastFlush = ymin;
    i32 row = ymin;
    i32 nextRowRaw = (ymin + 1) << kSweepFixedShift;

    for (; row < ymax; row++, nextRowRaw += kSweepRowStep) {
        bool doFlush = sweeper.rowAt(row) != nullptr;
        if (doFlush) coverage().startFlushes++;
        if (!doFlush && sweeper.head) {
            // an edge ends here, or two are out of order
            for (ActiveEdge* edge = sweeper.head; edge && !doFlush; edge = edge->next) doFlush = edge->yEnd <= row;
            if (doFlush) coverage().endFlushes++;
            if (!doFlush) {
                for (ActiveEdge* edge = sweeper.head; edge && edge->next && !doFlush; edge = edge->next)
                    doFlush = edge->x > edge->next->x;
                if (doFlush) coverage().orderFlushes++;
            }
        }

        if (doFlush && row > ymin) {
            sweeper.sortPass(true);
            sweeper.flush(lastFlush << kSweepFixedShift, row << kSweepFixedShift);
            lastFlush = row;
        } else if (doFlush) {
            lastFlush = row;
        }

        sweeper.removeEnded(row);
        sweeper.sortPass(false);
        sweeper.addStarting(row);

        // every active edge to the next row
        for (ActiveEdge* edge = sweeper.head; edge; edge = edge->next) {
            if (edge->type == kSweepEdgeLine) {
                edge->xPrev = edge->x;
                edge->x += edge->f8;
            } else if (edge->type == kSweepEdgeCurve) {
                edge->advanceTo(nextRowRaw);
            }
        }
    }

    if (row > ymin) sweeper.flush(lastFlush << kSweepFixedShift, row << kSweepFixedShift);

    // the regions that ended, then the ones still open
    sweeper.closeOpen();
    for (Region* region = sweeper.done; region; region = region->next) {
        Band* reversed = nullptr;
        for (Band* band = region->bands; band;) {
            Band* next = band->next;
            band->next = reversed;
            reversed = band;
            band = next;
        }

        region->bands = reversed;
    }

    out.head = sweeper.done;
    return out.head != nullptr;
}

}  // namespace LyN::FIRe::Tessellation
