#pragma once

#include "abi/reflx_value.h"

namespace rabbids_save {

void zd_OptionsRecordsRegister();
void zd_ProfileRecordsRegister();
void zd_WorldRecordsRegister();
void zd_RecordConstruct(reflx::Node& value);
reflx::Node zd_RecordRead(const std::vector<u8>& stream, const char* className);

}  // namespace rabbids_save
