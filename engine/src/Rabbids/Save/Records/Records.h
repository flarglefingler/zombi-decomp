#pragma once

#include "Abi/ReflectionValue.h"

namespace rabbids_save {

void optionsRecordsRegister();
void profileRecordsRegister();
void worldRecordsRegister();
void recordConstruct(reflx::Node& value);
reflx::Node recordRead(const std::vector<u8>& stream, const char* className);

}  // namespace rabbids_save
