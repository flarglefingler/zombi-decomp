#pragma once

// zd_dump --check-log-sinks (LogSinksCheck.cpp): the log layer's sink list, levels and file sink (Gear/Logging/LogSink.h,
// Module.h, LogFile.h). Returns 1 when one failed. `executable` is how the check starts the probe runs it compares.
// logSinksProbe is the body of `zd_dump - --log-sinks-probe <mode> [folder]`: the child run those comparisons start (it
// writes sample lines through the layer and ends in the way its mode says; it opens no Data folder).
namespace Host::Tools {
int logSinksCheck(const char* executable);
int logSinksProbe(int argc, char** argv);
}  // namespace Host::Tools
