#pragma once

#include <string>
#include <vector>

#include "abi/reflx_value.h"

namespace reflx {

// The registered field at class+4 (0xBB34A0). Storage is native; the descriptor
// retains the PC type/kind/mask, nested class and fixed array dimensions.
struct zd_FieldDescriptor {
    std::string name;
    u32 hash = 0;
    u32 type = 0;
    u32 classHash = 0;
    u32 fixedCount = 0;
};

using zd_RecordConstructor = void (*)(Node&);

struct zd_RecordDescriptor {
    std::string name;
    u32 hash = 0;
    std::vector<zd_FieldDescriptor> fields;  // registration order; writer walks it backwards
    zd_RecordConstructor construct = nullptr;
};

// 0xBB1080, vtable 0xD14E6C. The DLL registers records with ClassRegistrator,
// then asks this engine interface to serialize them (DLL 0x101B7820).
class IdentifiableServicesInterface {
public:
    virtual Node zd_Construct(u32 classHash) const = 0;
    virtual std::vector<u8> zd_Write(const Node& value, u32 classHash, u32 kind, u8 mask) const = 0;
    virtual void zd_Read(const std::vector<u8>& stream, Node& value, u8 mask) const = 0;

protected:
    ~IdentifiableServicesInterface() = default;
};

}  // namespace reflx
