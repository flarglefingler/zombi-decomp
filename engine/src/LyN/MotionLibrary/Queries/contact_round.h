#pragma once

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Collision/Gjk.h"

// The contact of two round shapes by their GJK distance (0x8BC7A0 sphere–sphere, 0x8BD5D0
// sphere–capsule, 0x8BCD50 capsule–sphere, 0x8BD040 capsule–capsule: one body, four distances).
// `g` is the distance of the target (A, still, radius rA) and the cast shape (B, radius rB). Apart
// by more than 1e−5 ((distance − rB) − rA) they give one contact: the separation, the normal from
// the target to the cast shape ((onA − onB) / distance), the surface point on the cast shape at
// +0x10 (rB·n + onB) and the one on the target at +0x20 (−rA·n + onA); touching or overlapping,
// none.
namespace LyN::MotionLibrary {

// Returns the contact count (0 or 1) and writes `out` when it is 1
u32 roundContact(const GjkResult& g, f32 rA, f32 rB, Contact& out);

}  // namespace LyN::MotionLibrary
