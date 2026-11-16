#include "Pilot/Geometry.h"

#include <cmath>

namespace LyN::Pilot {

namespace {
constexpr f32 kEps = 9.99999997e-07f;     // 0xD25058
constexpr f32 kNegEps = -9.99999997e-07f;  // 0xD25118
}  // namespace

bool segmentsCross(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d, f32* t, f32* u) {
    // 0x413610: r = B − A, s = D − C, q = A − C
    const Vec4 s = d - c, r = b - a;
    const f32 denom = r.x * s.y - r.y * s.x;
    const f32 absDenom = std::fabs(denom);

    if (kEps > absDenom) return false;
    const Vec4 q = a - c;
    const f32 num1 = q.y * s.x - q.x * s.y;  // (C − A) × s
    if (0.0f > num1 * denom) return false;
    if (std::fabs(num1) > absDenom) return false;
    const f32 num2 = q.y * r.x - q.x * r.y;  // (C − A) × r
    if (0.0f > num2 * denom) return false;
    if (std::fabs(num2) > absDenom) return false;
    *t = num1 / denom;
    *u = num2 / denom;

    return true;
}

bool rayTriangle(const Vec4& origin, const Vec4& dir, const Vec4& v0, const Vec4& v1, const Vec4& v2, const Vec4& n,
                 f32* tOut, bool rejectBackface) {
    // 0x4078C0
    const f32 dn = dot(n, dir);
    if (dn > kNegEps && kEps > dn) return false;  // parallel
    if (rejectBackface && dn > kEps) return false;
    const f32 t = (dot(n, v0) - dot(n, origin)) / dn;
    *tOut = t;
    if (0.0f > t) return false;

    // the dominant axis of the normal; the two others project the triangle
    const f32 ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
    int i1, i2;
    if (ax > ay && ax > az) {
        i1 = 1;
        i2 = 2;
    } else if (ay > az) {
        i1 = 2;
        i2 = 0;
    } else {
        i1 = 0;
        i2 = 1;
    }

    auto lane = [](const Vec4& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; };
    const f32 u0 = (lane(dir, i1) * t + lane(origin, i1)) - lane(v0, i1);
    const f32 w0 = (lane(dir, i2) * t + lane(origin, i2)) - lane(v0, i2);
    const f32 u1 = lane(v1, i1) - lane(v0, i1);
    const f32 w1 = lane(v1, i2) - lane(v0, i2);
    const f32 u2 = lane(v2, i1) - lane(v0, i1);
    const f32 w2 = lane(v2, i2) - lane(v0, i2);
    f32 alpha, beta;

    if (kNegEps > u1 || u1 > kEps) {
        beta = (u1 * w0 - w1 * u0) / (w2 * u1 - u2 * w1);
        if (0.0f > beta || beta > 1.0f) return false;
        alpha = (u0 - beta * u2) / u1;
    } else {
        beta = u0 / u2;
        if (0.0f > beta || beta > 1.0f) return false;
        alpha = (w0 - beta * w2) / w1;
    }

    if (0.0f > alpha) return false;
    if (alpha + beta > 1.0f) return false;
    return true;
}

f32 closestOnSegment(const Vec4& p, const Vec4& a, const Vec4& b, Vec4* out) {
    // 0x407690
    const Vec4 pa = p - a, ba = b - a;
    const f32 d = dot(pa, ba);
    if (d <= 0.0f) {
        *out = a;
        return dot(pa, pa);
    }

    const f32 l = dot(ba, ba);
    if (!(d < l)) {
        *out = b;
        const Vec4 e = pa - ba;
        return dot(e, e);
    }

    const Vec4 q = ba * (d / l);
    *out = a + q;
    const Vec4 e = pa - q;
    return dot(e, e);
}

f32 closestOnSegment(const Vec4& p, const Vec4& a, const Vec4& b, Vec4* out, f32* t) {
    // 0x407690 (its extra argument, +0x10 of the call)
    const Vec4 pa = p - a, ba = b - a;
    const f32 d = dot(pa, ba);
    *t = d;
    if (d <= 0.0f) {
        *out = a;
        return dot(pa, pa);
    }

    const f32 l = dot(ba, ba);
    if (!(d < l)) {
        *out = b;
        const Vec4 e = pa - ba;
        return dot(e, e);
    }

    *t = d / l;
    const Vec4 q = ba * *t;
    *out = a + q;
    const Vec4 e = pa - q;

    return dot(e, e);
}

bool segmentIntersectXY(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d, Vec4* out) {
    // 0x406FF0: r = B − A, s = D − C, q = C − A
    const Vec4 r = b - a, s = d - c, q = c - a;
    const f32 denom = s.x * r.y - s.y * r.x;
    const f32 rr = r.x * r.x + r.y * r.y, ss = s.x * s.x + s.y * s.y;

    if (!((rr * kEps) * ss < denom * denom)) return false;
    const f32 inv = 1.0f / denom;
    const f32 t = (q.y * s.x - q.x * s.y) * inv;
    const f32 u = (q.y * r.x - q.x * r.y) * inv;

    if (1.0f < t || t < 0.0f || 1.0f < u || u < 0.0f) return false;
    *out = r * t + a;
    return true;
}

bool pointInTriangle(const Vec4& v0, const Vec4& v1, const Vec4& v2, const Vec4& p, f32 eps) {
    // 0x406EA0 (Ericson's barycentric coordinates, the dots in the exe's order)
    const Vec4 ab = v1 - v0, ac = v2 - v0, ap = p - v0;
    const f32 d11 = dot(ac, ac), d01 = dot(ab, ac), d21 = dot(ap, ac), d00 = dot(ab, ab), d20 = dot(ap, ab);
    const f32 denom = d11 * d00 - d01 * d01;

    if (!(kEps < std::fabs(denom))) return false;
    const f32 inv = 1.0f / denom;
    const f32 b3 = (d21 * d00 - d20 * d01) * inv;
    const f32 b2 = (d20 * d11 - d21 * d01) * inv;

    if (!(eps > 0.0f - b3)) return false;
    if (!(eps > 0.0f - b2)) return false;
    return eps > (b2 + b3) - 1.0f;
}

f32 segmentDistanceSq(const Vec4& p, const Vec4& a, const Vec4& b) {
    // 0x4075D0
    const Vec4 pa = p - a, ba = b - a;
    const f32 d = dot(pa, ba);
    if (d <= 0.0f) return dot(pa, pa);
    const f32 l = dot(ba, ba);
    if (!(d < l)) {
        const Vec4 e = pa - ba;
        return dot(e, e);
    }

    const Vec4 e = pa - ba * (d / l);
    return dot(e, e);
}

f32 triangleDistanceSq(const Vec4& p, const Vec4& v0, const Vec4& v1, const Vec4& v2) {
    // 0x407B00 (called with the triangle's vertices in order, the third the base): edges from v2
    const Vec4 e0 = v0 - v2, e1 = v1 - v2, diff = v2 - p;
    const f32 a = dot(e0, e0), b = dot(e0, e1), c = dot(e1, e1);
    const f32 d = dot(e0, diff), e = dot(e1, diff), f = dot(diff, diff);
    const f32 det = std::fabs(a * c - b * b);

    if (std::fabs(a) <= kEps || std::fabs(c) <= kEps || det <= kEps) return -3.40282347e+38f;
    f32 s = b * e - c * d;
    f32 t = b * d - a * e;
    f32 sq;

    if (s + t <= det) {
        if (s < 0) {
            if (t < 0) {  // region 4
                if (d < 0) {
                    t = 0;
                    if (-d >= a) {
                        s = 1;
                        sq = a + 2 * d + f;
                    } else {
                        s = -d / a;
                        sq = d * s + f;
                    }
                } else {
                    s = 0;
                    if (e >= 0) {
                        t = 0;
                        sq = f;
                    } else if (-e >= c) {
                        t = 1;
                        sq = c + 2 * e + f;
                    } else {
                        t = -e / c;
                        sq = e * t + f;
                    }
                }
            } else {  // region 3
                s = 0;
                if (e >= 0) {
                    t = 0;
                    sq = f;
                } else if (-e >= c) {
                    t = 1;
                    sq = c + 2 * e + f;
                } else {
                    t = -e / c;
                    sq = e * t + f;
                }
            }
        } else if (t < 0) {  // region 5
            t = 0;
            if (d >= 0) {
                s = 0;
                sq = f;
            } else if (-d >= a) {
                s = 1;
                sq = a + 2 * d + f;
            } else {
                s = -d / a;
                sq = d * s + f;
            }
        } else {  // region 0
            const f32 inv = 1 / det;
            s *= inv;
            t *= inv;
            sq = s * (a * s + b * t + 2 * d) + t * (b * s + c * t + 2 * e) + f;
        }
    } else {
        if (s < 0) {  // region 2
            const f32 tmp0 = b + d, tmp1 = c + e;
            if (tmp1 > tmp0) {
                const f32 numer = tmp1 - tmp0, denom = a - 2 * b + c;
                if (numer >= denom) {
                    s = 1;
                    t = 0;
                    sq = a + 2 * d + f;
                } else {
                    s = numer / denom;
                    t = 1 - s;
                    sq = s * (a * s + b * t + 2 * d) + t * (b * s + c * t + 2 * e) + f;
                }
            } else {
                s = 0;
                if (tmp1 <= 0) {
                    t = 1;
                    sq = c + 2 * e + f;
                } else if (e >= 0) {
                    t = 0;
                    sq = f;
                } else {
                    t = -e / c;
                    sq = e * t + f;
                }
            }
        } else if (t < 0) {  // region 6
            const f32 tmp0 = b + e, tmp1 = a + d;
            if (tmp1 > tmp0) {
                const f32 numer = tmp1 - tmp0, denom = a - 2 * b + c;
                if (numer >= denom) {
                    t = 1;
                    s = 0;
                    sq = c + 2 * e + f;
                } else {
                    t = numer / denom;
                    s = 1 - t;
                    sq = s * (a * s + b * t + 2 * d) + t * (b * s + c * t + 2 * e) + f;
                }
            } else {
                t = 0;
                if (tmp1 <= 0) {
                    s = 1;
                    sq = a + 2 * d + f;
                } else if (d >= 0) {
                    s = 0;
                    sq = f;
                } else {
                    s = -d / a;
                    sq = d * s + f;
                }
            }
        } else {  // region 1
            const f32 numer = c + e - b - d;
            if (numer <= 0) {
                s = 0;
                t = 1;
                sq = c + 2 * e + f;
            } else {
                const f32 denom = a - 2 * b + c;
                if (numer >= denom) {
                    s = 1;
                    t = 0;
                    sq = a + 2 * d + f;
                } else {
                    s = numer / denom;
                    t = 1 - s;
                    sq = s * (a * s + b * t + 2 * d) + t * (b * s + c * t + 2 * e) + f;
                }
            }
        }
    }

    return std::fabs(sq);
}

}  // namespace LyN::Pilot
