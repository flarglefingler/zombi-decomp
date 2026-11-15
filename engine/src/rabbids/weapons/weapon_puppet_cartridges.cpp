// rabbids::Weapon_Puppet's shells: the double-barrelled shotgun's (weapon type 0xF) four copies of
// W02_Cartridge_DBS.obj, each on a bone of its skeleton by a table link, which its special reload
// shows and hides (rabbids/weapons/weapon_entity_special_reload.cpp), and the empty shells it
// throws out. docs/gameplay/firearms.md 6.7.
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/weapons/weapon_puppet.h"

namespace rabbids {

namespace {
// The template (the DLL's global reference 0x10363E6C, loaded by its key through the engine
// interface's vt+0x18 when it isn't: [I] the engine's model object by its key here, docs/
// deviations.md T9)
constexpr u32 kCartridge = 0x5AD069FC;  // W02_Cartridge_DBS.obj

// The shells' bones (W02_DBS.skn) and the turn about the bone's Z its link's offset takes out:
// +0x36C B_W02_DBS_CartridgeLeft, +0x370 _CartridgeLeFfx, +0x378 _CartridgeRight, +0x37C
// _CartridgeRightfx
constexpr u32 kBone[4] = {0x78A9653F, 0x7A7BA4E8, 0x41C77FC1, 0x3EFBECB5};
constexpr f32 kHalfPi = 1.57079637f, kPi = 3.14159274f;  // 0x3FC90FDB, 0x40490FDB
constexpr f32 kTurn[4] = {kHalfPi, kPi, kHalfPi, kPi};
enum { kLeft, kLeftFired, kRight, kRightFired };
}  // namespace

zd_OBJ* Weapon_Puppet::zd_Cartridge(int i) const {
    // A reference that holds an object (its +8 > 0, its +4)
    return cartridge_[i] ? g_AIFunctionTable->SCR_ObjRefResolve(cartridge_[i]) : nullptr;
}

bool Weapon_Puppet::cartridgesMade() const {
    // 0x1005D9A0: +0x36C, +0x378, +0x370, +0x37C
    return zd_Cartridge(kLeft) && zd_Cartridge(kRight) && zd_Cartridge(kLeftFired) && zd_Cartridge(kRightFired);
}

void Weapon_Puppet::cartridgesShow(bool right, bool left) {
    // 0x1005D370
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (zd_OBJ* o = zd_Cartridge(kRight); right && o) ai.OBJ_ControlRenderSet(o, 1);
    if (zd_OBJ* o = zd_Cartridge(kLeft); left && o) ai.OBJ_ControlRenderSet(o, 1);
}

void Weapon_Puppet::cartridgesRender(bool render) {
    // 0x1005E5E0: +0x36C, +0x378, +0x370, +0x37C (vt+0x74)
    for (int i : {kLeft, kRight, kLeftFired, kRightFired})
        if (zd_OBJ* o = zd_Cartridge(i)) o->zd_ControlRenderSet(render);
}

void Weapon_Puppet::cartridgesEject(bool both) {
    // 0x1005D4C0: each a copy of the template at the fired shell's bone (OBJ_DuplicatePosSet at its
    // world translation), its sight the bone's (SKL_GlobalSightGet) with its own banking (vt+0x30
    // with vt+0x34), the puppet's object its father (OBJ_HieSetFather), rendered and applied; the
    // reference to it then dropped (the copy left to its own end)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto eject = [&](u32 key, u32 bone) {
        zd_OBJ* tpl = key ? g_ai_EngineInterface->zd_ObjectGet(key) : nullptr;
        if (!tpl) return false;
        core::Vec3 pos, sight;
        ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(bone)), &pos);
        ai.SKL_GlobalSightGet(skeleton_, i64(i32(bone)), &sight);
        if (zd_OBJ* o = ai.OBJ_DuplicatePosSet(tpl, &pos)) {
            const core::Vec3 banking = o->zd_BankingGet();
            o->zd_SightBankingSet(&sight, &banking);
            ai.OBJ_HieSetFather(o, object);
            ai.OBJ_ControlRenderSet(o, 1);
            ai.OBJ_ControlApplySet(o, 1);
        }

        return true;
    };

    if (eject(ejectRight_, kBone[kRightFired])) rightShown_ = true;
    if (both && ejectLeft_ && g_ai_EngineInterface->zd_ObjectGet(ejectLeft_)) {
        leftShown_ = true;
        eject(ejectLeft_, kBone[kLeftFired]);
    }
}

void Weapon_Puppet::cartridges(i32 mode) {
    // 0x1005DA00
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* tpl = g_ai_EngineInterface->zd_ObjectGet(kCartridge);
    auto render = [&](int i, bool on) {
        if (zd_OBJ* o = zd_Cartridge(i)) ai.OBJ_ControlRenderSet(o, on ? 1 : 0);
    };

    switch (mode) {
        case 0:
            // One barrel's reload begins: the left shell hidden, the right one as +0x380, the left
            // fired one shown, the right fired one hidden
            render(kLeft, false);
            render(kRight, rightShown_);
            render(kLeftFired, true);
            render(kRightFired, false);
            leftShown_ = true;
            rightShown_ = false;

            return;
        case 1:
            // Both barrels': the left and the right shells as +0x374 / +0x380, the fired ones hidden
            render(kLeft, leftShown_);
            render(kRight, rightShown_);
            render(kLeftFired, false);
            render(kRightFired, false);
            leftShown_ = false;
            rightShown_ = false;

            return;
        case 2: {
            // Each shell missing: a copy of the template at its bone's world translation, its sight
            // the bone's (SKL_GlobalSightGet) with its own banking (vt+0x30 with vt+0x34), rendered
            // for the fired ones only (with +0x374 / +0x380 set), and, the first time, linked to its
            // bone in the table (TBL_LinkCreate) with the offset that keeps it where it is from the
            // bone's world matrix turned about its Z (0x1000C8C0 the identity, its vt+0x3C, 0x10024BE0,
            // 0x1005F560, 0x10012790; TBL_LinkOffsetSet). The left and the left fired one are turned
            // before their render, the right ones after
            rightShown_ = false;
            leftShown_ = true;
            for (int i : {kLeft, kLeftFired, kRight, kRightFired}) {
                if (zd_Cartridge(i)) continue;
                const i64 bone = i64(i32(kBone[i]));
                core::Vec3 pos, sight;
                ai.SKL_GlobalTranslationGet(skeleton_, bone, &pos);
                ai.SKL_GlobalSightGet(skeleton_, bone, &sight);
                zd_OBJ* o = ai.OBJ_DuplicatePosSet(tpl, &pos);  // (0x1000B810: the reference)
                cartridge_[i] = o ? ai.OBJ_ObjRefGet(o) : nullptr;
                const bool fired = i == kLeftFired || i == kRightFired;
                auto turn = [&] {
                    if (!o) return;
                    const core::Vec3 banking = o->zd_BankingGet();
                    o->zd_SightBankingSet(&sight, &banking);
                };

                if (i == kLeft || i == kLeftFired) turn();
                if (o) ai.OBJ_ControlRenderSet(o, fired ? 1 : 0);
                if (i == kRight || i == kRightFired) turn();
                if (i == kLeftFired) leftShown_ = true;
                if (i == kRightFired) rightShown_ = true;
                if (cartridgeLink_[i] != -1 || !o) continue;
                cartridgeLink_[i] = ai.TBL_LinkCreate(table_, bone, o);  // (0x1001E210: the object)
                core::Mat4 m, b;
                o->zd_MatrixGetM44(&m);
                ai.SKL_GlobalGet(skeleton_, bone, &b);
                rotateLocalZ(b, kTurn[i]);
                const core::Mat4 offset = mulRows(m, inverseRows(b));
                ai.TBL_LinkOffsetSet(table_, cartridgeLink_[i], &offset);
            }

            return;
        }
        case 3:
            // Each link undone (TBL_LinkDestroy), its shell destroyed (OBJ_DestroyRequest) and its
            // reference dropped; +0x374 cleared after the left one, +0x380 after the right one
            for (int i : {kLeft, kLeftFired, kRight, kRightFired}) {
                if (cartridgeLink_[i] != -1) ai.TBL_LinkDestroy(table_, cartridgeLink_[i]);
                cartridgeLink_[i] = -1;
                if (zd_OBJ* o = zd_Cartridge(i)) ai.OBJ_DestroyRequest(o);
                cartridge_[i] = nullptr;
                if (i == kLeft) leftShown_ = false;
                if (i == kRight) rightShown_ = false;
            }

            return;
        default:
            return;
    }
}

}  // namespace rabbids
