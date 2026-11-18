#pragma once

#include <functional>

#include "Gear/Types.h"

// The packer's one way of running work on several threads: `work(index)` for every index below `count`, handed out in
// runs of `batch` consecutive indices (neighbouring archive entries share LZO chunks, so a run keeps them together).
// `threads` 0 means the machine's. The first exception stops the others and is rethrown on the calling thread.
// Ours.

namespace Host::DataPack {

unsigned resolveThreads(unsigned threads);
void parallelFor(size_t count, unsigned threads, size_t batch, const std::function<void(size_t)>& work);

}  // namespace Host::DataPack
