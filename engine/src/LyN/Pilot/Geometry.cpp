#include "Pilot/Geometry.h"

#include <cmath>

// Pilot's geometric tests (declared in Geometry.h, where Vec4 and its inline lane arithmetic live): the
// XY crossing of two segments, a ray against a triangle, the nearest point and the distance to a segment,
// the point-in-triangle test and the distance to a triangle. Each mirrors one exe routine in single
// precision and in the exe's operation order (this unit builds with -ffp-contract=off).
// Was: Geometry.cpp (the same file, only renamed inside).

namespace LyN::Pilot {

namespace {

constexpr f32 kEps = 9.99999997e-07f;                  // 0xD25058
constexpr f32 kNegEps = -9.99999997e-07f;              // 0xD25118
constexpr f32 kDegenerateTriangle =
    -3.40282347e+38f;  // -FLT_MAX: triangleDistanceSq's answer for a degenerate triangle

}  // namespace

bool segmentsCross(const Vec4& startAB, const Vec4& endAB, const Vec4& startCD, const Vec4& endCD, f32* alongAB,
                   f32* alongCD) {
    // 0x413610: r = B − A, s = D − C, q = A − C
    const Vec4 directionCD = endCD - startCD;
    const Vec4 directionAB = endAB - startAB;
    const f32 denominator = directionAB.x * directionCD.y - directionAB.y * directionCD.x;
    const f32 absDenominator = std::fabs(denominator);

    if (kEps > absDenominator) return false;

    const Vec4 offset = startAB - startCD;
    const f32 numeratorAB = offset.y * directionCD.x - offset.x * directionCD.y;  // (C − A) × s
    if (0.0f > numeratorAB * denominator) return false;
    if (std::fabs(numeratorAB) > absDenominator) return false;

    const f32 numeratorCD = offset.y * directionAB.x - offset.x * directionAB.y;  // (C − A) × r
    if (0.0f > numeratorCD * denominator) return false;
    if (std::fabs(numeratorCD) > absDenominator) return false;

    *alongAB = numeratorAB / denominator;
    *alongCD = numeratorCD / denominator;

    return true;
}

bool rayTriangle(const Vec4& origin, const Vec4& direction, const Vec4& vertex0, const Vec4& vertex1,
                 const Vec4& vertex2, const Vec4& normal, f32* distance, bool rejectBackface) {
    // 0x4078C0
    const f32 normalDotDirection = dot(normal, direction);
    if (normalDotDirection > kNegEps && kEps > normalDotDirection) return false;  // parallel
    if (rejectBackface && normalDotDirection > kEps) return false;

    const f32 t = (dot(normal, vertex0) - dot(normal, origin)) / normalDotDirection;
    *distance = t;
    if (0.0f > t) return false;

    // the dominant axis of the normal; the two others project the triangle
    const f32 absNormalX = std::fabs(normal.x);
    const f32 absNormalY = std::fabs(normal.y);
    const f32 absNormalZ = std::fabs(normal.z);
    int axisU, axisW;

    if (absNormalX > absNormalY && absNormalX > absNormalZ) {
        axisU = 1;
        axisW = 2;
    } else if (absNormalY > absNormalZ) {
        axisU = 2;
        axisW = 0;
    } else {
        axisU = 0;
        axisW = 1;
    }

    auto component = [](const Vec4& vector, int axis) {
        if (axis == 0) return vector.x;
        if (axis == 1) return vector.y;

        return vector.z;
    };

    const f32 hitU = (component(direction, axisU) * t + component(origin, axisU)) - component(vertex0, axisU);
    const f32 hitW = (component(direction, axisW) * t + component(origin, axisW)) - component(vertex0, axisW);
    const f32 edge1U = component(vertex1, axisU) - component(vertex0, axisU);
    const f32 edge1W = component(vertex1, axisW) - component(vertex0, axisW);
    const f32 edge2U = component(vertex2, axisU) - component(vertex0, axisU);
    const f32 edge2W = component(vertex2, axisW) - component(vertex0, axisW);

    f32 alpha, beta;
    if (kNegEps > edge1U || edge1U > kEps) {
        beta = (edge1U * hitW - edge1W * hitU) / (edge2W * edge1U - edge2U * edge1W);
        if (0.0f > beta || beta > 1.0f) return false;

        alpha = (hitU - beta * edge2U) / edge1U;
    } else {
        beta = hitU / edge2U;
        if (0.0f > beta || beta > 1.0f) return false;

        alpha = (hitW - beta * edge2W) / edge1W;
    }

    if (0.0f > alpha) return false;
    if (alpha + beta > 1.0f) return false;

    return true;
}

f32 closestOnSegment(const Vec4& point, const Vec4& start, const Vec4& end, Vec4* out) {
    // 0x407690
    const Vec4 startToPoint = point - start;
    const Vec4 startToEnd = end - start;
    const f32 projection = dot(startToPoint, startToEnd);

    if (projection <= 0.0f) {
        *out = start;
        return dot(startToPoint, startToPoint);
    }

    const f32 lengthSquared = dot(startToEnd, startToEnd);
    if (!(projection < lengthSquared)) {
        *out = end;
        const Vec4 offset = startToPoint - startToEnd;
        return dot(offset, offset);
    }

    const Vec4 alongSegment = startToEnd * (projection / lengthSquared);
    *out = start + alongSegment;
    const Vec4 offset = startToPoint - alongSegment;

    return dot(offset, offset);
}

f32 closestOnSegment(const Vec4& point, const Vec4& start, const Vec4& end, Vec4* out, f32* parameter) {
    // 0x407690 (its extra argument, +0x10 of the call)
    const Vec4 startToPoint = point - start;
    const Vec4 startToEnd = end - start;
    const f32 projection = dot(startToPoint, startToEnd);

    *parameter = projection;
    if (projection <= 0.0f) {
        *out = start;
        return dot(startToPoint, startToPoint);
    }

    const f32 lengthSquared = dot(startToEnd, startToEnd);
    if (!(projection < lengthSquared)) {
        *out = end;
        const Vec4 offset = startToPoint - startToEnd;
        return dot(offset, offset);
    }

    *parameter = projection / lengthSquared;
    const Vec4 alongSegment = startToEnd * *parameter;
    *out = start + alongSegment;
    const Vec4 offset = startToPoint - alongSegment;

    return dot(offset, offset);
}

bool segmentIntersectXY(const Vec4& startAB, const Vec4& endAB, const Vec4& startCD, const Vec4& endCD, Vec4* out) {
    // 0x406FF0: r = B − A, s = D − C, q = C − A
    const Vec4 directionAB = endAB - startAB;
    const Vec4 directionCD = endCD - startCD;
    const Vec4 offset = startCD - startAB;
    const f32 denominator = directionCD.x * directionAB.y - directionCD.y * directionAB.x;
    const f32 lengthSquaredAB = directionAB.x * directionAB.x + directionAB.y * directionAB.y;
    const f32 lengthSquaredCD = directionCD.x * directionCD.x + directionCD.y * directionCD.y;

    if (!((lengthSquaredAB * kEps) * lengthSquaredCD < denominator * denominator)) return false;

    const f32 inverse = 1.0f / denominator;
    const f32 t = (offset.y * directionCD.x - offset.x * directionCD.y) * inverse;
    const f32 u = (offset.y * directionAB.x - offset.x * directionAB.y) * inverse;

    if (1.0f < t || t < 0.0f || 1.0f < u || u < 0.0f) return false;

    *out = directionAB * t + startAB;

    return true;
}

bool pointInTriangle(const Vec4& vertex0, const Vec4& vertex1, const Vec4& vertex2, const Vec4& point, f32 eps) {
    // 0x406EA0 (Ericson's barycentric coordinates, the dots in the exe's order)
    const Vec4 edgeAB = vertex1 - vertex0;
    const Vec4 edgeAC = vertex2 - vertex0;
    const Vec4 toPoint = point - vertex0;
    const f32 acDotAC = dot(edgeAC, edgeAC);
    const f32 abDotAC = dot(edgeAB, edgeAC);
    const f32 pointDotAC = dot(toPoint, edgeAC);
    const f32 abDotAB = dot(edgeAB, edgeAB);
    const f32 pointDotAB = dot(toPoint, edgeAB);
    const f32 denominator = acDotAC * abDotAB - abDotAC * abDotAC;

    if (!(kEps < std::fabs(denominator))) return false;

    const f32 inverse = 1.0f / denominator;
    const f32 weightAC = (pointDotAC * abDotAB - pointDotAB * abDotAC) * inverse;
    const f32 weightAB = (pointDotAB * acDotAC - pointDotAC * abDotAC) * inverse;

    if (!(eps > 0.0f - weightAC)) return false;
    if (!(eps > 0.0f - weightAB)) return false;

    return eps > (weightAB + weightAC) - 1.0f;
}

f32 segmentDistanceSq(const Vec4& point, const Vec4& start, const Vec4& end) {
    // 0x4075D0
    const Vec4 startToPoint = point - start;
    const Vec4 startToEnd = end - start;
    const f32 projection = dot(startToPoint, startToEnd);

    if (projection <= 0.0f) return dot(startToPoint, startToPoint);

    const f32 lengthSquared = dot(startToEnd, startToEnd);
    if (!(projection < lengthSquared)) {
        const Vec4 offset = startToPoint - startToEnd;
        return dot(offset, offset);
    }

    const Vec4 offset = startToPoint - startToEnd * (projection / lengthSquared);

    return dot(offset, offset);
}

// Eberly's quadratic Q(s, t) = edge0Sq s² + 2 edge01 s t + edge1Sq t² + 2 edge0Offset s + 2 edge1Offset t
// + offsetSq over the triangle; the regions 0..6 are his, and so are the formulas below. (His a b c d e f
// are edge0Sq, edge01, edge1Sq, edge0Offset, edge1Offset, offsetSq.)
f32 triangleDistanceSq(const Vec4& point, const Vec4& vertex0, const Vec4& vertex1, const Vec4& vertex2) {
    // 0x407B00 (called with the triangle's vertices in order, the third the base): edges from v2
    const Vec4 edge0 = vertex0 - vertex2;
    const Vec4 edge1 = vertex1 - vertex2;
    const Vec4 baseMinusPoint = vertex2 - point;
    const f32 edge0Sq = dot(edge0, edge0);
    const f32 edge01 = dot(edge0, edge1);
    const f32 edge1Sq = dot(edge1, edge1);
    const f32 edge0Offset = dot(edge0, baseMinusPoint);
    const f32 edge1Offset = dot(edge1, baseMinusPoint);
    const f32 offsetSq = dot(baseMinusPoint, baseMinusPoint);
    const f32 determinant = std::fabs(edge0Sq * edge1Sq - edge01 * edge01);

    if (std::fabs(edge0Sq) <= kEps || std::fabs(edge1Sq) <= kEps || determinant <= kEps) return kDegenerateTriangle;

    f32 s = edge01 * edge1Offset - edge1Sq * edge0Offset;
    f32 t = edge01 * edge0Offset - edge0Sq * edge1Offset;
    f32 distanceSq;

    if (s + t <= determinant) {
        if (s < 0) {
            if (t < 0) {  // region 4
                if (edge0Offset < 0) {
                    t = 0;
                    if (-edge0Offset >= edge0Sq) {
                        s = 1;
                        distanceSq = edge0Sq + 2 * edge0Offset + offsetSq;
                    } else {
                        s = -edge0Offset / edge0Sq;
                        distanceSq = edge0Offset * s + offsetSq;
                    }
                } else {
                    s = 0;
                    if (edge1Offset >= 0) {
                        t = 0;
                        distanceSq = offsetSq;
                    } else if (-edge1Offset >= edge1Sq) {
                        t = 1;
                        distanceSq = edge1Sq + 2 * edge1Offset + offsetSq;
                    } else {
                        t = -edge1Offset / edge1Sq;
                        distanceSq = edge1Offset * t + offsetSq;
                    }
                }
            } else {  // region 3
                s = 0;
                if (edge1Offset >= 0) {
                    t = 0;
                    distanceSq = offsetSq;
                } else if (-edge1Offset >= edge1Sq) {
                    t = 1;
                    distanceSq = edge1Sq + 2 * edge1Offset + offsetSq;
                } else {
                    t = -edge1Offset / edge1Sq;
                    distanceSq = edge1Offset * t + offsetSq;
                }
            }
        } else if (t < 0) {  // region 5
            t = 0;
            if (edge0Offset >= 0) {
                s = 0;
                distanceSq = offsetSq;
            } else if (-edge0Offset >= edge0Sq) {
                s = 1;
                distanceSq = edge0Sq + 2 * edge0Offset + offsetSq;
            } else {
                s = -edge0Offset / edge0Sq;
                distanceSq = edge0Offset * s + offsetSq;
            }
        } else {  // region 0
            const f32 inverse = 1 / determinant;
            s *= inverse;
            t *= inverse;
            distanceSq = s * (edge0Sq * s + edge01 * t + 2 * edge0Offset) +
                         t * (edge01 * s + edge1Sq * t + 2 * edge1Offset) + offsetSq;
        }
    } else {
        if (s < 0) {  // region 2
            const f32 gradient0 = edge01 + edge0Offset;
            const f32 gradient1 = edge1Sq + edge1Offset;
            if (gradient1 > gradient0) {
                const f32 numerator = gradient1 - gradient0;
                const f32 denominator = edge0Sq - 2 * edge01 + edge1Sq;
                if (numerator >= denominator) {
                    s = 1;
                    t = 0;
                    distanceSq = edge0Sq + 2 * edge0Offset + offsetSq;
                } else {
                    s = numerator / denominator;
                    t = 1 - s;
                    distanceSq = s * (edge0Sq * s + edge01 * t + 2 * edge0Offset) +
                                 t * (edge01 * s + edge1Sq * t + 2 * edge1Offset) + offsetSq;
                }
            } else {
                s = 0;
                if (gradient1 <= 0) {
                    t = 1;
                    distanceSq = edge1Sq + 2 * edge1Offset + offsetSq;
                } else if (edge1Offset >= 0) {
                    t = 0;
                    distanceSq = offsetSq;
                } else {
                    t = -edge1Offset / edge1Sq;
                    distanceSq = edge1Offset * t + offsetSq;
                }
            }
        } else if (t < 0) {  // region 6
            const f32 gradient0 = edge01 + edge1Offset;
            const f32 gradient1 = edge0Sq + edge0Offset;
            if (gradient1 > gradient0) {
                const f32 numerator = gradient1 - gradient0;
                const f32 denominator = edge0Sq - 2 * edge01 + edge1Sq;
                if (numerator >= denominator) {
                    t = 1;
                    s = 0;
                    distanceSq = edge1Sq + 2 * edge1Offset + offsetSq;
                } else {
                    t = numerator / denominator;
                    s = 1 - t;
                    distanceSq = s * (edge0Sq * s + edge01 * t + 2 * edge0Offset) +
                                 t * (edge01 * s + edge1Sq * t + 2 * edge1Offset) + offsetSq;
                }
            } else {
                t = 0;
                if (gradient1 <= 0) {
                    s = 1;
                    distanceSq = edge0Sq + 2 * edge0Offset + offsetSq;
                } else if (edge0Offset >= 0) {
                    s = 0;
                    distanceSq = offsetSq;
                } else {
                    s = -edge0Offset / edge0Sq;
                    distanceSq = edge0Offset * s + offsetSq;
                }
            }
        } else {  // region 1
            const f32 numerator = edge1Sq + edge1Offset - edge01 - edge0Offset;
            if (numerator <= 0) {
                s = 0;
                t = 1;
                distanceSq = edge1Sq + 2 * edge1Offset + offsetSq;
            } else {
                const f32 denominator = edge0Sq - 2 * edge01 + edge1Sq;
                if (numerator >= denominator) {
                    s = 1;
                    t = 0;
                    distanceSq = edge0Sq + 2 * edge0Offset + offsetSq;
                } else {
                    s = numerator / denominator;
                    t = 1 - s;
                    distanceSq = s * (edge0Sq * s + edge01 * t + 2 * edge0Offset) +
                                 t * (edge01 * s + edge1Sq * t + 2 * edge1Offset) + offsetSq;
                }
            }
        }
    }

    return std::fabs(distanceSq);
}

}  // namespace LyN::Pilot
