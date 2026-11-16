// rabbids::MiniMap's trust question: an online loot's "Trusted" / "Not trusted" on the GamePad's touch
// (docs/gameplay/minimap.md 4.8). Nothing in the DLL asks it (+0x444's 0x200000 is never set): it stays
// closed.
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void MiniMap::trustZonesFree() {
    // 0x101E8560 (the controller's 0x10196BE0)
    PlayerManager* pm = PlayerManager::instance();
    for (u32& z : trustZones_) {
        if (z == PlayerManager::kZones) continue;
        if (pm) pm->zoneRemove(z);
        z = PlayerManager::kZones;
    }
}

void MiniMap::trustReset() {
    // 0x101EBE60
    state_ &= ~0x600000u;
    trustTarget_ = nullptr;
    trustTimer_ = 5.0f;
    if (controller_) trustZonesFree();  // 0x101E8560
}

void MiniMap::trustUpdate(f32 dt) {
    // 0x101ECB50: asked (0x100000, 0x200000, +0x350) with time left (+0x34C): the time counted; the loot's
    // trust asked (0x101D8290) has its zones (0x101E8470) and answers (0x101E8130): unanswered, the
    // question drawn (0x400000); else its zones freed and not drawn. Not asked: closed (0x101EBE60).
    // [I] The online loot (0x101D8290, 0x101E8130's 0x1017FBB0 / 0x1017F5F0) isn't mirrored: never asked
    if ((state_ & 0x100000) && (state_ & 0x200000) && trustTarget_ && 0.0f <= trustTimer_) {
        trustTimer_ = trustTimer_ - dt;
        trustZonesFree();
        state_ &= ~0x400000u;
        return;
    }

    trustReset();
}

void MiniMap::trustDraw() {
    // 0x101E98E0: asked with a target: the loot's question (0x1017F2C0) and, drawn, "+" and "−" at the
    // rectangles (+0x30C, +0x318) in the controller's view (STR). [I] Never asked (0x101ECB50)
    if (!(state_ & 0x200000) || !trustTarget_) return;
}

}  // namespace rabbids
