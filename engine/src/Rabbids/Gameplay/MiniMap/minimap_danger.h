#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::MiniMap_Danger (hash 0x452DC1DA, 0x40 bytes, registration 0x101F0CA0 over 0x615C5E7A,
// factory 0x101F0C70, vtable 0x1033C478): a danger's circle on the minimap (the gas tanks' prefabs,
// PFB_GPE_GazTank). Applied, it's on the players list's dangers (rabbids::PlayerManager's minimap
// lists), which the minimap draws (0x101E8BB0). docs/gameplay/minimap.md 2.
namespace rabbids {

class MiniMap_Danger final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_Danger";
    static constexpr u32 kHash = 0x452DC1DA;

    explicit MiniMap_Danger(const reflx::View& values);

    // 0x101F0930: (with the players list) out of its dangers (0x101F0AD0)
    ~MiniMap_Danger() override;

    // 0x101F0CA0's methods (vt+0x28): ApplyOn_CB (0x101F0900 -> 0x101F09C0) and ApplyOff_CB
    // (0x101F08D0 -> 0x101F0990)
    static void methodsRegister();

    // vt+0x10 (0x101F0C60): the icon's state 3 (+0x3C), not gone (+0x38)
    void reset() override;

    // vt+0x18 (0x101F0BA0): ApplyOn_CB and ApplyOff_CB hooked on its AI modifier's apply events
    // (0x14FFFF, 0x15FFFF; 0x1000B280); (with the players list) on its dangers (0x101F09F0); with
    // m_RadiusComputationType 0, its zone's (OBJ_MDFGet(object, 0x13)) radius when it's a sphere
    // (ZDE_TypeGet 0: ZDE_SizeGet) as m_CircleRadius
    void start() override;

    // 0x101F09C0 (ApplyOn_CB): unless gone, on the players list's dangers
    void applyOn();

    // 0x101F0990 (ApplyOff_CB): off them
    void applyOff();

    // 0x101F0EA0 (a destructible's alert): the icon's state, 7 alerted, else 3
    void alertSet(bool on) { iconState_ = on ? 7 : 3; }

    // 0x101F0EC0 (a destructible's destruction): gone (+0x38): its ApplyOn_CB no longer lists it
    void goneSet() { gone_ = true; }

    // 0x101F0ED0 (a destructible's, with its explosion's curve, +0xE8): m_RadiusComputationType 2,
    // m_CircleRadius the curve's last x (MTH_FloatCurveMaxXGet); false without the curve
    bool radiusFromCurve(MathCurve* curve);

    i32 radiusType() const { return m_RadiusComputationType; }   // m_RadiusComputationType (+0x30)
    f32 radius() const { return m_CircleRadius; }           // m_CircleRadius (+0x34)
    bool gone() const { return gone_; }              // +0x38
    i32 iconState() const { return iconState_; }     // +0x3C

private:
    i32 m_RadiusComputationType = 0;   // +0x30 m_RadiusComputationType
    f32 m_CircleRadius = 0;       // +0x34 m_CircleRadius
    bool gone_ = false;    // +0x38
    i32 iconState_ = 3;    // +0x3C
};

}  // namespace rabbids
