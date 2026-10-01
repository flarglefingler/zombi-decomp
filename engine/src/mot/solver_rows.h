#pragma once

#include <vector>

#include "core/types.h"
#include "mot/v4.h"

// The solver's state and its rows (docs/formats/motion_library.md 4.1–4.3): per body its world
// inverse inertia and inverse mass (M, 0x40 bytes) and its velocities (V, 0x20 bytes), a λ block
// of four lanes per row slot, and the rows by type: against a static body 0 (normal), 4 (patch),
// 6 (friction); between two moving bodies 1, 5, 7. Each prepare and solve keeps the exe's packed
// operation order.
namespace mot {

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

}  // namespace mot
