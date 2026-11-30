// Reference (source): the box setter of a sweep-and-prune reference, transcribed from ZOMBI.exe (0xB7FB60, scalar SSE:
// built with -ffp-contract=off). Specified by docs/formats/sweep_and_prune.md.
#include "SweepAndPrune/Reference.h"

#include <cstring>

namespace LyN::SweepAndPrune {

namespace {

// The margin each side of a box grows by (the float at 0xD25080)
constexpr f32 kBoxMargin = 0.01f;

}  // namespace

void Reference::boxSet(const f32* nineFloats) {
    // 0xB7FB60: memcpy(+8, box, 0x24), then the low side of each axis less the margin and the high side plus it
    // (the order of the exe's writes: x low, x high, y low, y high, z low, z high)
    f32 copy[9];
    std::memcpy(copy, nineFloats, sizeof copy);
    unused_ = {copy[0], copy[1], copy[2]};
    min_ = {copy[3], copy[4], copy[5]};
    max_ = {copy[6], copy[7], copy[8]};

    min_[0] = min_[0] - kBoxMargin;
    max_[0] = max_[0] + kBoxMargin;
    min_[1] = min_[1] - kBoxMargin;
    max_[1] = max_[1] + kBoxMargin;
    min_[2] = min_[2] - kBoxMargin;
    max_[2] = max_[2] + kBoxMargin;
}

}  // namespace LyN::SweepAndPrune
