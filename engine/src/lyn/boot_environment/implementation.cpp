#include "boot_environment/implementation.h"

#include "boot_environment/boot_sequence.h"

namespace bootEnvironment {

bool Implementation::zd_SequenceReady() const {
    // 0xB95950: no player, or 0xBC1ED0 (the current entry's type is 4)
    return !sequence_ || sequence_->done();
}

}  // namespace bootEnvironment
