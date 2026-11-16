#pragma once

#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/UserInterface/StringStruct.h"

// rabbids::ShortcutLoading (hash 0xFD587D70, 0x2B8 bytes, base rabbids::InteractiveCallback;
// registration 0x101B3F60, constructor 0x101B2FF0, vtable 0x10336F18; the 10 sewer manholes,
// GPE_ShortcutManhole): a manhole's interaction (docs/gameplay/flow/macro_map.md 5). Locked, its use
// opens the GamePad's mashing (application 30, mode 1) whose success unlocks it: its shortcut discovered
// on the game manager's list, its prompt the navigation's, its activated visual. Unlocked, its use
// opens the GamePad's map to travel (the DRC manager's 0x102AC9A0), which tells it the generic action
// to play (vt+0xF8): 0x100002D back out, 0x100002E down into the sewer.
namespace Rabbids {

class ShortcutLoading final : public InteractiveCallback {
public:
    static constexpr const char* kClassName = "rabbids::ShortcutLoading";

    // 0x101B2FF0 and the reflected fields (0x101B3F60)
    explicit ShortcutLoading(const reflx::View& values);

    // vt+0x10 (0x101B3C50): the callback's reset (0x1015E440); +0x98 0, enabled (+0xA1); its base
    // position and direction its object's position and sight (+0x228, +0x21C); locked; the prompt the
    // unlock's (m_UnlockParams, 0x10098A10)
    void reset() override;

    // vt+0x14 (0x101B3BB0): with the game manager, its shortcut item (by m_ShortcutId) discovered while it's
    // locked: unlocked (0x101B3AB0); its visuals (0x101B39E0)
    void init() override;

    // vt+0x1C -> vt+0x48 (0x101B3280): the callback's update (0x1015D790), then the base position and
    // direction its object's again
    void update(f32 dt) override;

    // vt+0xC4 (0x101B3570): the saved generic action (vt+0xFC) 0x100002C unlocked, 0x1000029 locked; the
    // callback's begin (0x1015E300); with the player, a reach waypoint and m_Reach_Teleport, the
    // waypoint put at its distance from the manhole on the player's side, facing the manhole (the
    // object's banking up, 0x102FF6F0; vt+0x40)
    void startUse(Player* player) override;

    // vt+0xC8 (0x101B37D0): the base's lock (0x1015E380); unlocked, the DRC manager's travel from it
    // (0x102AC9A0), else its mashing in mode 1 on it (0x102ACA00(1, object))
    void use(Player* player) override;

    // vt+0xCC (0x101B3840): aborted, the macro map travelling (0x102ABE50): its travel closed (0x102ACCF0),
    // else the mashing's close (0x102ACD50); then the callback's end (0x1015E3E0)
    void endUse(bool aborted) override;

    // 0x101B3AB0 (the mashing's success in mode 1, 0x1022FB10; the init): unlocked (+0x2B0), the prompt
    // the navigation's (m_NavigateParams) shown again (0x1015E020), the game manager's discovery
    // (0x101B38D0); with its scanner pickable and two shortcuts discovered (or no game manager), its
    // minimap mark 0x13 (0x101DF010) and the pickable analysed (0x101E0800(5, 1)); its visuals
    void unlock();

    // vt+0xF8: the generic action the use plays now (the macro map's 0x100002D / 0x100002E, the
    // mashing's 0x100002A / 0x100002B)
    void animToPlaySet(i32 action) { genericActionSet(action); }
    bool unlocked() const { return unlocked_; }  // +0x2B0
    i32 shortcutId() const { return m_ShortcutId; }  // +0x270

private:
    // 0x101B39E0: m_ActivatedVisual's render on while unlocked, m_ClosedVisual's while locked (their
    // MDF 3, MDF_ControlRenderSet)
    void visualsUpdate();

    i32 m_ShortcutId = 0;           // +0x270 m_ShortcutId (a data::EnumRef's value)
    StringStruct m_UnlockParams;      // +0x278 m_UnlockParams (rabbids::ShortcutLoading::StateSpecific {m_Text})
    StringStruct m_NavigateParams;    // +0x28C m_NavigateParams
    u32 m_ClosedVisual = 0;         // +0x2A0 m_ClosedVisual
    u32 m_ActivatedVisual = 0;      // +0x2A8 m_ActivatedVisual
    bool unlocked_ = false;        // +0x2B0
};

}  // namespace Rabbids
