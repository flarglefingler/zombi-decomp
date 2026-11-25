#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::SoundManager (hash 0xC0C58179, size 0x260, registration 0x102A5BC0, constructor
// 0x102A3CB0, vtable 0x1034A170; Mng_Sound.obj in the kit world _kit_interne): the sound fields
// of the loaded level, which their rabbids::SoundAreaForManager registers (+0x74), and what the
// game's sound reads from them every frame (the global parameters 0 and 16). The doors search its
// fields for their bind (docs/gpe/doors.md 9.2).
namespace Rabbids {

class SoundManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundManager";

    // 0x102A3CB0, the fields of 0x102A5BC0: the weapons' switch mode (m_Sound_WeaponSwitch_VarId,
    // +0x30), the impacts' sound objects (m_Sound_ImpactBullet +0x34, m_Sound_ImpactMelee +0x3C,
    // m_Sound_ImpactTurret +0x44, m_Sound_ImpactBoot +0x4C, m_Sound_ImpactArrow +0x54) and their play
    // limits (m_Sound_CountTrameLimitation +0x5C, m_Sound_LimitationPlayInCountTrameLimitation
    // +0x60). [I] m_DEBUG_DisplayInformation_Sound isn't read: what uses it isn't mirrored.
    explicit SoundManager(const reflx::View& values);

    // 0x102A46C0: the value of a weapon's sound's switch variable 3 (Weapon_Reverb_Switch: 0 Gen,
    // 1 Street, 2 Ext Wide, 3 Indoor, 4 WareHouse) at a point: m_Sound_WeaponSwitch_VarId 1, 2 or
    // 3 as it is; 6 (the data's), the class of the layer-1 area at the point (the first field whose
    // snf::Interface vt+0x24 gives one); else 0. docs/gameplay/firearms.md 8.3
    i32 weaponSwitchValue(Gear::Vec3 point) const;

    // 0x102A4B90: an area UID's class, its tens (0..5; −1 and past 59: 0)
    static i32 areaClass(i32 uid);

    // 0x102A4800: the weapons' sounds in a door: the first field whose layer 1 has a current bind
    // (snf::Interface vt+0x10) gives the areas on its two sides (vt+0x14, both needed): `first` and
    // `second`, and the pair's item class (0x102A4A20: 10..18, the sound kits' items 11 + the
    // class of each side are the binds' shots), −1 when there's no bind, or a side has no area
    i32 weaponBindAreas(i32& first, i32& second) const;

    // 0x102A4A20: the class of a pair of different areas (−1 when they are the same or one is −1)
    static i32 areaPairClass(i32 first, i32 second);

    // +0x84: the progression through the bind that 0x102A5370 read last: instance parameter 5 of the
    // first side's cross-faded sound (the second side's gets 1 − it)
    f32 progression() const { return progression_; }

    ~SoundManager() override;

    // vt+0x0C (0x102A5770): the attach, the AIManager's +0x40, the field list emptied. [I] As for
    // the interactive objects' manager, the instance's init does it here (T24). Then the part of
    // its vt+0x48 (0x102A4C00, which the AI manager's init runs, 0x10284DB0) the impacts use: each
    // impact's sound helper on its object's sound kits (0x10039B30), when its reference is loaded
    // ([I] the key's model), its list untracked (0x10039B10). (The sound zones' list it also
    // builds, the zone of ID 5 of each object of the world, isn't built: no shipped .zde has that ID,
    // so it is always empty, docs/deviations.md T28.)
    void init() override;
    // vt+0x1C: nothing (the AIManager runs the update)

    // vt+0x4C (0x102A51A0), the AIManager's update: the impacts' play limits (a frame that played
    // an impact sound, its time at least dt, starts the next count: +0x68 0, +0x240 -1; the frame
    // counter +0x6C up to m_Sound_CountTrameLimitation, then 0 with the block +0x70 lifted); the
    // sound zones' fade (+0x254, global parameter 0, from the zones vt+0x48 collects, 0x102A4C00 /
    // 0x102A4790) isn't built (no shipped .zde has the zones' ID 5: the fade stays 0 and nothing reads it); then 0x102A5370: the first field whose listener is in a bind on
    // layer 1 gives global parameter 16 its progression (+0x84).
    void managerUpdate(f32 dt);

    // 0x102A4F10: an impact's sound, item 0 of the weapon type's impact kit (4 the arrow's, 6, 8, 0x15
    // and 0x16 melee's, 9 the boot's, 10 the turret's, any other the bullet's) with the Material
    // switch (4) the game material, following `object`; at most m_Sound_LimitationPlayInCountTrame-
    // Limitation a frame (+0x68 / dt, the frame's impacts' count), or a higher material than the
    // last one played, and once that many played, none until the frame counter's last frame
    void impactSoundPlay(i32 material, OBJ* object, i32 weaponType);

    void animalWater(OBJ* object);     // 0x102A4EE0: bullet-impact kit item 1
    void explosionWater(OBJ* object);  // 0x102A4EB0: bullet-impact kit item 2

    // A registered field (8 bytes at +0x78: the field, its object's handle)
    struct Field {
        MDF* field = nullptr;
        OBJ* object = nullptr;  // [I] the object's reference-counted handle (its vt+0x14); the
                                   // engine's objects outlive the managers: always valid
    };

    // 0x102A45B0: added once (the entries whose object is gone dropped on the way)
    void fieldAdd(MDF* field, OBJ* object);

    // 0x102A50B0: its entry removed
    void fieldRemove(MDF* field);
    const std::vector<Field>& fields() const { return fields_; }  // +0x74 (+0x78 data, +0x7C count)

private:
    std::vector<Field> fields_;
    size_t fieldsTraced_ = size_t(-1);  // tools: ZD_SOUND_FIELDS_TRACE prints the list's size when it changes
    f32 progression_ = 0;  // +0x84
    i32 m_Sound_WeaponSwitch_VarId = 0;  // +0x30 m_Sound_WeaponSwitch_VarId (6 in Mng_Sound.reflx)

    // The impacts' sounds: the objects (their keys) and each one's helper and list (+0x88 / +0xCC
    // bullet, +0xE0 / +0x124 melee, +0x138 / +0x17C turret, +0x190 / +0x1D4 boot, +0x1E8 / +0x22C
    // arrow)
    enum Impact { kBullet, kMelee, kTurret, kBoot, kArrow, kImpactCount };
    u32 impactObjects_[kImpactCount] = {};
    SoundKitPlayer impactSounds_[kImpactCount];
    SoundInstanceList impactLists_[kImpactCount];
    i32 countTrameLimitation_ = 0;        // +0x5C
    i32 limitationPlayInCountTrame_ = 0;  // +0x60 (-1: none)
    f32 impactTime_ = 0;                  // +0x68: the frame's impact sounds, dt each
    i32 frameCounter_ = 0;                // +0x6C
    bool impactBlocked_ = false;          // +0x70
    i32 lastMaterial_ = -1;               // +0x240 (the constructor's -1)
};

}  // namespace Rabbids
