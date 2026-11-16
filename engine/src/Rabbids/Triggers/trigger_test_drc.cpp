// sharedLib::TriggerTest's tests on the GamePad (DRC) manager: which application is current, and the touch
// screen's press (docs/gameplay/pad_upgrades.md 2.1, docs/gameplay/inventory.md 2.3). No shipped object names
// either; they are registered as the DLL registers them (0x10036F60) and pinned by tools/check_pad_methods.py.

#include "Abi/Input.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/TriggerTest.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

namespace {
// 0x1002E0D0's parameter struct (0x991977BB, sharedLib::TriggerTest::DRCAppli..., 8 bytes): i_playerID +0 (never read),
// i_applicationType +4. The SCR stock's first two words are the same two (0x10030770)
constexpr size_t kStockPlayer = 0, kStockApplicationType = 4;
}  // namespace

i32 drcApplicationActive(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E0D0 -> 0x10030770 {i_playerID, i_applicationType}: the DRC manager's current application
    // (+0x658, 0x102ABD10) is the type. No other field is read: the player's id has no effect. A trigger whose
    // struct is missing is false (the stock path returns 0 with no pointer)
    i32 type = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        type = i32(stockWord(stock, kStockApplicationType));
    } else if (const reflx::View* v = methodParams(p)) {
        type = v->i32Field("i_applicationType").value_or(0);
    } else {
        return 0;
    }

    const DRCManager* drc = DRCManager::instance();
    return drc && drc->current() == type ? 1 : 0;
}

i32 drcIsPressedByPlayer(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E100 -> 0x100307D0 {m_PlayerId} (0xF3B9D73D): the game player of that slot (0x102DBCF0's test: the slot
    // below 4 and in use, then its record +0x34, the controller) and the io interface's vt+0xA8 (0xBB48C0, the
    // just-released test) asked of the Xbox pad's index (vt+0x20, 0xBA09D0: 0 when pad 0 exists, else -1) with the
    // mask 1: the DLL calls vt+0x20 with one argument it doesn't take (its `ret` leaves the 1 on the stack), so the
    // mask the next call reads from the stack is that 1. [I] The engine has the Xbox pad only; the Wii U's touch
    // screen is the DRC pad index (vt+0x18, always -1 on PC), which this test never asks
    u32 player = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        player = stockWord(stock, kStockPlayer);
    } else if (const reflx::View* v = methodParams(p)) {
        player = u32(v->i32Field("m_PlayerId").value_or(0));
    } else {
        return 0;
    }

    PlayerManager* pm = PlayerManager::instance();
    if (player >= 4 || !pm || !pm->slotActive(player)) return 0;
    const Player* gp = pm->player(player);
    if (!gp || !gp->controller) return 0;
    io::Interface* io = g_io_Interface;
    if (!io) return 0;

    return io->padJustReleased(io->xboxPadIndex(), 1) ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
