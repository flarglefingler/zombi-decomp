#pragma once

#include <array>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// The managers that know the game's surface materials (the "game material" a physics hit reports):
//   GMatManager (rabbids::GMatManager, the kit's Mng_GMat.obj AI): what each of the 24 game materials does to a
//   bullet (how much it slows it, whether the scanner sees through it), to an actor standing on it (damage) and to
//   the ear (the noise the main character makes on it), and the ray that finds the material under a point.
//   MaterialAssociationManager (rabbids::MaterialAssociationManager, MNG_Material_Association.obj): the table
//   from a living skin material to its infected counterpart, which the outfits' shapes read.
// Was: gmat_manager.h (GMatManager), material_association_manager.h (MaterialAssociationManager).
// Specs: docs/player.md (Footsteps), docs/gameplay/firearms.md 4.2, docs/gameplay/zombies.md 5.10.

namespace Rabbids {

// rabbids::GMatManager (Mng_GMat.obj's AI, in the kit world _kit_interne; registration
// 0x102A92A0): the game materials' manager. Here: its ground ray (0x102A9050), which the
// puppet's footsteps (0x10274760) and the actor's landing (0x100DB340) read the surface's sound id
// with (docs/player.md, Footsteps), the bullets' penetration coefficients by game material
// (0x102A9020, docs/gameplay/firearms.md 4.2), the materials' m_LookThrough (the scanner's sight),
// the damage records (m_Materials: a surface that hurts the actor standing on it, 0x102A8EB0) and
// the main character's audio stimuli (m_AudioStimulusData: the noise a surface makes by the speed,
// 0x102A8F70; docs/gameplay/zombies.md 5.10).
class GMatManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GMatManager";

    explicit GMatManager(const reflx::View& manager);
    ~GMatManager() override;
    void init() override;

    // [I] The gamecode reaches it through its managers (DAT_1038D7B4 + 0x70), which aren't
    // mirrored: the one in the world.
    static GMatManager* instance();

    // How many game materials the manager's list holds (m_ListPenetratingCoefByGMat: a fixed array of 24,
    // 8 bytes each from +0x30): the bound of penetratingCoef() and lookThrough()
    static constexpr u32 kGameMaterialCount = 0x18;

    // 0x102A9050: a ray through physics::Interface (world 0, the default query mask, one hit)
    // from start − 0.5·dir along dir × m_Direction_CoefAdd, ignoring `ignore`'s bodies; the first
    // hit's object into *hitObject and its position into *hitPosition (when given), and its
    // surface's sound id (hit vt+0xC) returned; 0 when nothing is hit.
    u32 groundRay(const Gear::Vec3& start, const Gear::Vec3& direction, OBJ* ignore, OBJ** hitObject,
                  Gear::Vec3* hitPosition) const;

    // 0x102A9020: a game material's m_PenetratingCoef (m_ListPenetratingCoefByGMat, +0x30 + id × 8),
    // 100 for an id past the list's 24
    f32 penetratingCoef(u32 gameMaterial) const;

    // 0x102A9000: a game material's m_LookThrough (+0x34 + id × 8), false for an id past the list's 24
    // (the scanner's sight through a hit, 0x101D8B20)
    bool lookThrough(u32 gameMaterial) const {
        return gameMaterial < lookThrough_.size() && lookThrough_[gameMaterial];
    }

    // The seconds between damage samples of the manager's default record (0x102A8EB0: 0.5 s)
    static constexpr f32 kDefaultDamageTimer = 0.5f;

    // A damage record (m_Materials' element, 0x10 bytes): what a game material does to an actor
    // standing on, under or against it
    struct Damage {
        i32 id = -1;               // m_Gmat_Id
        f32 humans = 0;            // m_Damages_Humans: the damage to a human (an actor of m_type 0x15)
        f32 freaks = 0;            // m_Damages_Freaks: to any other
        f32 timer = kDefaultDamageTimer;  // m_Timer_Damages: the seconds to the actor's next sample
    };

    // 0x102A8CF0: a ray (the same origin and length as groundRay's, query mask 0x801) through
    // physics::Interface, ignoring `ignore`'s bodies; the first hit's game material id (hit vt+0x10,
    // −1 for none) and its object into *hitObject
    i32 materialRay(const Gear::Vec3& start, const Gear::Vec3& direction, OBJ* ignore, OBJ** hitObject) const;

    // 0x102A8EB0: the record of a game material id: the list's (the first of that id), else for any
    // id but −1 the manager's default record (+0x114: the id, no damage, 0.5 s); null for −1
    const Damage* damageRecord(i32 gameMaterial);

    // 0x102A8F30: the list's record of that id only, null without one (the actor's DYN contact)
    const Damage* damageRecordListed(i32 gameMaterial) const;

    // 0x102A8F70: the noise `gameMaterial` makes at `speed` (of `maxSpeed`): its audio stimulus's
    // curve at |speed| / maxSpeed (1 past it), 0 without a record or curve
    f32 audioStimulus(i32 gameMaterial, f32 speed, f32 maxSpeed) const;

private:
    f32 m_Direction_CoefAdd = 0;  // m_Direction_CoefAdd (+0x100)
    std::array<f32, kGameMaterialCount> penetratingCoef_{};  // +0x30
    std::array<bool, kGameMaterialCount> lookThrough_{};     // +0x34
    std::vector<Damage> m_Materials;               // +0xF4: m_Materials
    Damage defaultDamage_;                      // +0x114
    struct AudioStimulus {
        i32 materialType = 0;                   // m_MatType
        MathCurve* distanceBySpeed = nullptr;  // m_DistanceBySpeed
    };

    std::vector<AudioStimulus> m_AudioStimulusData;   // +0x108: m_AudioStimulusData
};

// The shipped MNG_Material_Association.obj maps a living skin material ID to its
// infected counterpart. 0x10279880 uses this manager for Shape_Manager kind 0.
class MaterialAssociationManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MaterialAssociationManager";

    explicit MaterialAssociationManager(const reflx::View& values);
    void init() override;  // vtable +0x14, 0x102C8A30: CharactersCyclingManager +0xEC

    i32 zombieMaterial(i32 humanMaterial) const;  // 0x102C89F0: first match, else unchanged

private:
    struct Association {
        i32 human = 0, zombie = 0;
    };

    std::vector<Association> associations_;
};

}  // namespace Rabbids
