#pragma once

// SnpChecks (header): the golden check of zd_physics for LyN's sweep-and-prune manager (LyN/SweepAndPrune), against
// the exe's own (tools/snp_golden.py: the exe's code run under an x86 emulator, outside the repository).

namespace Host::Tools {

// zd_physics <Data> --snp-check <file>: each scenario of the file (a line `M` starts one) makes the same references,
// moves the same bodies, queues the same boxes and flushes, suspends, frees and trims the engine's manager as the
// exe's. After each flush and each change of the lists the hash of the manager's words (the three lists' endpoints,
// the slots, the queue, the suspended references, each reference's flags, boxes and pairs, the pair bits) must be
// the exe's, and each pair query must give the same references in the same order. Returns 1 on any difference.
int snpCheck(const char* file);

}  // namespace Host::Tools
