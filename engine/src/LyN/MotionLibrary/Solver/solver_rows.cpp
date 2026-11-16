#include "MotionLibrary/Solver/solver_rows.h"

namespace LyN::MotionLibrary {

namespace {

// 0x951A60: K = (M·Ja)·Ja + (invm·Jl)·Jl (summed (y + x) + z each, angular first), Meff = 1/(−K)
// splat; the warm start V += (Jl·invm)·λ0, ω += (M·Ja)·λ0
template <typename Row>
void prepare1D(Row& r, SolverState& s) {
    const M34& m = s.invInertia[r.body];
    const V4 invm = s.invMass[r.body];
    const V4 lin = r.jl * (invm * r.jl);
    const V4 ang = mulRows(m, r.ja) * r.ja;
    const V4 k = ang.sumYXZ() + lin.sumYXZ();

    r.meff = V4::splat((V4::splat(1.0f) / -k).x);
    const V4 l0 = s.lambda[r.slot];
    s.linear[r.body] = l0 * (r.jl * invm) + s.linear[r.body];
    s.angular[r.body] = l0 * mulRows(m, r.ja) + s.angular[r.body];
}

// J·V for a 1D row: (ω·Ja) + (Jl·v), each summed (y + x) + z, splat
template <typename Row>
V4 jv1D(const Row& r, const SolverState& s) {
    const V4 lin = r.jl * s.linear[r.body];
    const V4 ang = s.angular[r.body] * r.ja;
    return V4::splat((ang.sumYXZ() + lin.sumYXZ()).x);
}

template <typename Row>
void apply1D(const Row& r, SolverState& s, V4 delta) {
    s.linear[r.body] = (r.jl * s.invMass[r.body]) * delta + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], r.ja) * delta + s.angular[r.body];
}

// 0x953C30: the patch's J·V, lane by lane (the transposed rows through v and ω)
V4 jvPatch(const PatchRow& r, const SolverState& s) {
    return mulRows(r.s, s.linear[r.body]) + mulRows(r.t, s.angular[r.body]);
}

// The patch's impulse into the body: v += Sᵀ(invm·Δ), ω += M·(Tᵀ·Δ), the transposed sums (y + x) + z
void applyPatch(const PatchRow& r, SolverState& s, V4 delta) {
    const V4 w = s.invMass[r.body] * delta;
    s.linear[r.body] = rowDots(r.s, w) + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.t, delta)) + s.angular[r.body];
}

// A two-body 1D row's impulse Δ: vA += (invmA·Jl)·Δ, ωA += (MA·JaA)·Δ, vB += (invmB·−Jl)·Δ,
// ωB += (MB·JaB)·Δ
template <typename Row>
void apply2D(const Row& r, SolverState& s, V4 delta) {
    const V4 la = s.invMass[r.body] * r.jl;
    const V4 aa = mulRows(s.invInertia[r.body], r.jaA);
    const V4 lb = s.invMass[r.other] * -r.jl;
    const V4 ab = mulRows(s.invInertia[r.other], r.jaB);

    s.linear[r.body] = la * delta + s.linear[r.body];
    s.angular[r.body] = aa * delta + s.angular[r.body];
    s.linear[r.other] = lb * delta + s.linear[r.other];
    s.angular[r.other] = ab * delta + s.angular[r.other];
}

// The two bodies' patch impulse (0x9532D0's warm start, 0x953CB0): vA += Sᵀ(invmA·Δ),
// ωA += MA·(TAᵀ·Δ), vB += −Sᵀ(invmB·Δ), ωB += MB·(TBᵀ·Δ)
void applyPatch2(const PatchRow2& r, SolverState& s, V4 delta) {
    s.linear[r.body] = s.linear[r.body] + rowDots(r.s, s.invMass[r.body] * delta);
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ta, delta)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] + -rowDots(r.s, s.invMass[r.other] * delta);
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.tb, delta)) + s.angular[r.other];
}

// 0x953B30: ((S·vA + TA·ωA) − S·vB) + TB·ωB
V4 jvPatch2(const PatchRow2& r, const SolverState& s) {
    return ((mulRows(r.s, s.linear[r.body]) + mulRows(r.ta, s.angular[r.body])) - mulRows(r.s, s.linear[r.other])) +
           mulRows(r.tb, s.angular[r.other]);
}

}  // namespace

void prepareRow(NormalRow& r, SolverState& s) { prepare1D(r, s); }

void prepareRow(FrictionRow& r, SolverState& s) { prepare1D(r, s); }

void prepareRow(PatchRow& r, SolverState& s) {
    const V4 invm = s.invMass[r.body];
    const M34 diag{V4{1, 0, 0, 0} * invm, V4{0, 1, 0, 0} * invm, V4{0, 0, 1, 0} * invm};

    // K = T·M·Tᵀ + S·invm·Sᵀ (0x88C560 twice for each), its third row and column cleared
    const M34 lin = mulBA(mulBA(r.s, diag), transpose(r.s));
    const M34 ang = mulBA(mulBA(r.t, s.invInertia[r.body]), transpose(r.t));
    M34 k{ang.r0 + lin.r0, ang.r1 + lin.r1, ang.r2 + lin.r2};
    const V4 keep{1, 1, 0, 0};

    k.r0 = keep * k.r0;
    k.r1 = keep * k.r1;
    k.r2 = V4{0, 0, 1, 0} * k.r2;

    // The twist's term kept apart: the row (0, 0, ±invm, 0) to invert, then (0, 0, 1/|K22|, 0)
    const V4 inv = V4::splat(1.0f) / sqrt4(dot4(k.r2, k.r2));
    k.r2 = (inv * k.r2) * invm;
    k = inverse3(k);
    k.r2 = inv * V4{0, 0, 1, 0};
    r.k = k;
    r.sum = V4::splat(0.0f);
    applyPatch(r, s, s.lambda[r.slot]);
}

void prepareRow(NormalRow2& r, SolverState& s) {
    // K = (angA + invmA·|Jl|²) + (angB + invmB·|Jl|²), Meff = −(1/K) splat
    const V4 l2 = (r.jl * r.jl).sumYXZ();
    const V4 angA = mulRows(s.invInertia[r.body], r.jaA) * r.jaA;
    const V4 angB = mulRows(s.invInertia[r.other], r.jaB) * r.jaB;
    const V4 k = (angA.sumYXZ() + s.invMass[r.body] * l2) + (angB.sumYXZ() + s.invMass[r.other] * l2);

    r.meff = -V4::splat((V4::splat(1.0f) / k).x);
    const V4 l0 = s.lambda[r.slot];
    apply2D(r, s, l0);
}

template <typename Row>
void prepare2D(Row& r, SolverState& s) {
    // 0x951670: K = ((angA + linA) + linB) + angB, Meff = 1/(−K) splat
    const V4 linA = r.jl * (s.invMass[r.body] * r.jl);
    const V4 linB = r.jl * (s.invMass[r.other] * r.jl);
    const V4 angA = mulRows(s.invInertia[r.body], r.jaA) * r.jaA;
    const V4 angB = mulRows(s.invInertia[r.other], r.jaB) * r.jaB;
    const V4 k = ((angA.sumYXZ() + linA.sumYXZ()) + linB.sumYXZ()) + angB.sumYXZ();

    r.meff = V4::splat((V4::splat(1.0f) / -k).x);
    apply2D(r, s, s.lambda[r.slot]);
}

void prepareRow(FrictionRow2& r, SolverState& s) { prepare2D(r, s); }

void prepareRow(PatchRow2& r, SolverState& s) {
    auto diag = [](V4 invm) { return M34{V4{1, 0, 0, 0} * invm, V4{0, 1, 0, 0} * invm, V4{0, 0, 1, 0} * invm}; };
    auto add = [](const M34& a, const M34& b) { return M34{a.r0 + b.r0, a.r1 + b.r1, a.r2 + b.r2}; };

    // K = ((TA·MA·TAᵀ + S·invmA·Sᵀ) + S·invmB·Sᵀ) + TB·MB·TBᵀ (0x88C560 twice for each)
    M34 k = mulBA(mulBA(r.s, diag(s.invMass[r.body])), transpose(r.s));
    k = add(mulBA(mulBA(r.ta, s.invInertia[r.body]), transpose(r.ta)), k);
    k = add(k, mulBA(mulBA(r.s, diag(s.invMass[r.other])), transpose(r.s)));
    k = add(k, mulBA(mulBA(r.tb, s.invInertia[r.other]), transpose(r.tb)));
    const V4 keep{1, 1, 0, 0};
    k.r0 = keep * k.r0;
    k.r1 = keep * k.r1;
    k.r2 = V4{0, 0, 1, 0} * k.r2;

    // The twist's term kept apart, as for one body, with both inverse masses
    const V4 inv = V4::splat(1.0f) / sqrt4(dot4(k.r2, k.r2));
    k.r2 = (s.invMass[r.body] + s.invMass[r.other]) * (inv * k.r2);
    k = inverse3(k);
    k.r2 = inv * V4{0, 0, 1, 0};
    r.k = k;
    r.sum = V4::splat(0.0f);
    applyPatch2(r, s, s.lambda[r.slot]);
}

void solveRow(NormalRow& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];
    const V4 x = jv1D(r, s) + r.bias;
    const V4 l = max4(r.meff * x + old, V4::splat(0.0f));

    apply1D(r, s, l - old);
    if (r.patch) r.patch->sum = r.patch->sum + l;
    s.lambda[r.slot] = l;
}

void solveRow(FrictionRow& r, SolverState& s) {
    const V4 limit = r.mu * s.lambda[r.normalSlot];
    const V4 old = s.lambda[r.slot];
    const V4 l = max4(min4(-jv1D(r, s) * r.meff + old, limit), -limit);

    apply1D(r, s, old - l);
    s.lambda[r.slot] = l;
}

void solveRow(NormalRow2& r, SolverState& s) {
    // ((linB + linA) + (angB + angA)) splat, plus the bias
    const V4 linA = s.linear[r.body] * r.jl;
    const V4 angA = r.jaA * s.angular[r.body];
    const V4 linB = -r.jl * s.linear[r.other];
    const V4 angB = r.jaB * s.angular[r.other];
    const V4 x = V4::splat(((linB.sumYXZ() + linA.sumYXZ()) + (angB.sumYXZ() + angA.sumYXZ())).x) + r.bias;
    const V4 old = s.lambda[r.slot];
    const V4 l = max4(r.meff * x + old, V4::splat(0.0f));

    apply2D(r, s, l - old);
    if (r.patch) r.patch->sum = l + r.patch->sum;
    s.lambda[r.slot] = l;
}

void solveRow(FrictionRow2& r, SolverState& s) {
    // ((angA + linA) + (angB + linB)) splat
    const V4 limit = r.mu * s.lambda[r.normalSlot];
    const V4 linA = r.jl * s.linear[r.body];
    const V4 angA = r.jaA * s.angular[r.body];
    const V4 linB = s.linear[r.other] * -r.jl;
    const V4 angB = r.jaB * s.angular[r.other];
    const V4 jv = V4::splat(((angA.sumYXZ() + linA.sumYXZ()) + (angB.sumYXZ() + linB.sumYXZ())).x);
    const V4 old = s.lambda[r.slot];
    const V4 l = max4(min4(-jv * r.meff + old, limit), -limit);

    apply2D(r, s, old - l);
    s.lambda[r.slot] = l;
}

void solveRow(PatchRow2& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];
    V4 l = -mulRows(r.k, jvPatch2(r, s)) + old;
    const V4 len = sqrt4(dot4(l, l));
    const V4 limit = r.mu * r.sum;

    r.sum = V4::splat(0.0f);
    if (limit.x < len.x && limit.y < len.y && limit.z < len.z) l = l * (limit / len);
    const V4 delta = l - old;
    applyPatch2(r, s, delta);
    s.lambda[r.slot] = old + delta;
}

void solveRow(PatchRow& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];
    const V4 limit = r.mu * r.sum;
    r.sum = V4::splat(0.0f);
    V4 l = old + mulRows(r.k, -jvPatch(r, s));
    const V4 len = sqrt4(dot4(l, l));
    if (limit.x < len.x && limit.y < len.y && limit.z < len.z) l = l * (limit / len);
    const V4 delta = l - old;
    applyPatch(r, s, delta);
    s.lambda[r.slot] = old + delta;
}

// --- the joints' rows --------------------------------------------------------------------------

namespace {

M34 diagonal(V4 invm) { return {invm * V4{1, 0, 0, 0}, V4{0, 1, 0, 0} * invm, V4{0, 0, 1, 0} * invm}; }
M34 sum(const M34& a, const M34& b) { return {a.r0 + b.r0, a.r1 + b.r1, a.r2 + b.r2}; }

// J·M·Jᵀ through 0x88C560 twice (mulBA(J, M), then with Jᵀ)
M34 sandwich(const M34& j, const M34& m) { return mulBA(mulBA(j, m), transpose(j)); }

// The bias's three lanes, w cleared (MOVSS of a zero, SHUFPS 0x24)
V4 bias3(V4 b) { return {b.x, b.y, b.z, 0}; }

// A bounded row's bias with its lane w replaced by x (MOVSS of itself, SHUFPS 0x24)
V4 biasX(V4 b) { return {b.x, b.y, b.z, b.x}; }

// M·v as (r0·v.x + r1·v.y) + r2·v.z (the same values as mulRows)
V4 mulM(const M34& m, V4 v) { return (m.r0 * v.xxxx() + m.r1 * v.yyyy()) + m.r2 * v.zzzz(); }

// The hinge's angular K⁻¹ (0x950230, 0x94FB10): diag(0, 1/k1, 1/k2), each inverse masked
M34 angularInverse(V4 k1, V4 k2) {
    const V4 i1 = (V4::splat(1.0f) / k1).masked();
    const V4 i2 = (V4::splat(1.0f) / k2).masked();
    return {V4{0, 0, 0, 0}, V4{0, i1.x, 0, 0}, V4{0, 0, i2.x, 0}};
}

}  // namespace

void prepareRow(BlockRow& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invm = s.invMass[r.body];
    const M34& m = s.invInertia[r.body];

    r.k = inverse3(sum(diagonal(invm), sandwich(r.ja, m)));
    s.linear[r.body] = invm * l0 + s.linear[r.body];
    s.angular[r.body] = mulRows(m, rowDots(r.ja, l0)) + s.angular[r.body];
}

void prepareRow(BlockRow2& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invmA = s.invMass[r.body], invmB = s.invMass[r.other];
    const M34& ma = s.invInertia[r.body];
    const M34& mb = s.invInertia[r.other];
    M34 k = sum(sandwich(r.jaA, ma), diagonal(invmA));

    k = sum(diagonal(invmB), k);
    r.k = inverse3(sum(sandwich(r.jaB, mb), k));
    s.linear[r.body] = s.linear[r.body] + invmA * l0;
    s.angular[r.body] = mulRows(ma, rowDots(r.jaA, l0)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - invmB * l0;
    s.angular[r.other] = mulRows(mb, rowDots(r.jaB, l0)) + s.angular[r.other];
}

void prepareRow(BoundedRow& r, SolverState& s) { prepare1D(r, s); }

void prepareRow(BoundedRow2& r, SolverState& s) { prepare2D(r, s); }

void prepareRow(HingeRow& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invm = s.invMass[r.body];
    const M34& m = s.invInertia[r.body];

    r.k = inverse3(sum(diagonal(invm), sandwich(r.ja, m)));

    // The two angular rows' axes: TA's columns 1 and 2
    const M34 cols = transpose(r.ta);
    const f32 k1 = (cols.r1 * mulM(m, cols.r1)).hsumYXZ() + 0.0f;
    const f32 k2 = (cols.r2 * mulM(m, cols.r2)).hsumYXZ() + 0.0f;

    r.kAng = angularInverse(V4::splat(k1), V4::splat(k2));
    s.linear[r.body] = s.linear[r.body] + invm * l0;
    s.angular[r.body] = mulRows(m, rowDots(r.ja, l0)) + s.angular[r.body];
    s.angular[r.body] = mulRows(m, rowDots(r.ta, r.lambdaAng)) + s.angular[r.body];
}

void prepareRow(HingeRow2& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invmA = s.invMass[r.body], invmB = s.invMass[r.other];
    const M34& ma = s.invInertia[r.body];
    const M34& mb = s.invInertia[r.other];
    M34 k = sum(sandwich(r.jaA, ma), diagonal(invmA));

    k = sum(diagonal(invmB), k);
    r.k = inverse3(sum(sandwich(r.jaB, mb), k));
    const M34 colsA = transpose(r.ta), colsB = transpose(r.tb);
    const f32 sa = (colsA.r1 * mulM(ma, colsA.r1)).hsumYXZ() + 0.0f;
    const f32 ta = (colsA.r2 * mulM(ma, colsA.r2)).hsumYXZ() + 0.0f;
    const f32 sb = (colsB.r1 * mulM(mb, colsB.r1)).hsumYXZ();
    const f32 tb = (colsB.r2 * mulM(mb, colsB.r2)).hsumYXZ();

    r.kAng = angularInverse(V4::splat(sa + sb), V4::splat(ta + tb));
    s.linear[r.body] = s.linear[r.body] + invmA * l0;
    s.angular[r.body] = mulRows(ma, rowDots(r.jaA, l0)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - invmB * l0;
    s.angular[r.other] = mulRows(mb, rowDots(r.jaB, l0)) + s.angular[r.other];
    s.angular[r.body] = mulRows(ma, rowDots(r.ta, r.lambdaAng)) + s.angular[r.body];
    s.angular[r.other] = mulRows(mb, rowDots(r.tb, r.lambdaAng)) + s.angular[r.other];
}

void solveRow(BlockRow& r, SolverState& s) {
    // Δ = clamp(−K⁻¹·(b + (Ja·ω + v)), ±b.w); λ += Δ
    const V4 old = s.lambda[r.slot];
    const V4 bound = r.bias.wwww();
    const V4 x = bias3(r.bias) + (mulRows(r.ja, s.angular[r.body]) + s.linear[r.body]);
    const V4 d = max4(min4(bound, -mulRows(r.k, x)), -bound);

    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ja, d)) + s.angular[r.body];
    s.lambda[r.slot] = old + d;
}

void solveRow(BlockRow2& r, SolverState& s) {
    // 0x952E20: J·V = ((JA·ωA + vA) − vB) + JB·ωB
    const V4 old = s.lambda[r.slot];
    const V4 jv = ((mulRows(r.jaA, s.angular[r.body]) + s.linear[r.body]) - s.linear[r.other]) +
                  mulRows(r.jaB, s.angular[r.other]);
    const V4 bound = r.bias.wwww();
    const V4 d = max4(min4(bound, -mulRows(r.k, bias3(r.bias) + jv)), -bound);

    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.jaA, d)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - s.invMass[r.other] * d;
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.jaB, d)) + s.angular[r.other];
    s.lambda[r.slot] = old + d;
}

void solveRow(BoundedRow& r, SolverState& s) {
    // Δ = clamp((Meff·(b' + J·V) + λ) − λ, ±b.w): the bound applies to each iteration's impulse
    const V4 old = s.lambda[r.slot];
    const V4 lin = r.jl * s.linear[r.body];
    const V4 ang = r.ja * s.angular[r.body];
    const V4 x = biasX(r.bias) + V4::splat((lin.sumYXZ() + ang.sumYXZ()).x);
    const V4 bound = r.bias.wwww();
    const V4 d = max4(min4(bound, (r.meff * x + old) - old), -bound);

    apply1D(r, s, d);
    s.lambda[r.slot] = old + d;
}

void solveRow(BoundedRow2& r, SolverState& s) {
    // Δ = clamp(Meff·(b' + J·V), ±b.w), J·V = (angA + linA) + (angB + linB)
    const V4 old = s.lambda[r.slot];
    const V4 linA = r.jl * s.linear[r.body];
    const V4 angA = r.jaA * s.angular[r.body];
    const V4 linB = s.linear[r.other] * -r.jl;
    const V4 angB = r.jaB * s.angular[r.other];
    const V4 x = biasX(r.bias) + V4::splat(((angA.sumYXZ() + linA.sumYXZ()) + (angB.sumYXZ() + linB.sumYXZ())).x);
    const V4 bound = r.bias.wwww();
    const V4 d = max4(min4(bound, r.meff * x), -bound);

    apply2D(r, s, d);
    s.lambda[r.slot] = old + d;
}

void solveRow(HingeRow& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];

    // The anchor: Δ = −K⁻¹·((Ja·ω + v) + b)
    const V4 x = (mulM(r.ja, s.angular[r.body]) + s.linear[r.body]) + r.bias;
    const V4 d = -mulRows(r.k, x);
    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ja, d)) + s.angular[r.body];
    const V4 l = old + d;

    // The axis: Δa = −K⁻¹·(TA·ω + b), on ω only
    const V4 y = mulM(r.ta, s.angular[r.body]) + r.biasAng;
    const V4 da = -mulRows(r.kAng, y);
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ta, da)) + s.angular[r.body];
    r.lambdaAng = da + r.lambdaAng;
    s.lambda[r.slot] = l;
}

void solveRow(HingeRow2& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];

    // 0x9506D0: ((JA·ωA + vA) − vB) + JB·ωB
    const V4 jv = ((mulRows(r.jaA, s.angular[r.body]) + s.linear[r.body]) - s.linear[r.other]) +
                  mulRows(r.jaB, s.angular[r.other]);
    const V4 d = -mulRows(r.k, r.bias + jv);

    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.jaA, d)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - s.invMass[r.other] * d;
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.jaB, d)) + s.angular[r.other];
    const V4 l = d + old;

    // 0x9505F0: TB·ωB + TA·ωA
    const V4 jva = mulRows(r.tb, s.angular[r.other]) + mulRows(r.ta, s.angular[r.body]);
    const V4 da = -mulRows(r.kAng, r.biasAng + jva);
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ta, da)) + s.angular[r.body];
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.tb, da)) + s.angular[r.other];
    r.lambdaAng = da + r.lambdaAng;
    s.lambda[r.slot] = l;
}

}  // namespace LyN::MotionLibrary
