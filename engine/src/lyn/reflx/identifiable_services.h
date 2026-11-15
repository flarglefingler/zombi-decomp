#pragma once

#include "abi/reflx_identifiable.h"

namespace ai { class ClassRegistrator; }

namespace reflx {

class IdentifiableServices final : public IdentifiableServicesInterface {
public:
    explicit IdentifiableServices(const ai::ClassRegistrator& classes) : classes_(classes) {}
    Node zd_Construct(u32 classHash) const override;
    std::vector<u8> zd_Write(const Node& value, u32 classHash, u32 kind, u8 mask) const override;
    void zd_Read(const std::vector<u8>& stream, Node& value, u8 mask) const override;

private:
    Node writeClass(const Node& value, u32 classHash, u32 kind, u8 mask) const;
    void readClass(const Node& source, Node& target, u8 mask) const;
    const ai::ClassRegistrator& classes_;
};

}  // namespace reflx
