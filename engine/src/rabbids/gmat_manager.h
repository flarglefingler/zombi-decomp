#pragma once

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::GMatManager (Mng_GMat.obj's AI, in the kit world _kit_interne; registration
// 0x102A92A0): the game materials' manager. Only its ground ray is here (0x102A9050), which the
// puppet's footsteps (0x10274760) and the actor's landing (0x100DB340) read the surface's sound id
// with (docs/player.md, Footsteps). Its other fields (m_Materials' damages, the penetration
// coefficients, the audio stimuli) aren't read yet.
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

private:
    f32 directionCoefAdd_ = 0;  // m_Direction_CoefAdd (+0x100)
};

}  // namespace rabbids
