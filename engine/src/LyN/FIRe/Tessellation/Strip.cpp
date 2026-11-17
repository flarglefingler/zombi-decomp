// Strip.cpp: the triangles of a fill's regions (docs/formats/fire.md 8.7, step 5).
//
// `triangulate` (0xB3D420) cuts each band of a region at the rows the fills that share an edge begin or end (the
// RowMask of `buildRowMask`, 0xB3D920) and zips the band's two edges into triangles (the `Zipper` below: 0xB53400,
// 0xB52FA0, with 0xB52F00 telling whether the sides cross, 0xB52440 where they do and 0xB52B80 writing a triangle).
// `hairlines` (0xB3E2B0) makes the triangles of no area that go before a fill's others.
// Was: strip.h, strip.cpp.

#include "FIRe/Tessellation/Strip.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>

#include "FIRe/Tessellation/Fix16Math.h"
#include "FIRe/Tessellation/Mesh.h"

namespace LyN::FIRe::Tessellation {

namespace {

// 16.16 coordinates become the mesh's floats by this factor (0xB52B80 writes a vertex; 0xB3E2B0 the hairline fans)
constexpr f32 kStripFixedToFloat = 1.0f / 65536.0f;

// 16.16: the fraction bits, and one whole row (the band cuts of 0xB3D420 and the row numbers of 0xB3D920 go by rows)
constexpr int kStripRowShift = 16;
constexpr i32 kStripRowStep = 0x10000;

// 0xB52F00: the differences are taken to 1/16 of a unit (16.16 >> 12) before they are multiplied, in wrapping
// 32-bit arithmetic
constexpr int kStripCrossShift = 12;

// 0xB52440: the two segments are intersected at 1/1024 of a unit (16.16 >> 6, and back by x 0x40)
constexpr int kStripIntersectShift = 6;
constexpr i32 kStripIntersectScale = 0x40;

// The zipper walks two sides of a band: a left and a right one (swapped where the edges cross)
constexpr int kStripSideCount = 2;

// Zipper::orientation (+0x5A): which side's step the triangles are cut from first; it turns round when a step crosses
constexpr i8 kStripOrientationForward = 1;
constexpr i8 kStripOrientationTurned = -1;

// 0xB3D920: a row's bit is bit (index & 0x1F) of word (index >> 5) of the mask, so 32 bits a word; `>> 31` is the
// sign of a signed divide by 32, and a bound for the first and the last row to start the search from
constexpr int kRowMaskWordShift = 5;
constexpr i32 kRowMaskBitIndexMask = 0x1F;
constexpr int kRowMaskSignShift = 31;
constexpr i32 kRowMaskInitialLowest = 0x7FFFFFFF;
constexpr i32 kRowMaskInitialHighest = i32(0x80000000);

struct Point {
    i32 x = 0;
    i32 y = 0;

    bool operator==(const Point& other) const { return x == other.x && y == other.y; }
};

// the product of two 32-bit values, wrapping (the exe's imul)
i32 multiplyWrapping(i32 a, i32 b) { return i32(u32(a) * u32(b)); }

// The state of the walk down one band's two edges (the 0x60-byte object of 0xB3D420: 0xB523B0,
// 0xB53400, 0xB52FA0). A side's `point` is where it stands, `nextPoint` the next point of its flattened
// curve within the band, `step` the step to it.
struct Zipper {
    EdgeNode* edge[kStripSideCount] = {nullptr, nullptr};  // +0
    Point point[kStripSideCount];                          // +8 (8 bytes a side)
    Point nextPoint[kStripSideCount];                      // +0x18
    Point step[kStripSideCount];                           // +0x28
    int leftSide = 0;                                      // +0x48: the left side
    int rightSide = 1;                                     // +0x4C: and the right side
    i32 top = 0;                                           // +0x50: the band's first row
    i32 bottom = 0;                                        // +0x54: and the row it ends at
    bool hasNext[kStripSideCount] = {false, false};        // +0x58: the side has a point to come
    i8 orientation = 0;                                    // +0x5A: 1 or -1
    std::vector<f32>* output = nullptr;

    // 0xB53400: the band's two edges over [top, bottom)
    bool start(EdgeNode* left, EdgeNode* right, i32 from, i32 to) {
        bottom = to;
        rightSide = 1;
        top = from;
        leftSide = 0;
        edge[0] = left;
        edge[1] = right;
        orientation = kStripOrientationForward;
        i32 fraction[kStripSideCount] = {0, 0};
        if (!edge[leftSide]->rec->at(top, bottom, point[leftSide].x, point[leftSide].y, fraction[leftSide]))
            return false;
        if (!edge[rightSide]->rec->at(top, bottom, point[rightSide].x, point[rightSide].y, fraction[rightSide]))
            return false;

        hasNext[leftSide] = edge[leftSide]->rec->next(bottom, nextPoint[leftSide].x, nextPoint[leftSide].y,
                                                      step[leftSide].x, step[leftSide].y);
        hasNext[rightSide] = edge[rightSide]->rec->next(bottom, nextPoint[rightSide].x, nextPoint[rightSide].y,
                                                        step[rightSide].x, step[rightSide].y);
        point[leftSide].x += fraction[leftSide];
        point[leftSide].y = top;
        point[rightSide].x += fraction[rightSide];
        point[rightSide].y = top;
        if (point[leftSide].x > point[rightSide].x) {
            leftSide = 1 - leftSide;
            rightSide = 1 - rightSide;
        }

        return true;
    }

    // 0xB52F00: whether the side `side`'s next step doesn't cross the line of `other`
    bool stepDoesNotCross(int side, int other) const {
        const i32 originX = point[side].x;
        const i32 originY = point[side].y;
        const i32 otherDx = nextPoint[other].x - originX;
        const i32 otherDy = (nextPoint[other].y - originY) >> kStripCrossShift;
        const i32 otherDx12 = otherDx >> kStripCrossShift;
        const i32 otherStartCross = multiplyWrapping((point[other].y - originY) >> kStripCrossShift, otherDx12) -
                                    multiplyWrapping((point[other].x - originX) >> kStripCrossShift, otherDy);
        const i32 stepCross = multiplyWrapping(step[side].x >> kStripCrossShift, otherDy) -
                              multiplyWrapping(step[side].y >> kStripCrossShift, otherDx12);

        return !((stepCross < 0 || otherStartCross < 0) && (stepCross > 0 || otherStartCross > 0));
    }

    // 0xB52440: where the segments startA-nextA and startB-nextB cross, to a 1/1024 of a unit
    static bool intersect(Point startA, Point nextA, Point startB, Point nextB, Point& crossing) {
        const i32 originX = startA.x >> kStripIntersectShift;
        const i32 originY = startA.y >> kStripIntersectShift;
        const i32 dirBy = (nextB.y >> kStripIntersectShift) - (startB.y >> kStripIntersectShift);
        const i32 dirAx = (nextA.x >> kStripIntersectShift) - originX;
        const i32 dirBx = (nextB.x >> kStripIntersectShift) - (startB.x >> kStripIntersectShift);
        const i32 dirAy = (nextA.y >> kStripIntersectShift) - originY;
        const i32 determinant = fixMul(u32(dirBy), u32(dirAx)) - fixMul(u32(dirBx), u32(dirAy));

        if (determinant == 0) return false;
        const i32 offsetY = originY - (startB.y >> kStripIntersectShift);
        const i32 offsetX = originX - (startB.x >> kStripIntersectShift);
        const i32 numeratorA = fixMul(u32(dirBx), u32(offsetY)) - fixMul(u32(dirBy), u32(offsetX));
        const i32 numeratorB = fixMul(u32(dirAx), u32(offsetY)) - fixMul(u32(dirAy), u32(offsetX));
        bool hit;

        if (determinant < 1)
            hit = numeratorA < 1 && determinant <= numeratorA && numeratorB < 1 && determinant <= numeratorB;
        else
            hit = -1 < numeratorA && numeratorA <= determinant && -1 < numeratorB && numeratorB <= determinant;
        if (!hit) return false;
        const u32 t = u32(fixDiv(numeratorA, determinant));
        crossing.x = multiplyWrapping(fixMul(u32(dirAx), t) + originX, kStripIntersectScale);
        crossing.y = multiplyWrapping(fixMul(u32(dirAy), t) + originY, kStripIntersectScale);
        coverage().crossings++;

        return true;
    }

    // 0xB52B80: the triangle (first, second, third), unless two of them are the same point
    int triangle(Point first, Point second, Point third) {
        if (first == second) return 0;
        if (second == third) return 0;
        if (third == first) return 0;
        for (const Point& corner : {first, second, third}) {
            output->push_back(f32(corner.x) * kStripFixedToFloat);
            output->push_back(f32(corner.y) * kStripFixedToFloat);
        }

        return 3;
    }

    // a side moves to its next point (0xB3FF70)
    void advance(int side) {
        if (!hasNext[side]) return;
        point[side] = nextPoint[side];
        hasNext[side] = edge[side]->rec->next(bottom, nextPoint[side].x, nextPoint[side].y, step[side].x, step[side].y);
    }

    // 0xB52FA0: the band's triangles, until both sides are out of points
    int run() {
        if (!hasNext[leftSide] && !hasNext[rightSide]) return 0;
        int count = 0;

        do {
            bool bothSidesStep = true;  // then both sides step (0xB532E2)
            const int left = leftSide;
            const int right = rightSide;

            if (orientation == kStripOrientationForward) {
                if (stepDoesNotCross(right, left)) {
                    count += triangle(nextPoint[left], point[left], point[right]);
                    count += triangle(point[right], nextPoint[right], nextPoint[left]);
                } else if (stepDoesNotCross(left, right)) {
                    count += triangle(point[right], nextPoint[right], point[left]);
                    count += triangle(nextPoint[left], point[left], nextPoint[right]);
                    orientation = kStripOrientationTurned;
                    coverage().turnRounds++;
                } else {
                    bothSidesStep = resolveCrossedSteps(left, right, count);
                }
            } else {
                if (stepDoesNotCross(left, right)) {
                    count += triangle(point[right], nextPoint[right], point[left]);
                    count += triangle(nextPoint[left], point[left], nextPoint[right]);
                } else if (stepDoesNotCross(right, left)) {
                    count += triangle(nextPoint[left], point[left], point[right]);
                    count += triangle(point[right], nextPoint[right], nextPoint[left]);
                    orientation = kStripOrientationForward;
                    coverage().turnRounds++;
                } else {
                    bothSidesStep = resolveCrossedSteps(left, right, count);
                }
            }

            if (bothSidesStep) {
                if (!hasNext[leftSide] && !hasNext[rightSide]) return count;
                advance(leftSide);
                advance(rightSide);
            }
        } while (true);
    }

    // the two next steps cross each other (the sides swap), or one side steps
    bool resolveCrossedSteps(int left, int right, int& count) {
        Point crossing;
        if (intersect(point[left], nextPoint[left], point[right], nextPoint[right], crossing)) {
            count += triangle(point[left], point[right], crossing);
            count += triangle(nextPoint[left], nextPoint[right], crossing);
            leftSide = 1 - leftSide;
            rightSide = 1 - rightSide;

            return true;
        }

        coverage().singleSteps++;
        if (point[left].y >= nextPoint[right].y) {
            count += triangle(point[right], nextPoint[right], point[left]);
            advance(right);
        } else {
            count += triangle(nextPoint[left], point[left], point[right]);
            advance(left);
        }

        return false;
    }
};

}  // namespace

bool RowMask::has(i32 row) const {
    const i32 index = row - firstRow;
    if (index < 0 || size_t(index >> kRowMaskWordShift) >= bits.size()) return false;
    return (bits[size_t(index >> kRowMaskWordShift)] >> (index & kRowMaskBitIndexMask)) & 1;
}

bool buildRowMask(const std::vector<const RegionList*>& shared, RowMask& mask) {
    i32 lowest = kRowMaskInitialLowest;
    i32 highest = kRowMaskInitialHighest;
    for (const RegionList* list : shared) {
        for (const Region* region = list->head; region; region = region->next) {
            highest = std::max(highest, region->yStart);
            lowest = std::min(lowest, region->yStart);
            for (const Band* band = region->bands; band; band = band->next) {
                highest = std::max(highest, band->yEnd);
                lowest = std::min(lowest, band->yEnd);
            }
        }
    }

    if (lowest > highest) return false;
    mask.firstRow = lowest >> kStripRowShift;
    const i32 span = ((highest >> kStripRowShift) - mask.firstRow) + kRowMaskBitIndexMask;
    mask.bits.assign(size_t(((span + (span >> kRowMaskSignShift & kRowMaskBitIndexMask)) >> kRowMaskWordShift) + 1), 0);
    auto setRowBit = [&](i32 y) {
        const i32 index = i32(i16(u32(y) >> kStripRowShift)) - mask.firstRow;
        mask.bits[size_t(index >> kRowMaskWordShift)] |= 1u << (index & kRowMaskBitIndexMask);
    };

    for (const RegionList* list : shared) {
        for (const Region* region = list->head; region; region = region->next) {
            setRowBit(region->yStart);
            for (const Band* band = region->bands; band; band = band->next) setRowBit(band->yEnd);
        }
    }

    return true;
}

namespace {

// The corners of a fill's regions: per row (16.16) the sorted x's (0xB535A0, 0xB53660)
using Corners = std::map<i32, std::set<i32>>;

// The x of an edge at the start of a band, as the exe reads it (0xB40120 with its fraction)
i32 xAtStart(EdgeNode* edge, i32 top, i32 bottom) {
    i32 x = 0;
    i32 y = 0;
    i32 fraction = 0;

    edge->rec->at(top, bottom, x, y, fraction);
    return x + fraction;
}

// ... and at the band's end: the walker taken on to it (0xB3FF70 until it has no more)
i32 xAtEnd(EdgeNode* edge, i32 top, i32 bottom) {
    i32 x = 0;
    i32 y = 0;
    i32 fraction = 0;

    edge->rec->at(top, bottom, x, y, fraction);
    i32 stepX = 0;
    i32 stepY = 0;
    while (edge->rec->next(bottom, x, y, stepX, stepY)) {}

    return x;
}

// The fan of one row (0xB3E2B0): from the left end through the corners strictly inside the row's span to the right
// end, one triangle of no area for each corner after the first
void fan(const Corners& corners, i32 y, i32 left, i32 right, std::vector<f32>& out) {
    const auto row = corners.find(y);
    if (row == corners.end()) return;

    // the first corner at or after the left end is the left end itself; the one after it starts the fan if it's inside
    auto corner = row->second.lower_bound(left);
    if (corner == row->second.end()) return;
    ++corner;
    if (corner == row->second.end() || *corner >= right) return;
    i32 previous = *corner;
    if (std::next(corner) != row->second.end() && *std::next(corner) <= right) coverage().hairlineFans++;
    for (++corner; corner != row->second.end() && *corner <= right; ++corner) {
        out.push_back(f32(left) * kStripFixedToFloat);
        out.push_back(f32(y) * kStripFixedToFloat);
        out.push_back(f32(previous) * kStripFixedToFloat);
        out.push_back(f32(y) * kStripFixedToFloat);
        out.push_back(f32(*corner) * kStripFixedToFloat);
        out.push_back(f32(y) * kStripFixedToFloat);
        previous = *corner;
    }
}

}  // namespace

void hairlines(const RegionList& regions, std::vector<f32>& out) {
    // the corners of every region's first and last row
    Corners corners;
    for (Region* region = regions.head; region; region = region->next) {
        const Band* firstBand = region->bands;
        if (!firstBand) continue;
        corners[region->yStart].insert(xAtStart(firstBand->left, region->yStart, firstBand->yEnd));
        corners[region->yStart].insert(xAtStart(firstBand->right, region->yStart, firstBand->yEnd));
        const Band* lastBand = firstBand;
        i32 lastBandStart = region->yStart;
        while (lastBand->next) {
            lastBandStart = lastBand->yEnd;
            lastBand = lastBand->next;
        }

        corners[lastBand->yEnd].insert(xAtEnd(lastBand->left, lastBandStart, lastBand->yEnd));
        corners[lastBand->yEnd].insert(xAtEnd(lastBand->right, lastBandStart, lastBand->yEnd));
    }

    // the fans: along each region's first row, then along its last
    for (Region* region = regions.head; region; region = region->next) {
        const Band* firstBand = region->bands;
        if (!firstBand) continue;
        i32 left = xAtStart(firstBand->left, region->yStart, firstBand->yEnd);
        i32 right = xAtStart(firstBand->right, region->yStart, firstBand->yEnd);
        if (left > right) std::swap(left, right);
        fan(corners, region->yStart, left, right, out);

        const Band* lastBand = firstBand;
        i32 lastBandStart = region->yStart;
        while (lastBand->next) {
            lastBandStart = lastBand->yEnd;
            lastBand = lastBand->next;
        }

        left = xAtEnd(lastBand->left, lastBandStart, lastBand->yEnd);
        right = xAtEnd(lastBand->right, lastBandStart, lastBand->yEnd);
        if (left > right) std::swap(left, right);
        fan(corners, lastBand->yEnd, left, right, out);
    }
}

void triangulate(const RegionList& regions, const RowMask* mask, std::vector<f32>& out) {
    Zipper zipper;
    zipper.output = &out;
    for (const Region* region = regions.head; region; region = region->next) {
        i32 y = region->yStart;
        for (const Band* band = region->bands; band; band = band->next) {
            const i32 bandEnd = band->yEnd;
            i32 pieceStart = y;
            i32 rowEnd = y + kStripRowStep;

            do {
                y = rowEnd;
                i32 end = bandEnd;
                if (mask) {
                    // to the next row the mask marks, or the band's end
                    for (;;) {
                        end = y;
                        if (!(y < bandEnd && !mask->has(y >> kStripRowShift))) break;
                        y += kStripRowStep;
                    }
                }

                y = end;
                if (mask && y < bandEnd) coverage().maskCuts++;
                zipper.start(band->left, band->right, pieceStart, y);
                zipper.run();
                pieceStart = y;
                rowEnd = y + kStripRowStep;
            } while (y + kStripRowStep <= bandEnd);
        }
    }
}

}  // namespace LyN::FIRe::Tessellation
