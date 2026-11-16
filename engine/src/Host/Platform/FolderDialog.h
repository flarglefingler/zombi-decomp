#pragma once

#include <string>

// A native folder picker, for the plain boot's first launch without a Data folder (App/data_folder.h).
namespace Host::Platform {

// Shows macOS's open panel for one folder, with `message` above its list, before the window
// opens (SDL's application is made first, so the window that follows belongs to the same one).
// The chosen folder, or empty when the user cancels.
std::string chooseFolder(const char* message);

}  // namespace Host::Platform
