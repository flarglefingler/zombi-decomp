#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::CCTV_Office (hash 0xC2C09DCB, size 0x2A8, registration 0x10183570, constructor 0x10183530,
// vtable 0x10334A68; base rabbids::AIBasic): the Safe House's CCTV desk (LD_IA_CCTV.obj in
// SafeHouse_Common, its one object), an interactive callback (m_UseCCTVCallback, +0x30: a
// rabbids::InteractiveCallback, the third-person view and camera mode 4 at LD_IA_CCTV_CAM_LD_Position)
// through which the player watches the CCTV hubs on the GamePad's CCTV application (27). The scripts
// switch it on and off (Exec_CCTV_Apply). [I] The callback (init 0x101834A0 with its begin, use and
// end hooks 0x10183410, 0x10183430, 0x10183470; update 0x10183320 with the CCTV application's +0x155)
// isn't mirrored: no prompt, no use (docs/deviations.md T88). docs/gameplay/flow/scripts.md 2.
namespace rabbids {

class CCTV_Office final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CCTV_Office";

    explicit CCTV_Office(const reflx::View& values);
    // 0x10183570's methods (vt+0x28): Exec_CCTV_Apply (0x10183250 -> 0x10183370). (Its
    // BeforeDestroy_InteractiveTemplate_CB, 0x1017E870, an engine callback: not registered)
    static void methodsRegister();
};

}  // namespace rabbids
