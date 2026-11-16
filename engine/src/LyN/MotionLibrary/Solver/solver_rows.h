#pragma once

#include <deque>
#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/v4.h"

// The solver's state and its rows (docs/formats/motion_library.md 4.1–4.3): per body its world
// inverse inertia and inverse mass (M, 0x40 bytes) and its velocities (V, 0x20 bytes), a λ block
// of four lanes per row slot, and the rows by type, even against a static body, odd between two
// moving ones: contacts 0 / 1 (normal), 4 / 5 (patch), 6 / 7 (friction); joints 8 / 9 (a limit,
// solved as a normal), 10 / 11 (an anchor's 3D block), 12 / 13 (an orientation motor, the same
// block), 14 / 15 (a bounded 1D motor), 22 / 23 (a hinge's 5-DOF block). Each prepare and solve
// keeps the exe's packed operation order.
namespace LyN::MotionLibrary {

struct SolverState {
    std::vector<M34> invInertia;  // M: the world inverse inertia's rows
    std::vector<V4> invMass;      // M +0x30: the inverse mass, splat
    std::vector<V4> linear;       // V: v
    std::vector<V4> angular;      // V +0x10: ω
    std::vector<V4> lambda;       // S+0x170: the λ blocks (zeroed), by slot
    u32 nextSlot = 0;             // S+0x178
};

struct PatchRow;

// Type 0 (0x60 bytes): a contact's normal against a static body; λ ≥ 0
struct NormalRow {
    u16 body = 0, other = 0;  // +0, +2: the bodies' indices in the island
    u32 slot = 0;             // +4
    V4 bias;                  // +0x10
    V4 jl, ja;                // +0x20, +0x30
    V4 meff;                  // +0x40: 1/(−K), splat
    PatchRow* patch = nullptr;  // +0x50: the patch whose normal sum takes λ (an offset in the exe)
};

// Type 6 (0x70 bytes): a friction direction against a static body; |λ| ≤ μ·λ of its normal
struct FrictionRow {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 jl, ja;                // +0x20, +0x30
    V4 meff;                  // +0x40
    u32 normalSlot = 0;       // +0x50
    V4 mu;                    // +0x60, splat
};

// Type 4 (0xD0 bytes): a manifold's patch friction against a static body: two tangents and a twist
// in one 3x3 block, its impulse within μ times the patch's normal impulses
struct PatchRow {
    u16 body = 0, other = 0;
    u32 slot = 0;
    M34 s;    // +0x20: the linear Jacobian's rows (t1, t2, 0) transposed
    M34 t;    // +0x50: the angular one's (rc × t1, rc × t2, −n·r̄) transposed
    M34 k;    // +0x80: the effective mass's inverse
    V4 sum;   // +0xB0: this iteration's normal impulses
    V4 mu;    // +0xC0, splat
};

struct PatchRow2;

// Type 1 (0x70 bytes): a contact's normal between two moving bodies; λ ≥ 0. B's Jacobian is −Jl
// and JaB
struct NormalRow2 {
    u16 body = 0, other = 0;  // +0 A, +2 B
    u32 slot = 0;             // +4
    V4 bias;                  // +0x10
    V4 jl, jaA;               // +0x20, +0x30
    V4 meff;                  // +0x40: −(1/K), splat
    PatchRow2* patch = nullptr;  // +0x50: the patch whose normal sum takes λ (an offset in the exe)
    V4 jaB;                   // +0x60
};

// Type 7 (0x80 bytes): a friction direction between two moving bodies; |λ| ≤ μ·λ of its normal
struct FrictionRow2 {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 bias;                  // +0x10: (Δ·t)·(invH·−0), FLT_MAX in w; the solve doesn't read it
    V4 jl, jaA;               // +0x20, +0x30
    V4 meff;                  // +0x40
    V4 jaB;                   // +0x50
    u32 normalSlot = 0;       // +0x60
    V4 mu;                    // +0x70, splat
};

// Type 5 (0x100 bytes): a manifold's patch friction between two moving bodies
struct PatchRow2 {
    u16 body = 0, other = 0;
    u32 slot = 0;
    M34 s;    // +0x20: (t1, t2, 0) transposed (B's linear Jacobian is −S)
    M34 ta;   // +0x50: A's angular one, (rcA × t1, rcA × t2, −n·r̄) transposed
    M34 tb;   // +0x80: B's, (rcB × −t1, rcB × −t2, n·r̄) transposed
    M34 k;    // +0xB0: the effective mass's inverse
    V4 sum;   // +0xE0: this iteration's normal impulses
    V4 mu;    // +0xF0, splat
};

// Types 10 / 12 (0x80 bytes): a 3D block against a static body: the linear Jacobian I, the
// angular one the rows Ja (+0x20; the arm's skew (0x9355A0) for an anchor, I for a motor), K⁻¹
// (+0x50); the bias's w lane bounds each iteration's impulse
struct BlockRow {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 bias;  // +0x10
    M34 ja;   // +0x20
    M34 k;    // +0x50
};

// Types 11 / 13 (0xB0 bytes): a 3D block between two moving bodies (B's linear Jacobian −I, its
// angular one JB at +0x80)
struct BlockRow2 {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 bias;  // +0x10
    M34 jaA;  // +0x20
    M34 k;    // +0x50
    M34 jaB;  // +0x80
};

// Type 14 (0x50 bytes): a bounded 1D row against a static body (a hinge's motor, 0x955D40): Jl,
// Ja, Meff as a normal row's; |Δ| ≤ the bias's w lane each iteration
struct BoundedRow {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 bias;      // +0x10
    V4 jl, ja;    // +0x20, +0x30
    V4 meff;      // +0x40
};

// Type 15 (0x60 bytes): the same between two moving bodies (JB at +0x50, as a friction's)
struct BoundedRow2 {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 bias;      // +0x10
    V4 jl, jaA;   // +0x20, +0x30
    V4 meff;      // +0x40
    V4 jaB;       // +0x50
};

// Type 22 (0x100 bytes): a hinge's 5-DOF block against a static body: the anchor's 3D part (the
// bias +0x10, Ja +0x20, K⁻¹ +0x50, λ in the slot) and two angular rows across the axis (their
// Jacobian TA +0x80, the transposed (0, s, t); K⁻¹ +0xB0, diag(0, 1/k1, 1/k2); the bias +0xE0;
// their λ +0xF0 in the row itself, zeroed at each setup)
struct HingeRow {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 bias;      // +0x10
    M34 ja;       // +0x20
    M34 k;        // +0x50
    M34 ta;       // +0x80
    M34 kAng;     // +0xB0
    V4 biasAng;   // +0xE0
    V4 lambdaAng; // +0xF0
};

// Type 23 (0x160 bytes): the same between two moving bodies (JB +0x100, TB +0x130)
struct HingeRow2 {
    u16 body = 0, other = 0;
    u32 slot = 0;
    V4 bias;      // +0x10
    M34 jaA;      // +0x20
    M34 k;        // +0x50
    M34 ta;       // +0x80
    M34 kAng;     // +0xB0
    V4 biasAng;   // +0xE0
    V4 lambdaAng; // +0xF0
    M34 jaB;      // +0x100
    M34 tb;       // +0x130
};

// The rows of an island's solve, by type (deques keep their addresses: a normal row points to its
// patch). A limit (types 8 / 9) is a normal row with Jl = 0
struct SolverRows {
    std::deque<NormalRow> normals;        // 0
    std::deque<NormalRow2> normals2;      // 1
    std::deque<NormalRow> ccd;            // 2: a CCD contact against a static body (0x937120)
    std::deque<NormalRow2> ccd2;          // 3: ... between two moving ones
    std::deque<PatchRow> patches;         // 4
    std::deque<PatchRow2> patches2;       // 5
    std::deque<FrictionRow> frictions;    // 6
    std::deque<FrictionRow2> frictions2;  // 7
    std::deque<NormalRow> limits;         // 8
    std::deque<NormalRow2> limits2;       // 9
    std::deque<BlockRow> anchors;         // 10
    std::deque<BlockRow2> anchors2;       // 11
    std::deque<BlockRow> motors3;         // 12
    std::deque<BlockRow2> motors3_2;      // 13
    std::deque<BoundedRow> motors;        // 14
    std::deque<BoundedRow2> motors2;      // 15
    std::deque<HingeRow> hinges;          // 22
    std::deque<HingeRow2> hinges2;        // 23
};

void prepareRow(NormalRow& r, SolverState& s);     // 0x951A60
void prepareRow(FrictionRow& r, SolverState& s);   // 0x951A60
void prepareRow(PatchRow& r, SolverState& s);      // 0x953830
void prepareRow(NormalRow2& r, SolverState& s);    // 0x933760
void prepareRow(FrictionRow2& r, SolverState& s);  // 0x951670
void prepareRow(PatchRow2& r, SolverState& s);     // 0x9532D0
void solveRow(NormalRow& r, SolverState& s);       // 0x934050
void solveRow(FrictionRow& r, SolverState& s);     // 0x954570
void solveRow(PatchRow& r, SolverState& s);        // 0x953F70
void solveRow(NormalRow2& r, SolverState& s);      // 0x933C20
void solveRow(FrictionRow2& r, SolverState& s);    // 0x954150
void solveRow(PatchRow2& r, SolverState& s);       // 0x953CB0
void prepareRow(BlockRow& r, SolverState& s);      // 0x952C60
void prepareRow(BlockRow2& r, SolverState& s);     // 0x952900
void prepareRow(BoundedRow& r, SolverState& s);    // 0x951A60
void prepareRow(BoundedRow2& r, SolverState& s);   // 0x951670
void prepareRow(HingeRow& r, SolverState& s);      // 0x950230
void prepareRow(HingeRow2& r, SolverState& s);     // 0x94FB10
void solveRow(BlockRow& r, SolverState& s);        // 0x953120
void solveRow(BlockRow2& r, SolverState& s);       // 0x952F10
void solveRow(BoundedRow& r, SolverState& s);      // 0x952090
void solveRow(BoundedRow2& r, SolverState& s);     // 0x951C70
void solveRow(HingeRow& r, SolverState& s);        // 0x950B30
void solveRow(HingeRow2& r, SolverState& s);       // 0x9507C0

}  // namespace LyN::MotionLibrary
