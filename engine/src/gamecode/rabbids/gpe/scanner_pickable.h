#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::ScannerPickable (hash 0x6BCC1851, size 0xF0, registration 0x101E1900, constructor
// 0x101E18E0): what the DRC's scanner tags (m_type, m_Text_Oasis_ID, m_ScanDuration...). A door
// carries one (its _Scan AI); its Opening enter marks it (+0xC3, 0x10155140 through 0x1001B0F0). The
// scanner isn't implemented: the instance exists so that the door's searches through its AI
// instances find one per modifier, as in the game (docs/gpe/doors.md 3, stage 1).
namespace rabbids {

class ScannerPickable final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ScannerPickable";
    static constexpr u32 kHash = 0x6BCC1851;

    explicit ScannerPickable(const reflx::View&) {}

    // +0xC3: set by a door that opens (what the scanner makes of it isn't traced)
    void doorOpenedSet() { doorOpened_ = true; }
    // +0xC1: scanned by the DRC's scanner (a jammer's death waits for it; [I] the scanner isn't
    // implemented: never)
    bool scanned() const { return scanned_; }

private:
    bool scanned_ = false;     // +0xC1
    bool doorOpened_ = false;  // +0xC3
};

}  // namespace rabbids
