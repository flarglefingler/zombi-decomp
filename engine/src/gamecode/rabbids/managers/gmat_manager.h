#pragma once

#include <array>

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::GMatManager (Mng_GMat.obj's AI, in the kit world _kit_interne; registration
// 0x102A92A0): the game materials' manager. Here: its ground ray (0x102A9050), which the
// puppet's footsteps (0x10274760) and the actor's landing (0x100DB340) read the surface's sound id
// with (docs/player.md, Footsteps), and the bullets' penetration coefficients by game material
// (0x102A9020, docs/gameplay/firearms.md 4.2). Its other fields (m_Materials' damages, the
// materials' m_LookThrough, the audio stimuli) aren't read yet.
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
    bool lookThrough(u32 gameMaterial) const { return gameMaterial < lookThrough_.size() && lookThrough_[gameMaterial]; }

private:
    f32 directionCoefAdd_ = 0;  // m_Direction_CoefAdd (+0x100)
    std::array<f32, 0x18> penetratingCoef_{};  // +0x30
    std::array<bool, 0x18> lookThrough_{};      // +0x34
};

}  // namespace rabbids
