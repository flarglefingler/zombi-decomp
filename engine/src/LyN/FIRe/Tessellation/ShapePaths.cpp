// ShapePaths.cpp: the exe's path builder, as FIRe's shape reader drives it (docs/formats/fire.md 8.7, step 1).
//
// The reader (0xB0CC50) hands the builder (0xB4DD40..0xB4E6E0) one SWF edge at a time with the three styles on it
// (fill0, fill1, line). `Builder` keeps, per style id, the chains of edges that style has: the open paths (that end
// away from where they began) and the closed ones. It joins the open paths end to start (0xB4E6E0) and lays the lot
// out as one record per style id (0xB4DFB0): its paths, newest first, and a flag byte. `buildShapePaths` numbers the
// styles table by table (0xAE7240, 0xB0CC50), runs the edges through the builder and returns the records.
// Was: shape_paths.h, shape_paths.cpp.

#include "FIRe/Tessellation/ShapePaths.h"

#include <deque>

namespace LyN::FIRe::Tessellation {

namespace {

// What kind of edge a PEdge is (PEdge::flag): 0xB4DDC0 makes the curves, 0xB4DE50 the lines and 0xB4E2D0 the
// start of a path (a point with no edge before it)
constexpr u8 kEdgeCurve = 0;
constexpr u8 kEdgeLine = 1;
constexpr u8 kEdgePathStart = 0xFF;

// The three styles at a pen position (0xB4DEF0): the slots of the ids it takes
constexpr int kFill0Slot = 0;
constexpr int kFill1Slot = 1;
constexpr int kLineSlot = 2;
constexpr int kStyleSlotCount = 3;

// Entry::flags (+0x12): bit 0 is a line (set from the slot, kLineSlot), 0x20 an edge shared with another fill
constexpr u8 kEntryFlagSharesEdge = 0x20;

// The flag byte of a laid-out record (0xB4DFB0): it starts as the entry's flags (bit 0 a line, 0x20 shared), then
// 2 open paths left, 4 curves, 8 lines (docs/formats/fire.md 8.7 step 1). Mesh.h's FillPaths comment calls bit 2
// "has a texture"; the builder sets it where the style has open paths.
constexpr u8 kRecordFlagOpenPaths = 2;
constexpr u8 kRecordFlagCurves = 4;
constexpr u8 kRecordFlagLines = 8;

// A record's two lists of paths, in the order they are laid out (0xB4DFB0): the open ones, then the closed ones
constexpr int kLayoutOpenPass = 0;
constexpr int kLayoutPassCount = 2;

// 0x18 bytes: the edge's end (x, y), its control point (the middle for a line), 0 curve / 1 line / 0xFF
// the start of a path, and the next edge
struct PEdge {
    i32 x = 0;
    i32 y = 0;
    i32 controlX = 0;
    i32 controlY = 0;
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
    i32 x = 0;
    i32 y = 0;

    bool operator==(const Point& other) const { return x == other.x && y == other.y; }
};

class Builder {
public:
    // 0xB4DEF0: the three styles at a pen position (fill0's, fill1's and the line's ids)
    void setStyles(Point position, const i32 ids[kStyleSlotCount]) {
        int slot = 0;
        if (ids[kFill0Slot] == ids[kFill1Slot]) {
            slots_[kFill0Slot].entry = nullptr;
            slots_[kFill1Slot].entry = nullptr;
            slot = kLineSlot;
        }

        for (; slot < kStyleSlotCount; slot++) {
            if (ids[slot] == 0) {
                slots_[slot].entry = nullptr;
                continue;
            }

            Entry* entry = entryFor(ids[slot]);
            entry->flags = slot == kLineSlot;
            findPath(slots_[slot], position, entry);
        }

        pen_ = position;
    }

    // 0xB4DDC0 (a curve) and 0xB4DE50 (a line)
    void addEdge(bool curve, Point control, Point end) {
        if (end == pen_) return;
        for (Slot& slot : slots_) {
            if (!slot.entry) continue;
            edges_.emplace_back();
            PEdge* edge = &edges_.back();
            edge->x = end.x;
            edge->y = end.y;
            if (curve) {
                edge->controlX = control.x;
                edge->controlY = control.y;
                edge->flag = kEdgeCurve;
            } else {
                edge->controlX = (end.x + pen_.x) >> 1;
                edge->controlY = (pen_.y + end.y) >> 1;
                edge->flag = kEdgeLine;
            }

            append(slot, edge);
        }

        pen_ = end;
    }

    // after an edge: a style that has a fill on each side has an edge shared with another
    void markShared() {
        if (slots_[kFill0Slot].entry && slots_[kFill1Slot].entry) {
            slots_[kFill0Slot].entry->flags |= kEntryFlagSharesEdge;
            slots_[kFill1Slot].entry->flags |= kEntryFlagSharesEdge;
        }
    }

    // 0xB4E6E0: the open paths of a style that join end to end become one
    void join() {
        for (Entry* entry = first_; entry; entry = entry->next) {
            PPath** outer = &entry->open;
            while (*outer) {
                bool merged = false;
                for (PPath** inner = &(*outer)->next; *inner; inner = &(*inner)->next) {
                    if (!joinPaths(*outer, *inner)) continue;
                    *inner = (*inner)->next;
                    PPath* path = *outer;
                    if (path->head->x == path->tail->x && path->head->y == path->tail->y) {
                        *outer = path->next;
                        path->next = entry->closed;
                        entry->closed = path;
                    }

                    outer = &entry->open;
                    merged = true;
                    break;
                }

                if (!merged) outer = &(*outer)->next;
            }
        }
    }

    // 0xB4DFB0: the records, one per style id up to the last style with edges
    std::vector<FillPaths> layout() const {
        i32 count = 0;
        for (Entry* entry = first_; entry; entry = entry->next) count = entry->id;
        std::vector<FillPaths> records;
        records.resize(size_t(count));

        for (Entry* entry = first_; entry; entry = entry->next) {
            FillPaths& record = records[size_t(entry->id - 1)];
            record.flags = entry->flags;
            if (entry->open) record.flags |= kRecordFlagOpenPaths;
            bool hasCurves = false;
            bool hasLines = false;
            for (int pass = 0; pass < kLayoutPassCount; pass++) {
                for (PPath* chain = pass == kLayoutOpenPass ? entry->open : entry->closed; chain; chain = chain->next) {
                    Path path;
                    path.x0 = chain->head->x;
                    path.y0 = chain->head->y;
                    for (PEdge* edge = chain->head->next; edge; edge = edge->next) {
                        PathNode node;
                        if (edge->flag == kEdgeCurve) {
                            node.cx = edge->controlX;
                            node.cy = edge->controlY;
                            hasCurves = true;
                        } else {
                            node.cx = edge->x;
                            node.cy = edge->y;
                            hasLines = true;
                        }

                        node.ex = edge->x;
                        node.ey = edge->y;
                        path.nodes.push_back(node);
                    }

                    record.paths.push_back(std::move(path));
                }
            }

            if (hasCurves) record.flags |= kRecordFlagCurves;
            if (hasLines) record.flags |= kRecordFlagLines;
        }

        return records;
    }

private:
    // 0xB4E5F0: the style's entry, made if there isn't one, the list kept in id order
    Entry* entryFor(i32 id) {
        Entry** link = &first_;
        while (*link && (*link)->id < id) link = &(*link)->next;
        if (*link && (*link)->id == id) return *link;
        entries_.emplace_back();
        Entry* entry = &entries_.back();
        entry->id = id;
        entry->next = *link;
        *link = entry;

        return entry;
    }

    // 0xB4E3B0: the open path of the style that ends at `position`, if any
    static void findPath(Slot& slot, Point position, Entry* entry) {
        for (PPath* path = entry->open; path; path = path->next) {
            if (path->tail && path->tail->x == position.x && path->tail->y == position.y) {
                slot.entry = entry;
                slot.path = path;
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
            start->x = pen_.x;
            start->y = pen_.y;
            start->controlX = pen_.x;
            start->controlY = pen_.y;
            start->flag = kEdgePathStart;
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
        PEdge* edge = path->head;
        PEdge* previous = nullptr;
        while (edge) {
            PEdge* following = edge->next;
            if (!following) {
                edge->controlX = edge->x;
                edge->controlY = edge->y;
            } else {
                edge->controlX = following->controlX;
                edge->controlY = following->controlY;
                edge->flag = following->flag;
            }

            edge->next = previous;
            previous = edge;
            edge = following;
        }

        std::swap(path->head, path->tail);
        path->head->flag = kEdgePathStart;
    }

    // 0xB4E550: path `second` joined to path `first` where they meet end to start (`second` turned round where they
    // meet end to end or start to start)
    static bool joinPaths(PPath* first, PPath* second) {
        if (Point{first->head->x, first->head->y} == Point{second->head->x, second->head->y} ||
            Point{first->tail->x, first->tail->y} == Point{second->tail->x, second->tail->y})
            reverse(second);
        if (first->tail->x == second->head->x && first->tail->y == second->head->y) {
            first->tail->next = second->head->next;
            first->tail = second->tail;
            return true;
        }

        if (second->tail->x == first->head->x && second->tail->y == first->head->y) {
            second->tail->next = first->head->next;
            first->head = second->head;
            return true;
        }

        return false;
    }

    std::deque<PEdge> edges_;
    std::deque<PPath> paths_;
    std::deque<Entry> entries_;
    Entry* first_ = nullptr;
    Slot slots_[kStyleSlotCount];
    Point pen_;  // where the builder stands: the end of the last edge, or the pen the last style record set
};

}  // namespace

ShapePaths buildShapePaths(const LyN::FIRe::Shape& shape) {
    // the exe numbers the styles table by table: a table's fills, then its lines, after the
    // earlier tables' (0xAE7240, 0xB0CC50)
    ShapePaths result;
    const size_t fillCount = shape.fills.size();
    const size_t lineCount = shape.lines.size();
    std::vector<i32> fillId(fillCount + 1, 0);
    std::vector<i32> lineId(lineCount + 1, 0);

    result.styles.assign(fillCount + lineCount, {});
    for (size_t layer = 0; layer < shape.layers.size(); layer++) {
        const u32 fillBase = shape.layers[layer].first;
        const u32 lineBase = shape.layers[layer].second;
        const bool lastLayer = layer + 1 >= shape.layers.size();
        const u32 fillEnd = !lastLayer ? shape.layers[layer + 1].first : u32(fillCount);
        const u32 lineEnd = !lastLayer ? shape.layers[layer + 1].second : u32(lineCount);

        for (u32 fill = fillBase + 1; fill <= fillEnd; fill++) {
            fillId[fill] = i32(lineBase + fill);
            result.styles[size_t(fillId[fill] - 1)] = {false, fill - 1};
        }

        for (u32 line = lineBase + 1; line <= lineEnd; line++) {
            lineId[line] = i32(fillEnd + line);
            result.styles[size_t(lineId[line] - 1)] = {true, line - 1};
        }
    }

    Builder builder;
    Point pen;
    i32 previousIds[kStyleSlotCount] = {0, 0, 0};

    for (const Edge& swfEdge : shape.edges) {
        const i32 currentIds[kStyleSlotCount] = {
            swfEdge.fill0 ? fillId[swfEdge.fill0] : 0,
            swfEdge.fill1 ? fillId[swfEdge.fill1] : 0,
            swfEdge.line ? lineId[swfEdge.line] : 0,
        };
        const Point start{i32(swfEdge.x0), i32(swfEdge.y0)};

        // a style record: the styles changed, or the pen was moved
        if (currentIds[kFill0Slot] != previousIds[kFill0Slot] || currentIds[kFill1Slot] != previousIds[kFill1Slot] ||
            currentIds[kLineSlot] != previousIds[kLineSlot] || !(start == pen)) {
            pen = start;
            i32 fill0Id = currentIds[kFill0Slot];
            i32 fill1Id = currentIds[kFill1Slot];
            if (fill0Id == 0 && fill1Id != 0) {
                fill0Id = fill1Id;
                fill1Id = 0;
            }

            if (fill0Id != 0 || currentIds[kLineSlot] != 0) {
                const i32 ids[kStyleSlotCount] = {fill0Id, fill1Id, currentIds[kLineSlot]};
                builder.setStyles(pen, ids);
            }

            previousIds[kFill0Slot] = currentIds[kFill0Slot];
            previousIds[kFill1Slot] = currentIds[kFill1Slot];
            previousIds[kLineSlot] = currentIds[kLineSlot];
        }

        const Point end{i32(swfEdge.x1), i32(swfEdge.y1)};
        builder.addEdge(swfEdge.curve, {i32(swfEdge.cx), i32(swfEdge.cy)}, end);
        builder.markShared();
        pen = end;
    }

    builder.join();
    result.records = builder.layout();
    return result;
}

}  // namespace LyN::FIRe::Tessellation
