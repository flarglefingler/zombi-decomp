#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::SoundManager (hash 0xC0C58179, size 0x260, registration 0x102A5BC0, constructor
// 0x102A3CB0, vtable 0x1034A170; Mng_Sound.obj in the kit world _kit_interne): the sound fields
// of the loaded level, which their rabbids::SoundAreaForManager registers (+0x74), and what the
// game's sound reads from them every frame (the global parameters 0 and 16). The doors search its
// fields for their bind (docs/gpe/doors.md 9.2).
namespace rabbids {

class SoundManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundManager";

    // 0x102A3CB0: the weapons' switch mode (m_Sound_WeaponSwitch_VarId, +0x30). [I] Its other
    // reflected fields (the impacts' banks, the play limits, m_DEBUG_DisplayInformation_Sound)
    // aren't read: what uses them isn't mirrored.
    explicit SoundManager(const reflx::View& values);

    // 0x102A46C0: the value of a weapon's sound's switch variable 3 (Weapon_Reverb_Switch: 0 Gen,
    // 1 Street, 2 Ext Wide, 3 Indoor, 4 WareHouse) at a point: m_Sound_WeaponSwitch_VarId 1, 2 or
    // 3 as it is; 6 (the data's), the class of the layer-1 area at the point; else 0.
    // docs/gameplay/firearms.md 8.3
    i32 weaponSwitchValue(core::Vec3 point) const;
    // 0x102A4B90: an area UID's class, its tens (0..5; −1 and past 59: 0)
    static i32 areaClass(i32 uid);
    ~SoundManager() override;

    // vt+0x0C (0x102A5770): the attach, the AIManager's +0x40, the field list emptied. [I] As for
    // the interactive objects' manager, the instance's init does it here (T24).
    void zd_Init() override;
    // vt+0x1C: nothing (the AIManager runs the update)

    // vt+0x4C (0x102A51A0), the AIManager's update: [I] the sound zones' fade (+0x254, global
    // parameter 0, from the zones vt+0x48 collects, 0x102A4C00 / 0x102A4790) isn't mirrored; then
    // 0x102A5370: the first field whose listener is in a bind on layer 1 gives global parameter 16
    // its progression (+0x84).
    void update(f32 dt);

    // A registered field (8 bytes at +0x78: the field, its object's handle)
    struct Field {
        zd_MDF* field = nullptr;
        zd_OBJ* object = nullptr;  // [I] the object's reference-counted handle (its vt+0x14); the
                                   // engine's objects outlive the managers: always valid
    };
    // 0x102A45B0: added once (the entries whose object is gone dropped on the way)
    void fieldAdd(zd_MDF* field, zd_OBJ* object);
    // 0x102A50B0: its entry removed
    void fieldRemove(zd_MDF* field);
    const std::vector<Field>& fields() const { return fields_; }  // +0x74 (+0x78 data, +0x7C count)

private:
    std::vector<Field> fields_;
    f32 progression_ = 0;  // +0x84
    i32 weaponSwitchVarId_ = 0;  // +0x30 m_Sound_WeaponSwitch_VarId (6 in Mng_Sound.reflx)
};

}  // namespace rabbids
