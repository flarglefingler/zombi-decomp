#pragma once

#ifdef __APPLE__
#include <pthread/qos.h>
#endif

// The quality of service of the calling thread: where macOS runs it (the efficiency cores for
// Utility). The game's own background threads (the loader's worker, the sound streamer, the archive
// decoders) set it so they don't wake the performance cores for work nobody waits for. Nothing in the
// original: the PC build has no such notion (docs/performance_report.md, F16).
namespace core {

enum class ThreadQos {
    UserInitiated,  // work the player waits for (a level's load)
    Utility,        // background work that can take its time (streaming sound)
};

inline void setThreadQos(ThreadQos qos) {
#ifdef __APPLE__
    pthread_set_qos_class_self_np(qos == ThreadQos::Utility ? QOS_CLASS_UTILITY : QOS_CLASS_USER_INITIATED, 0);
#else
    (void)qos;
#endif
}

}  // namespace core
