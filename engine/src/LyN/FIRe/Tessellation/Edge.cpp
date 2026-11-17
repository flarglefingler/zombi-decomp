#include "FIRe/Tessellation/Edge.h"

#include "FIRe/Tessellation/Fix16Math.h"

namespace LyN::FIRe::Tessellation {

namespace {

i32 mulw(i32 a, i32 b) { return i32(u32(a) * u32(b)); }

i32 shl(i32 v, int n) { return i32(u32(v) << n); }

i32 absw(i32 v) { return v < 0 ? i32(0u - u32(v)) : v; }

}  // namespace

// 0xB3FDF0: the walker of a curve, its forward differences in 16.16. The curve is cut into 2^k
// steps, k the least with 4^k x 65536 >= max |P0 - 2C + P2| x 0x5A83 / (tolerance / 65536), at most 14.
void EdgeRec::init(EdgeNode* n, i32 tolerance) {
    node = n;
    bucketNext = nullptr;
    if (n->x0 < n->x1) {
        minX = n->x0;
        maxX = n->x1;
    } else {
        minX = n->x1;
        maxX = n->x0;
    }

    if (!n->straight) {
        if (n->cx < minX)
            minX = n->cx;
        else if (maxX < n->cx)
            maxX = n->cx;
    }

    x = shl(n->x0, 16);
    y = shl(n->y0, 16);
    index = 0;
    done = false;
    if (n->straight) {
        count = 1;
        dx = shl(n->x1 - n->x0, 16);
        dy = shl(n->y1 - n->y0, 16);
        dx0 = dx;
        dy0 = dy;

        return;
    }

    const i32 ddxRaw = shl(n->x1 - 2 * n->cx + n->x0, 16);
    const i32 ddyRaw = shl(n->y1 - 2 * n->cy + n->y0, 16);
    i32 widest = absw(ddxRaw);
    const i32 ay = absw(ddyRaw);

    if (widest <= ay) widest = ay;
    const i32 q = mulw(widest >> 14, 0x5A83) / (tolerance >> 14);
    shift = 0;
    u32 limit = 0x10000;
    if (u32(q) > 0x10000) {
        do {
            shift++;
            if (shift == 14) break;
            limit <<= 2;
        } while (limit < u32(q));
    }

    const i32 sx = ddxRaw >> shift;
    const i32 sy = ddyRaw >> shift;
    count = 1 << shift;
    dx = shl(n->cx - n->x0, 17) + sx;
    dy = shl(n->cy - n->y0, 17) + sy;
    ddx = sx * 2;
    ddy = sy * 2;
    dx0 = dx;
    dy0 = dy;
}

// 0xB40120
bool EdgeRec::at(i32 y0, i32 y1, i32& outX, i32& outY, i32& frac) {
    if (shl(node->y1, 16) <= y0 || y1 <= shl(node->y0, 16)) return false;
    if (y0 < y) {
        x = shl(node->x0, 16);
        y = shl(node->y0, 16);
        dx = dx0;
        dy = dy0;
        index = 0;
    }

    done = false;
    if (node->straight) {
        outX = x;
        outY = y;
        if (y0 <= y) {
            frac = 0;
            return true;
        }

        frac = fixMul(u32(y0 - y), u32(dx / i32(i16(u32(dy) >> 16))));
        return true;
    }

    i32 py = y;
    if (py < y0) {
        i32 px = x;
        i32 sy = dy;
        i32 sx = dx;
        i32 nx = px + (sx >> shift);
        i32 ny = py + (sy >> shift);

        if (ny <= y0) {
            i32 idx = index;
            i32 nsy = sy + ddy;
            do {
                px = nx;
                py = ny;
                sy = nsy;
                sx = ddx + sx;
                idx++;
                nx = px + (sx >> shift);
                ny = py + (sy >> shift);
                nsy = sy + ddy;
            } while (ny <= y0);
            index = idx;
        }

        x = px;
        dx = sx;
        dy = sy;
        y = py;
        outX = px;
        outY = py;
        if (0 < ny - py) {
            frac = fixMul(u32(y0 - py), u32(fixDiv(nx - px, ny - py)));
            return true;
        }
    } else {
        outX = x;
        outY = y;
    }

    frac = 0;
    return true;
}

// 0xB3FF70
bool EdgeRec::next(i32 y1, i32& outX, i32& outY, i32& stepX, i32& stepY) {
    if (done) return false;
    if (!node->straight) {
        const i32 py = y;
        const i32 px = x;
        const i32 ny = py + (dy >> shift);
        const i32 nx = (dx >> shift) + px;

        if (ny <= y1) {
            index++;
            dy += ddy;
            x = nx;
            dx += ddx;
            y = ny;
            stepX = nx - px;
            stepY = ny - py;
            outX = nx;
            outY = ny;
            done = count <= index;
            goto end;
        }

        stepX = nx - px;
        stepY = ny - py;
        if (stepY < 1) {
            outX = px;
            outY = y1;
        } else {
            outX = fixMul(u32(y1 - py), u32(fixDiv(stepX, stepY))) + px;
            outY = y1;
        }
    } else {
        const u32 dyRel = u32(y1 - y);
        if (i32(dyRel) < dy) {
            const i32 slope = dx / (dy >> 16);
            outX = fixMul(u32(slope), dyRel) + x;
        } else {
            outX = shl(node->x1, 16);
            y1 = shl(node->y1, 16);
        }

        outY = y1;
        stepX = dx;
        stepY = dy;
    }

    done = true;
end:
    if (stepY < 1) {
        stepX = 0;
        stepY = 1;
    }

    return true;
}

// 0xB40300
void ActiveEdge::start(const EdgeNode& n, i32 row) {
    if (!n.straight) {
        type = 2;
        steps = (n.y1 - n.y0) * 2;
        const i64 reciprocal = 0x1000000 / i64(steps);
        const u32 low = u32(reciprocal);
        const i16 high = i16(u32(reciprocal) >> 16);
        const u32 lowPart = low & 0xFFFF;
        const i32 scale = i32((u32(i32(high) + i32(high)) * lowPart + ((lowPart * lowPart) >> 16) + 0x80u) >> 8) +
                          mulw(mulw(high, high), 0x100);

        f10 = mulw(mulw(n.x1 + n.x0 - 2 * n.cx, 2), scale);
        f14 = mulw(mulw(n.y0 + n.y1 - 2 * n.cy, 2), scale);
        f8 = i32(low * u32((n.cx - n.x0) * 2) + u32(f10 >> 1));
        fC = i32(low * u32((n.cy - n.y0) * 2) + u32(f14 >> 1));
        x = shl(n.x0, 16);
        xPrev = x;
        y = shl(n.y0, 16);
        if (n.y0 < row) advanceTo(shl(row, 16));
        yEnd = n.y1;

        return;
    }

    const i32 dx = n.x1 - n.x0;
    if (dx == 0) {
        type = 0;
        f8 = 0;
        x = shl(n.x0, 16);
        xPrev = x;
        yEnd = n.y1;

        return;
    }

    i32 slope = shl(dx, 16);
    type = 1;
    const i32 dy = n.y1 - n.y0;
    if (dy != 1) slope = slope / dy;
    x = shl(n.x0, 16);
    xPrev = x;
    const i32 rows = row - n.y0;
    if (rows != 0) x += mulw(rows, slope);
    f8 = slope;
    yEnd = n.y1;
}

// 0xB40480
void ActiveEdge::advanceTo(i32 rowRaw) {
    i32 px = x;
    i32 py = y;
    i32 left = steps;
    i32 ax = f8;
    i32 ay = fC;

    xPrev = px;
    for (; py < rowRaw && -1 < left; left--) {
        py += ay >> 8;
        px += ax >> 8;
        ax += f10;
        ay += f14;
    }

    fC = ay;
    y = py;
    f8 = ax;
    x = px;
    steps = left;
}

}  // namespace LyN::FIRe::Tessellation
