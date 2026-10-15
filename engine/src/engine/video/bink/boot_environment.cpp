#include "bink/boot_environment.h"

#include "bink/startup.h"

namespace bink {

bool BootEnvironment::zd_SequenceReady() const {
    // 0xB95950: no player, or 0xBC1ED0 (the current entry's type is 4)
    return !sequence_ || sequence_->done();
}

}  // namespace bink
