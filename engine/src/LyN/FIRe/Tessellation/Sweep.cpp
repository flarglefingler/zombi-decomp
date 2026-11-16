#include "FIRe/Tessellation/coverage.h"
#include "FIRe/Tessellation/Sweep.h"

#include <algorithm>
#include <vector>

namespace LyN::FIRe::Tessellation {

namespace {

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

    Sweeper(Arena& a, RegionList& o) : arena(a), out(o) {}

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
    ActiveEdge* e = head;
    while (e) {
        ActiveEdge* next = e->next;
        if (e->yEnd <= row) {
            if (!e->prev) {
                if (head == e) {
                    head = next;
                    if (next) next->prev = nullptr;
                }
            } else {
                e->prev->next = next;
            }

            if (e->next) e->next->prev = e->prev;
            e->next = nullptr;
            e->prev = nullptr;
            e->next = freeList;
            freeList = e;
        }

        e = next;
    }
}

// 0xB3FC40 (every edge), 0xB3FD00 (only an edge that starts where the one before does: the same
// integer x at its start, ActiveEdge::xInt, and the same x before)
void Sweeper::sortPass(bool sameStartOnly) {
    ActiveEdge* before = head;
    if (!before) return;
    for (ActiveEdge* e = before->next; e; e = e->next) {
        const bool misplaced = sameStartOnly
                                   ? (before->xInt == e->xInt && before->xPrev == e->xPrev && e->x < before->x)
                                   : e->x < before->x;

        if (misplaced) {
            coverage().resorts++;

            // take it out of the list
            if (!e->prev) {
                if (head == e) {
                    head = e->next;
                    if (head) head->prev = nullptr;
                }
            } else {
                e->prev->next = e->next;
            }

            if (e->next) e->next->prev = e->prev;
            e->prev = nullptr;
            e->next = nullptr;

            // and put it after the nearest edge to the left that isn't to its right
            bool placed = false;
            for (ActiveEdge* p = before->prev; p; p = p->prev) {
                const bool stop =
                    sameStartOnly ? (p->xInt != e->xInt || p->xPrev != e->xPrev || p->x <= e->x) : p->x <= e->x;
                if (stop) {
                    ActiveEdge* after = p->next;
                    if (after) after->prev = e;
                    e->next = after;
                    e->prev = p;
                    p->next = e;
                    placed = true;

                    break;
                }
            }

            if (!placed) {
                if (head) head->prev = e;
                e->next = head;
                e->prev = nullptr;
                head = e;
            }

            e = before;
        }

        before = e;
    }
}

void Sweeper::addStarting(i32 row) {
    EdgeNode* node = rowAt(row);
    ActiveEdge* at = head;
    while (node) {
        ActiveEdge* e;
        if (freeList) {
            e = freeList;
            freeList = e->next;
        } else {
            arena.actives.emplace_back();
            e = &arena.actives.back();
        }

        e->start(*node, row);
        e->node = node;
        e->xInt = i32(i16(u32(e->xPrev) >> 16));
        if (!at) {
            if (head) head->prev = e;
            e->next = head;
            e->prev = nullptr;
            head = e;
        } else {
            const i32 key = e->x;
            bool atHead = false;
            if (key < at->x) {
                do {
                    at = at->prev;
                    if (!at) {
                        atHead = true;
                        break;
                    }
                } while (key < at->x);
            } else {
                ActiveEdge* n = at->next;
                while (n && n->x < key) {
                    at = n;
                    n = n->next;
                }
            }

            if (atHead) {
                if (head) head->prev = e;
                e->next = head;
                e->prev = nullptr;
                head = e;
            } else {
                ActiveEdge* after = at->next;
                if (after) after->prev = e;
                e->next = after;
                e->prev = at;
                at->next = e;
            }
        }

        node = node->rec->bucketNext;
        at = e;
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
        Region* r = *link;
        Band* latest = r->bands;
        bool sameLeft = latest->left == left;
        bool nearLeft = false;

        if (!sameLeft && latest->left->x1 == left->x0 && latest->left->y1 == left->y0) nearLeft = true;
        bool sameRight = latest->right == right;
        bool nearRight = false;
        if (!sameRight && latest->right->x1 == right->x0 && latest->right->y1 == right->y0) nearRight = true;
        if (int(sameLeft) + int(nearLeft) + int(sameRight) + int(nearRight) == 2) {
            if (!sameLeft || !sameRight) {
                out.bands.emplace_back();
                Band* b = &out.bands.back();
                b->yEnd = y1;
                b->left = left;
                b->right = right;
                b->next = r->bands;
                r->bands = b;
                coverage().bandsContinued++;
            } else {
                latest->yEnd = y1;
                coverage().bandsExtended++;
            }

            *link = r->next;
            r->next = building;
            building = r;
            return;
        }

        link = &r->next;
    }

    coverage().regionsNew++;
    out.regions.emplace_back();
    Region* r = &out.regions.back();
    out.bands.emplace_back();
    Band* b = &out.bands.back();
    r->yStart = y0;
    r->bands = b;
    r->next = building;
    building = r;
    b->yEnd = y1;
    b->left = left;
    b->right = right;
    b->next = nullptr;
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
    if (level >= 2) coverage().windingFlushes++;
    ActiveEdge* current = head;
    if (level < 2) {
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
    Sweeper sw(arena, out);
    i32 ymin = 0x7FFFFFFF;
    i32 ymax = 0;

    for (EdgeNode* n = edges; n; n = n->order) {
        if (!n->rec) {
            arena.recs.emplace_back();
            n->rec = &arena.recs.back();
            n->rec->init(n, tolerance);
        }

        if (n->y0 < ymin) ymin = n->y0;
        if (ymax < n->y1) ymax = n->y1;
    }

    sw.base = ymin;
    sw.rows.assign(size_t(ymax - ymin) + 1, nullptr);
    for (EdgeNode* n = edges; n; n = n->order) {
        const i32 at = std::max(0, n->y0 - ymin);
        n->rec->bucketNext = sw.rows[size_t(at)];
        sw.rows[size_t(at)] = n;
    }

    i32 lastFlush = ymin;
    i32 row = ymin;
    i32 nextRowRaw = (ymin + 1) << 16;

    for (; row < ymax; row++, nextRowRaw += 0x10000) {
        bool doFlush = sw.rowAt(row) != nullptr;
        if (doFlush) coverage().startFlushes++;
        if (!doFlush && sw.head) {
            // an edge ends here, or two are out of order
            for (ActiveEdge* e = sw.head; e && !doFlush; e = e->next) doFlush = e->yEnd <= row;
            if (doFlush) coverage().endFlushes++;
            if (!doFlush) {
                for (ActiveEdge* e = sw.head; e && e->next && !doFlush; e = e->next) doFlush = e->x > e->next->x;
                if (doFlush) coverage().orderFlushes++;
            }
        }

        if (doFlush && row > ymin) {
            sw.sortPass(true);
            sw.flush(lastFlush << 16, row << 16);
            lastFlush = row;
        } else if (doFlush) {
            lastFlush = row;
        }

        sw.removeEnded(row);
        sw.sortPass(false);
        sw.addStarting(row);

        // every active edge to the next row
        for (ActiveEdge* e = sw.head; e; e = e->next) {
            if (e->type == 1) {
                e->xPrev = e->x;
                e->x += e->f8;
            } else if (e->type == 2) {
                e->advanceTo(nextRowRaw);
            }
        }
    }

    if (row > ymin) sw.flush(lastFlush << 16, row << 16);

    // the regions that ended, then the ones still open
    sw.closeOpen();
    for (Region* r = sw.done; r; r = r->next) {
        Band* reversed = nullptr;
        for (Band* b = r->bands; b;) {
            Band* next = b->next;
            b->next = reversed;
            reversed = b;
            b = next;
        }

        r->bands = reversed;
    }

    out.head = sw.done;
    return out.head != nullptr;
}

}  // namespace LyN::FIRe::Tessellation
