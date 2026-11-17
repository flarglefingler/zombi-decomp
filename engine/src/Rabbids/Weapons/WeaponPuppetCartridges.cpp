// rabbids::Weapon_Puppet's shells: the double-barrelled shotgun's (weapon type 0xF) four copies of
// W02_Cartridge_DBS.obj, each on a bone of its skeleton by a table link, which its special reload
// shows and hides (Rabbids/Weapons/Weapon_Entity/weapon_entity_special_reload.cpp), and the empty shells it
// throws out. docs/gameplay/firearms.md 6.7.
// Was: weapon_puppet_cartridges.cpp (split off from Weapon_Puppet.cpp: this file is built with -ffp-contract=off).
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids {

namespace {
// The template (the DLL's global reference 0x10363E6C, loaded by its key through the engine
// interface's vt+0x18 when it isn't: [I] the engine's model object by its key here, docs/
// deviations.md T9)
constexpr u32 kCartridge = 0x5AD069FC;  // W02_Cartridge_DBS.obj

// The shells' bones (W02_DBS.skn) and the turn about the bone's Z its link's offset takes out:
// +0x36C B_W02_DBS_CartridgeLeft, +0x370 _CartridgeLeFfx, +0x378 _CartridgeRight, +0x37C
// _CartridgeRightfx
constexpr u32 kBone[4] = {0x78A9653F, 0x7A7BA4E8, 0x41C77FC1, 0x3EFBECB5};
constexpr f32 kHalfPi = 1.57079637f;  // 0x3FC90FDB
constexpr f32 kPi = 3.14159274f;      // 0x40490FDB
constexpr f32 kTurn[4] = {kHalfPi, kPi, kHalfPi, kPi};

// The four shells, the indexes of cartridge_ and of the tables above
enum { kLeft, kLeftFired, kRight, kRightFired };

// The modes of Weapon_Puppet::cartridges (0x1005DA00)
constexpr i32 kModeOneBarrelReload = 0;    // one barrel's reload begins
constexpr i32 kModeBothBarrelsReload = 1;  // both barrels' reload begins
constexpr i32 kModeMake = 2;               // the shells made where they're missing
constexpr i32 kModeDestroy = 3;            // the shells destroyed
}  // namespace

OBJ* Weapon_Puppet::cartridge(int index) const {
    // A reference that holds an object (its +8 > 0, its +4)
    return cartridge_[index] ? g_AIFunctionTable->SCR_ObjRefResolve(cartridge_[index]) : nullptr;
}

bool Weapon_Puppet::cartridgesMade() const {
    // 0x1005D9A0: +0x36C, +0x378, +0x370, +0x37C
    return cartridge(kLeft) && cartridge(kRight) && cartridge(kLeftFired) && cartridge(kRightFired);
}

void Weapon_Puppet::cartridgesShow(bool right, bool left) {
    // 0x1005D370
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (OBJ* shell = cartridge(kRight); right && shell) ai.OBJ_ControlRenderSet(shell, 1);
    if (OBJ* shell = cartridge(kLeft); left && shell) ai.OBJ_ControlRenderSet(shell, 1);
}

void Weapon_Puppet::cartridgesRender(bool render) {
    // 0x1005E5E0: +0x36C, +0x378, +0x370, +0x37C (vt+0x74)
    for (int shellIndex : {kLeft, kRight, kLeftFired, kRightFired}) {
        if (OBJ* shell = cartridge(shellIndex)) shell->controlRenderSet(render);
    }
}

void Weapon_Puppet::cartridgesEject(bool both) {
    // 0x1005D4C0: each a copy of the template at the fired shell's bone (OBJ_DuplicatePosSet at its
    // world translation), its sight the bone's (SKL_GlobalSightGet) with its own banking (vt+0x30
    // with vt+0x34), the puppet's object its father (OBJ_HieSetFather), rendered and applied; the
    // reference to it then dropped (the copy left to its own end)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto eject = [&](u32 key, u32 bone) {
        OBJ* ejectTemplate = key ? g_ai_EngineInterface->objectGet(key) : nullptr;
        if (!ejectTemplate) return false;

        Gear::Vec3 pos, sight;
        ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(bone)), &pos);
        ai.SKL_GlobalSightGet(skeleton_, i64(i32(bone)), &sight);
        if (OBJ* shell = ai.OBJ_DuplicatePosSet(ejectTemplate, &pos)) {
            const Gear::Vec3 banking = shell->bankingGet();
            shell->sightBankingSet(&sight, &banking);
            ai.OBJ_HieSetFather(shell, object);
            ai.OBJ_ControlRenderSet(shell, 1);
            ai.OBJ_ControlApplySet(shell, 1);
        }

        return true;
    };

    if (eject(ejectRight_, kBone[kRightFired])) rightShown_ = true;
    if (both && ejectLeft_ && g_ai_EngineInterface->objectGet(ejectLeft_)) {
        leftShown_ = true;
        eject(ejectLeft_, kBone[kLeftFired]);
    }
}

void Weapon_Puppet::cartridges(i32 mode) {
    // 0x1005DA00
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* cartridgeTemplate = g_ai_EngineInterface->objectGet(kCartridge);
    auto render = [&](int shellIndex, bool on) {
        if (OBJ* shell = cartridge(shellIndex)) ai.OBJ_ControlRenderSet(shell, on ? 1 : 0);
    };

    switch (mode) {
        case kModeOneBarrelReload:
            // One barrel's reload begins: the left shell hidden, the right one as +0x380, the left
            // fired one shown, the right fired one hidden
            render(kLeft, false);
            render(kRight, rightShown_);
            render(kLeftFired, true);
            render(kRightFired, false);
            leftShown_ = true;
            rightShown_ = false;

            return;
        case kModeBothBarrelsReload:
            // Both barrels': the left and the right shells as +0x374 / +0x380, the fired ones hidden
            render(kLeft, leftShown_);
            render(kRight, rightShown_);
            render(kLeftFired, false);
            render(kRightFired, false);
            leftShown_ = false;
            rightShown_ = false;

            return;
        case kModeMake: {
            // Each shell missing: a copy of the template at its bone's world translation, its sight
            // the bone's (SKL_GlobalSightGet) with its own banking (vt+0x30 with vt+0x34), rendered
            // for the fired ones only (with +0x374 / +0x380 set), and, the first time, linked to its
            // bone in the table (TBL_LinkCreate) with the offset that keeps it where it is from the
            // bone's world matrix turned about its Z (0x1000C8C0 the identity, its vt+0x3C, 0x10024BE0,
            // 0x1005F560, 0x10012790; TBL_LinkOffsetSet). The left and the left fired one are turned
            // before their render, the right ones after
            rightShown_ = false;
            leftShown_ = true;
            for (int shellIndex : {kLeft, kLeftFired, kRight, kRightFired}) {
                if (cartridge(shellIndex)) continue;

                const i64 bone = i64(i32(kBone[shellIndex]));
                Gear::Vec3 pos, sight;
                ai.SKL_GlobalTranslationGet(skeleton_, bone, &pos);
                ai.SKL_GlobalSightGet(skeleton_, bone, &sight);
                OBJ* shell = ai.OBJ_DuplicatePosSet(cartridgeTemplate, &pos);  // (0x1000B810: the reference)
                cartridge_[shellIndex] = shell ? ai.OBJ_ObjRefGet(shell) : nullptr;
                const bool fired = shellIndex == kLeftFired || shellIndex == kRightFired;
                auto turn = [&] {
                    if (!shell) return;

                    const Gear::Vec3 banking = shell->bankingGet();
                    shell->sightBankingSet(&sight, &banking);
                };

                if (shellIndex == kLeft || shellIndex == kLeftFired) turn();
                if (shell) ai.OBJ_ControlRenderSet(shell, fired ? 1 : 0);
                if (shellIndex == kRight || shellIndex == kRightFired) turn();
                if (shellIndex == kLeftFired) leftShown_ = true;
                if (shellIndex == kRightFired) rightShown_ = true;
                if (cartridgeLink_[shellIndex] != -1 || !shell) continue;

                cartridgeLink_[shellIndex] = ai.TBL_LinkCreate(table_, bone, shell);  // (0x1001E210: the object)
                Gear::Mat4 shellMatrix, boneMatrix;
                shell->matrixGetM44(&shellMatrix);
                ai.SKL_GlobalGet(skeleton_, bone, &boneMatrix);
                rotateLocalZ(boneMatrix, kTurn[shellIndex]);
                const Gear::Mat4 offset = mulRows(shellMatrix, inverseRows(boneMatrix));
                ai.TBL_LinkOffsetSet(table_, cartridgeLink_[shellIndex], &offset);
            }

            return;
        }
        case kModeDestroy:
            // Each link undone (TBL_LinkDestroy), its shell destroyed (OBJ_DestroyRequest) and its
            // reference dropped; +0x374 cleared after the left one, +0x380 after the right one
            for (int shellIndex : {kLeft, kLeftFired, kRight, kRightFired}) {
                if (cartridgeLink_[shellIndex] != -1) ai.TBL_LinkDestroy(table_, cartridgeLink_[shellIndex]);
                cartridgeLink_[shellIndex] = -1;
                if (OBJ* shell = cartridge(shellIndex)) ai.OBJ_DestroyRequest(shell);
                cartridge_[shellIndex] = nullptr;
                if (shellIndex == kLeft) leftShown_ = false;
                if (shellIndex == kRight) rightShown_ = false;
            }

            return;
        default:
            return;
    }
}

}  // namespace Rabbids
