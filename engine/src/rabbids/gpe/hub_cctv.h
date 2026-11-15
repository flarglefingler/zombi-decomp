#pragma once

#include <string>

#include "abi/ai_model.h"
#include "rabbids/reflx/reflection.h"

// rabbids::HUB_CCTV (hash 0xA121FC52, size 0x48, registration 0x10251710, constructor 0x102512B0,
// vtable 0x103456C8; base rabbids::AIBasic): a CCTV hub, the camera the scanner analyses to see an
// area's resources. The resources manager (docs/gameplay/loot.md 8) lists it at its start and
// takes its map and area for the spawners that name it; once analysed (its object's
// rabbids::ScannerPickable in state 4 or 5) or m_alreadyScanned, its area is scanned for the manager
// (m_HUB_Maps_Binding's hasBeenScanned, the profile's HUBStatus) and its own record (the world's
// HUB_CCTV records, not written to the files) remembers it for the session.
namespace rabbids {

class HUB_CCTV final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::HUB_CCTV";

    explicit HUB_CCTV(const reflx::View& values);

    // vt+0x10 (0x102516B0): the object's apply rank 0x11
    void zd_Reset() override;

    // vt+0x14 (0x10251600): scanned (+0x41) as the current world's record of the object has it
    // (0x101BE770)
    void zd_Init() override;

    // vt+0x18 (0x102515E0): listed with the resources manager (0x102C4B70)
    void zd_Start() override;

    // vt+0x1C (0x10251620): not scanned yet, or m_alreadyScanned: its object's ScannerPickable analysed
    // (0x1001B0F0, 0x101E0570) or m_alreadyScanned makes it scanned, the manager's area scanned
    // (0x102C5DB0), the world's record written (0x101C0220), m_alreadyScanned cleared
    void zd_Update(f32 dt) override;

    i32 mapId() const { return mapId_; }  // +0x30 m_mapId (an EnumRef's m_value)
    i32 area() const { return area_; }    // +0x38 m_area
    bool scanned() const { return scanned_; }

private:
    i32 mapId_ = 0;               // +0x30 m_mapId
    i32 area_ = 6;                // +0x38 m_area
    std::string areaTitle_;       // +0x3C m_areaTitle
    bool alreadyScanned_ = false; // +0x40 m_alreadyScanned
    bool scanned_ = false;        // +0x41
};

}  // namespace rabbids
