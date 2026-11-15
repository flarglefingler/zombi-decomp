#pragma once

#include <array>
#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/reflx/reflection.h"

// rabbids::GMatManager (Mng_GMat.obj's AI, in the kit world _kit_interne; registration
// 0x102A92A0): the game materials' manager. Here: its ground ray (0x102A9050), which the
// puppet's footsteps (0x10274760) and the actor's landing (0x100DB340) read the surface's sound id
// with (docs/player.md, Footsteps), the bullets' penetration coefficients by game material
// (0x102A9020, docs/gameplay/firearms.md 4.2), the materials' m_LookThrough (the scanner's sight),
// the damage records (m_Materials: a surface that hurts the actor standing on it, 0x102A8EB0) and
// the main character's audio stimuli (m_AudioStimulusData: the noise a surface makes by the speed,
// 0x102A8F70; docs/gameplay/zombies.md 5.10).
namespace rabbids {

class GMatManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GMatManager";

    explicit GMatManager(const reflx::View& manager);
    ~GMatManager() override;
    void zd_Init() override;

    // [I] The gamecode reaches it through its managers (DAT_1038D7B4 + 0x70), which aren't
    // mirrored: the one in the world.
    static GMatManager* instance();

    // 0x102A9050: a ray through physics::Interface (world 0, the default query mask, one hit)
    // from start − 0.5·dir along dir × m_Direction_CoefAdd, ignoring `ignore`'s bodies; the first
    // hit's object into *hitObject and its position into *hitPosition (when given), and its
    // surface's sound id (hit vt+0xC) returned; 0 when nothing is hit.
    u32 groundRay(const core::Vec3& start, const core::Vec3& dir, zd_OBJ* ignore, zd_OBJ** hitObject,
                  core::Vec3* hitPosition) const;

    // 0x102A9020: a game material's m_PenetratingCoef (m_ListPenetratingCoefByGMat, +0x30 + id × 8),
    // 100 for an id past the list's 24
    f32 penetratingCoef(u32 gameMaterial) const;

    // 0x102A9000: a game material's m_LookThrough (+0x34 + id × 8), false for an id past the list's 24
    // (the scanner's sight through a hit, 0x101D8B20)
    bool lookThrough(u32 gameMaterial) const {
        return gameMaterial < lookThrough_.size() && lookThrough_[gameMaterial];
    }

    // A damage record (m_Materials' element, 0x10 bytes): what a game material does to an actor
    // standing on, under or against it
    struct Damage {
        i32 id = -1;               // m_Gmat_Id
        f32 humans = 0;            // m_Damages_Humans: the damage to a human (an actor of m_type 0x15)
        f32 freaks = 0;            // m_Damages_Freaks: to any other
        f32 timer = 0.5f;          // m_Timer_Damages: the seconds to the actor's next sample
    };

    // 0x102A8CF0: a ray (the same origin and length as groundRay's, query mask 0x801) through
    // physics::Interface, ignoring `ignore`'s bodies; the first hit's game material id (hit vt+0x10,
    // −1 for none) and its object into *hitObject
    i32 materialRay(const core::Vec3& start, const core::Vec3& dir, zd_OBJ* ignore, zd_OBJ** hitObject) const;

    // 0x102A8EB0: the record of a game material id: the list's (the first of that id), else for any
    // id but −1 the manager's default record (+0x114: the id, no damage, 0.5 s); null for −1
    const Damage* damageRecord(i32 gameMaterial);

    // 0x102A8F30: the list's record of that id only, null without one (the actor's DYN contact)
    const Damage* damageRecordListed(i32 gameMaterial) const;

    // 0x102A8F70: the noise `gameMaterial` makes at `speed` (of `maxSpeed`): its audio stimulus's
    // curve at |speed| / maxSpeed (1 past it), 0 without a record or curve
    f32 audioStimulus(i32 gameMaterial, f32 speed, f32 maxSpeed) const;

private:
    f32 directionCoefAdd_ = 0;  // m_Direction_CoefAdd (+0x100)
    std::array<f32, 0x18> penetratingCoef_{};  // +0x30
    std::array<bool, 0x18> lookThrough_{};      // +0x34
    std::vector<Damage> damages_;               // +0xF4: m_Materials
    Damage defaultDamage_;                      // +0x114
    struct AudioStimulus {
        i32 materialType = 0;                   // m_MatType
        zd_MTH_tt_Curve* distanceBySpeed = nullptr;  // m_DistanceBySpeed
    };

    std::vector<AudioStimulus> audioStimuli_;   // +0x108: m_AudioStimulusData
};

}  // namespace rabbids
