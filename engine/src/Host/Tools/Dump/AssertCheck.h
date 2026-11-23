#pragma once

// zd_dump --check-assert (AssertCheck.cpp): the assert layer's checks (Gear/Logging/Assert.h, Sink.h, FatalBox.h and the
// start-up boxes of App/StartupError.h). Returns 1 when one failed.
namespace Host::Tools {
int assertCheck();
}
