#include "BootEnvironment/implementation.h"

#include "BootEnvironment/boot_sequence.h"

namespace LyN::BootEnvironment {

bool Implementation::sequenceReady() const {
    // 0xB95950: no player, or 0xBC1ED0 (the current entry's type is 4)
    return !sequence_ || sequence_->done();
}

}  // namespace LyN::BootEnvironment
