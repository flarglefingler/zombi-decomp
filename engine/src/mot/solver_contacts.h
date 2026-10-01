#pragma once

#include <deque>

#include "mot/solver_rows.h"

// The contact rows of a manifold (docs/formats/motion_library.md 4.4), chosen by 0x90D4C0 on body
// B: static, per point a normal row and two friction rows (0x90C6D0), or a normal row per point and
// one patch row for the manifold (0x90B4C0); moving, the same with both bodies' Jacobians
// (0x90BD90, 0x90AA60). The friction is √(μA·μB) (0x90A030, mode 5), the restitution the
// larger; a mesh's material is the one of the triangle of the manifold's first point. Each point's
// λ slot is noted in the manifold for the store (0x90D170).
namespace mot {

struct Manifold;

// The rows the setup appends to (deques keep their addresses: a normal row points to its patch)
struct ContactRows {
    std::deque<NormalRow> normals;      // type 0
    std::deque<PatchRow> patches;       // type 4
    std::deque<FrictionRow> frictions;  // type 6
    std::deque<NormalRow2> normals2;      // type 1
    std::deque<PatchRow2> patches2;       // type 5
    std::deque<FrictionRow2> frictions2;  // type 7
};

// The solver's constants for the contacts (S[3], S[5], S[7], S[8])
struct ContactConstants {
    f32 invH = 0;
    f32 baumgarte = 0;
    f32 allowedPenetration = 0;
    f32 restitutionCut = 0;
};

void setupContactPoints(Manifold& m, const ContactConstants& c, SolverState& s, ContactRows& rows);  // 0x90C6D0
void setupContactPatch(Manifold& m, const ContactConstants& c, SolverState& s, ContactRows& rows);   // 0x90B4C0
// Body B moving too: per point a type 1 normal and two type 7 frictions (0x90BD90), or a type 1
// normal per point and one type 5 patch (0x90AA60)
void setupContactPoints2(Manifold& m, const ContactConstants& c, SolverState& s, ContactRows& rows);  // 0x90BD90
void setupContactPatch2(Manifold& m, const ContactConstants& c, SolverState& s, ContactRows& rows);   // 0x90AA60

}  // namespace mot
