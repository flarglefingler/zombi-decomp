#pragma once

#include "Tools/Play/HeadlessOptions.h"

// One run of ZOMBI --headless: the options (HeadlessOptions) and the run itself, whose steps are the member functions
// of the Headless*.cpp files.
namespace Host::Tools {

struct HeadlessRun : HeadlessOptions {
    int execute(int argc, char** argv);
};

}  // namespace Host::Tools
