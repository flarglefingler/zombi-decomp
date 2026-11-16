#pragma once

namespace Host::Tools {
// Synthetic query checks: discovery order, shape geometry, filters, ignore list and capacity.
int motionOverlapCheck();

// A box query at a non-finite place against a capsule and a box (MPR, 0x91ACF0): deviation 15's guard, which
// tools/check_mpr_non_finite.py runs with and without
int motionNonFiniteCheck();

// 30,000 random finite pairs through MPR (box-capsule and every pair with a hull): its overlaps counted by pair kind;
// run with and without deviation 15's guard, which must not change one answer (ZD_MPR_STATS=1 adds the most steps its
// loops took)
int motionMprSweep();
}  // namespace Host::Tools
