#pragma once

// zd_dump --check-display-start (DisplayStartCheck.cpp): the display state the exe starts with, read from the global
// profile (0x6D81B0), and the window's start state taken from it. Returns 1 when a check failed.
namespace Host::Tools {
int displayStartCheck();
}
