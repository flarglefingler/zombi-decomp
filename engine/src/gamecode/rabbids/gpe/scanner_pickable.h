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
    // 0x101E05B0: its scan's state (+0xC8) is 2 or 5, which a pickup that must be scanned waits for
    // (0x10169BB0). [I] The scanner isn't implemented: the state stays 0
    bool scanDone() const { return scanState_ == 2 || scanState_ == 5; }
    // 0x101E0620: +0xCC cleared (a door's Exec_UnlockAll; [I] what it is isn't traced)
    void zd_ClearCC() { cc_ = false; }

private:
    bool scanned_ = false;     // +0xC1
    bool doorOpened_ = false;  // +0xC3
    i32 scanState_ = 0;        // +0xC8
    bool cc_ = false;          // +0xCC
};

}  // namespace rabbids
