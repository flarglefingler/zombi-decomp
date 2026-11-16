#include "FIRe/Tessellation/ShapePaths.h"

#include <deque>

namespace LyN::FIRe::Tessellation {

namespace {

// 0x18 bytes: the edge's end, its control point (the middle for a line), 0 curve / 1 line / 0xFF
// the start of a path, and the next edge
struct PEdge {
    i32 x = 0, y = 0;
    i32 cx = 0, cy = 0;
    u8 flag = 0;
    PEdge* next = nullptr;
};

// 0xC bytes: a chain of edges from `head` (the start point) to `tail`
struct PPath {
    PEdge* head = nullptr;
    PEdge* tail = nullptr;
    PPath* next = nullptr;
};

// 0x14 bytes: one style's paths, `closed` and `open` (0xB4E5F0)
struct Entry {
    i32 id = 0;
    PPath* closed = nullptr;
    PPath* open = nullptr;
    Entry* next = nullptr;
    u8 flags = 0;  // +0x12: 1 a line, 0x20 shares an edge
};

// where a style's edges are being added: the open path that ends where the pen is, and the style
struct Slot {
    PPath* path = nullptr;
    Entry* entry = nullptr;
};

struct Point {
    i32 x = 0, y = 0;
    bool operator==(const Point& o) const { return x == o.x && y == o.y; }
};

class Builder {
public:
    // 0xB4DEF0: the three styles at a pen position (fill0's, fill1's and the line's ids)
    void setStyles(Point pos, const i32 ids[3]) {
        int i = 0;
        if (ids[0] == ids[1]) {
            slots_[0].entry = nullptr;
            slots_[1].entry = nullptr;
            i = 2;
        }

        for (; i < 3; i++) {
            if (ids[i] == 0) {
                slots_[i].entry = nullptr;
                continue;
            }

            Entry* entry = entryFor(ids[i]);
            entry->flags = i == 2;
            findPath(slots_[i], pos, entry);
        }

        cur_ = pos;
    }

    // 0xB4DDC0 (a curve) and 0xB4DE50 (a line)
    void addEdge(bool curve, Point control, Point end) {
        if (end == cur_) return;
        for (Slot& slot : slots_) {
            if (!slot.entry) continue;
            edges_.emplace_back();
            PEdge* e = &edges_.back();
            e->x = end.x;
            e->y = end.y;
            if (curve) {
                e->cx = control.x;
                e->cy = control.y;
                e->flag = 0;
            } else {
                e->cx = (end.x + cur_.x) >> 1;
                e->cy = (cur_.y + end.y) >> 1;
                e->flag = 1;
            }

            append(slot, e);
        }

        cur_ = end;
    }

    // after an edge: a style that has a fill on each side has an edge shared with another
    void markShared() {
        if (slots_[0].entry && slots_[1].entry) {
            slots_[0].entry->flags |= 0x20;
            slots_[1].entry->flags |= 0x20;
        }
    }

    // 0xB4E6E0: the open paths of a style that join end to end become one
    void join() {
        for (Entry* e = first_; e; e = e->next) {
            PPath** a = &e->open;
            while (*a) {
                bool merged = false;
                for (PPath** b = &(*a)->next; *b; b = &(*b)->next) {
                    if (!joinPaths(*a, *b)) continue;
                    *b = (*b)->next;
                    PPath* path = *a;
                    if (path->head->x == path->tail->x && path->head->y == path->tail->y) {
                        *a = path->next;
                        path->next = e->closed;
                        e->closed = path;
                    }

                    a = &e->open;
                    merged = true;
                    break;
                }

                if (!merged) a = &(*a)->next;
            }
        }
    }

    // 0xB4DFB0: the records, one per style id up to the last style with edges
    std::vector<FillPaths> layout() const {
        i32 count = 0;
        for (Entry* e = first_; e; e = e->next) count = e->id;
        std::vector<FillPaths> out;
        out.resize(size_t(count));

        for (Entry* e = first_; e; e = e->next) {
            FillPaths& rec = out[size_t(e->id - 1)];
            rec.flags = e->flags;
            if (e->open) rec.flags |= 2;
            bool curves = false, lines = false;
            for (int pass = 0; pass < 2; pass++) {
                for (PPath* p = pass == 0 ? e->open : e->closed; p; p = p->next) {
                    Path path;
                    path.x0 = p->head->x;
                    path.y0 = p->head->y;
                    for (PEdge* edge = p->head->next; edge; edge = edge->next) {
                        PathNode n;
                        if (edge->flag == 0) {
                            n.cx = edge->cx;
                            n.cy = edge->cy;
                            curves = true;
                        } else {
                            n.cx = edge->x;
                            n.cy = edge->y;
                            lines = true;
                        }

                        n.ex = edge->x;
                        n.ey = edge->y;
                        path.nodes.push_back(n);
                    }

                    rec.paths.push_back(std::move(path));
                }
            }

            if (curves) rec.flags |= 4;
            if (lines) rec.flags |= 8;
        }

        return out;
    }

private:
    // 0xB4E5F0: the style's entry, made if there isn't one, the list kept in id order
    Entry* entryFor(i32 id) {
        Entry** link = &first_;
        while (*link && (*link)->id < id) link = &(*link)->next;
        if (*link && (*link)->id == id) return *link;
        entries_.emplace_back();
        Entry* e = &entries_.back();
        e->id = id;
        e->next = *link;
        *link = e;

        return e;
    }

    // 0xB4E3B0: the open path of the style that ends at `pos`, if any
    static void findPath(Slot& slot, Point pos, Entry* entry) {
        for (PPath* p = entry->open; p; p = p->next) {
            if (p->tail && p->tail->x == pos.x && p->tail->y == pos.y) {
                slot.entry = entry;
                slot.path = p;
                return;
            }
        }

        slot.path = nullptr;
        slot.entry = entry;
    }

    // 0xB4E2D0: an edge added to the slot's path (a new one starting at the pen if none), which
    // closes where it started
    void append(Slot& slot, PEdge* edge) {
        Entry* entry = slot.entry;
        PPath* path = slot.path;
        if (!path) {
            paths_.emplace_back();
            path = &paths_.back();
            path->next = entry->open;
            entry->open = path;
            edges_.emplace_back();
            PEdge* start = &edges_.back();
            start->x = cur_.x;
            start->y = cur_.y;
            start->cx = cur_.x;
            start->cy = cur_.y;
            start->flag = 0xFF;
            path->head = path->tail = start;
            slot.path = path;
        }

        path->tail->next = edge;
        path->tail = edge;
        if (path->head->x == edge->x && path->head->y == edge->y) {
            PPath** link = &entry->open;
            while (*link && *link != path) link = &(*link)->next;
            *link = path->next;
            path->next = entry->closed;
            entry->closed = path;
            findPath(slot, {edge->x, edge->y}, entry);
        }
    }

    // 0xB4E780: a path run the other way
    static void reverse(PPath* path) {
        PEdge* e = path->head;
        PEdge* previous = nullptr;
        while (e) {
            PEdge* next = e->next;
            if (!next) {
                e->cx = e->x;
                e->cy = e->y;
            } else {
                e->cx = next->cx;
                e->cy = next->cy;
                e->flag = next->flag;
            }

            e->next = previous;
            previous = e;
            e = next;
        }

        std::swap(path->head, path->tail);
        path->head->flag = 0xFF;
    }

    // 0xB4E550: path b joined to path a where they meet end to start (b turned round where they
    // meet end to end or start to start)
    static bool joinPaths(PPath* a, PPath* b) {
        if (Point{a->head->x, a->head->y} == Point{b->head->x, b->head->y} ||
            Point{a->tail->x, a->tail->y} == Point{b->tail->x, b->tail->y})
            reverse(b);
        if (a->tail->x == b->head->x && a->tail->y == b->head->y) {
            a->tail->next = b->head->next;
            a->tail = b->tail;
            return true;
        }

        if (b->tail->x == a->head->x && b->tail->y == a->head->y) {
            b->tail->next = a->head->next;
            a->head = b->head;
            return true;
        }

        return false;
    }

    std::deque<PEdge> edges_;
    std::deque<PPath> paths_;
    std::deque<Entry> entries_;
    Entry* first_ = nullptr;
    Slot slots_[3];
    Point cur_;
};

}  // namespace

ShapePaths buildShapePaths(const LyN::FIRe::Shape& shape) {
    // the exe numbers the styles table by table: a table's fills, then its lines, after the
    // earlier tables' (0xAE7240, 0xB0CC50)
    ShapePaths result;
    const size_t nf = shape.fills.size(), nl = shape.lines.size();
    std::vector<i32> fillId(nf + 1, 0), lineId(nl + 1, 0);

    result.styles.assign(nf + nl, {});
    for (size_t t = 0; t < shape.layers.size(); t++) {
        const u32 fillBase = shape.layers[t].first, lineBase = shape.layers[t].second;
        const u32 fillEnd = t + 1 < shape.layers.size() ? shape.layers[t + 1].first : u32(nf);
        const u32 lineEnd = t + 1 < shape.layers.size() ? shape.layers[t + 1].second : u32(nl);

        for (u32 f = fillBase + 1; f <= fillEnd; f++) {
            fillId[f] = i32(lineBase + f);
            result.styles[size_t(fillId[f] - 1)] = {false, f - 1};
        }

        for (u32 l = lineBase + 1; l <= lineEnd; l++) {
            lineId[l] = i32(fillEnd + l);
            result.styles[size_t(lineId[l] - 1)] = {true, l - 1};
        }
    }

    Builder builder;
    Point pen;
    i32 previous[3] = {0, 0, 0};

    for (const Edge& e : shape.edges) {
        const i32 now[3] = {e.fill0 ? fillId[e.fill0] : 0, e.fill1 ? fillId[e.fill1] : 0, e.line ? lineId[e.line] : 0};
        const Point start{i32(e.x0), i32(e.y0)};

        // a style record: the styles changed, or the pen was moved
        if (now[0] != previous[0] || now[1] != previous[1] || now[2] != previous[2] || !(start == pen)) {
            pen = start;
            i32 slot0 = now[0], slot1 = now[1];
            if (slot0 == 0 && slot1 != 0) {
                slot0 = slot1;
                slot1 = 0;
            }

            if (slot0 != 0 || now[2] != 0) {
                const i32 ids[3] = {slot0, slot1, now[2]};
                builder.setStyles(pen, ids);
            }

            previous[0] = now[0];
            previous[1] = now[1];
            previous[2] = now[2];
        }

        const Point end{i32(e.x1), i32(e.y1)};
        builder.addEdge(e.curve, {i32(e.cx), i32(e.cy)}, end);
        builder.markShared();
        pen = end;
    }

    builder.join();
    result.records = builder.layout();
    return result;
}

}  // namespace LyN::FIRe::Tessellation
