#pragma once

#include <string>

// zd_dump <Data dir> --check-functions-mapping (FunctionsMappingCheck.cpp): the AIFunctionsMapping.txt check against
// the compiled function table. Returns 1 when a check failed.
namespace Host::Tools {
int functionsMappingCheck(const std::string& dataFolder);
}
