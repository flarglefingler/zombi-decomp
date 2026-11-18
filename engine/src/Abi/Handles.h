#pragma once

#include "Gear/Math/Math.h"

// Handles: the engine's things as the gamecode holds them. The original passes plain pointers to the
// engine's structures; the type names are the JD4 ELF's (OBJ, MDF, OBJRef, MAT; MathCurve is its
// MTH_tt_Curve): borrowed for structure only, as docs/names.csv records (source lyn-jd4).
// This header holds the opaque handles (MDF, OBJRef, MathCurve, MAT, SnkBank, SLibSound), the small
// MaterialRef value, and OBJ, the game object's vtable as the DLL calls it (exe 0xC94070).
// Specified by docs/conventions.md (the engine / gamecode boundary) and docs/engine.md.

// A modifier: one of an object's components (the SKL, DYN, AI, action kit...). Opaque: the
// gamecode gets one from OBJ_MDFGet and passes it back to the table's natives (DYN_* take the DYN
// modifier, SKL_* the skeleton's).
struct MDF;

// A reference to an object (OBJ_ObjRefGet, the object's +0x5C): it outlives the object and
// resolves to null once the object is destroyed (SCR_ObjRefResolve). Opaque.
struct OBJRef;

// A curve (.crv; k3d::Curve in the engine), which MTH_FloatCurve evaluates.
struct MathCurve;

// A material list (.mat: a visual's materials by entry), as VIS_MaterialGet gives it and MAT_SubCountGet
// takes it. Opaque. (A material animation instance, MATANIM_CreateInstanceAnim's, is an i64: the
// original's pointer as the AI's integer.)
struct MAT;

// ai::MaterialRef (0x102C7070): the material key and its companion word as copied by the
// outfits' enum manager. The shipped m_Mta values set only the key.
struct MaterialRef {
    u32 key = 0;
    u32 flags = 0;
};

// A texture projector's description (0x88 bytes; Abi/TextureProjector.h), which MATANIM_AddProjDesc
// takes as well as the projector manager.
struct TextureProjectorDesc;

// A sound kit's bank (.snk), as snk::Interface gives it (Abi/SoundInterfaces.h), and one of its items
// (a sound set, multi-player... as SLib holds it), as slib::ai gives it (Abi/SoundInterfaces.h). SLib's
// instances are handles (i32, 0 none: an index in the low 9 bits and a check, 0x5C4A50).
struct SnkBank;
struct SLibSound;

// A game object. The DLL calls a few of its methods through the object's vtable (exe 0xC94070)
// rather than through the table; these are those, with the original's slots.
class OBJ {
public:
    // vt+0x18 (0x710920): the position (the original returns a pointer to the transform's
    // translation, +0x80 of the block at +0x74).
    virtual Gear::Vec3 posGet() const = 0;

    // vt+0x1C (0x710F40 -> zd_OBJ_SetPosition(position, 1, 1)): the object moved there.
    virtual void posSet(const Gear::Vec3* position) = 0;

    // vt+0x24 (0x7107E0), vt+0x2C (0x710970), vt+0x34 (0x710780): the object's X axis, its sight (Y)
    // and its banking (Z), the rows of the transform block's rotation (+0x40, +0x50, +0x60 of the
    // block at +0x74; the original returns pointers to them, after bringing the block up to date
    // when its flag 0x8000000 is set, 0x62F340).
    virtual Gear::Vec3 xAxisGet() const = 0;

    // vt+0x28 (0x710EC0): the object's axes from an X axis and a banking (0xB62F00: X and Z
    // normalised, Y = Z × X normalised (Z.y + 1 first when that's zero), Z = X × Y), set with
    // 0x62FA40(1, 1); the position stays.
    virtual void xAxisBankingSet(const Gear::Vec3* xAxis, const Gear::Vec3* banking) = 0;
    virtual Gear::Vec3 sightGet() const = 0;
    virtual Gear::Vec3 bankingGet() const = 0;

    // vt+0x30 (0x710F90): the object's axes from a sight and a banking (0xB63050: Y the sight and
    // Z the banking normalised, X = Y × Z normalised (Z.y + 1 first when that's zero), Z = X × Y),
    // set with 0x62FA40(1, 1); the position stays.
    virtual void sightBankingSet(const Gear::Vec3* sight, const Gear::Vec3* banking) = 0;

    // vt+0x38 (0x710E80): the same keeping the banking (0xB63390: Z the banking and Y the sight
    // normalised, X = Y × Z normalised (Y.x + 1 first when that's zero), Y = Z × X)
    virtual void bankingSightSet(const Gear::Vec3* banking, const Gear::Vec3* sight) = 0;

    // vt+0x3C (0x710820) and vt+0x40 (0x710F00): the world matrix, as OBJ_MatrixGetM44 /
    // OBJ_MatrixSetM44 (1107 / 1108) read and write it. Columns: X right, Y the sight, Z up;
    // the translation is the position.
    virtual void matrixGetM44(Gear::Mat4* out) const = 0;
    virtual void matrixSetM44(const Gear::Mat4* m) = 0;

    // vt+0x6C (0x710E20): the object applies or not, its run-time control bit 8 (0x632BA0 on a
    // change), as OBJ_ControlApplySet (1066) sets it
    virtual void controlApplySet(bool apply) = 0;

    // vt+0x70 (0x710B90): whether the object is asked to render, its run-time control bit 0x20
    virtual bool controlRenderGet() const = 0;

    // vt+0x74 (0x710F60 -> 0x63E620): whether the object renders, its run-time control bit 0x20,
    // as OBJ_ControlRenderSet (1069) sets it. Its lights show only while it renders.
    virtual void controlRenderSet(bool render) = 0;

    // vt+0x80 (0x710A20): a copy of the object in the world, with its modifiers (the puppet's
    // creation, 0x102BC930, passes 0; what the flag changes isn't traced).
    virtual OBJ* duplicate(bool flag) = 0;

    // vt+0xA0 (0x710C30 -> 0x631CF0): inserts a copy of `from`'s modifier of that class and ID
    // (its header's mu16_ID, found by 0x633930) into this object's list at position `at`.
    virtual void mdfCopy(OBJ* from, i32 type, i32 id, i32 at) = 0;

    // vt+0xB0 (0x710CD0: 0x6306C0 lists the object for its initialisation, 0x632560 runs it,
    // 0x632250): after modifiers were added; the object back in sector 0, its change flags queued,
    // its modifiers initialised (the new AI modifiers' instances, ai::Model::init).
    // obj::GameObject::reinit says what of 0x632250 is mirrored.
    virtual void reinit() = 0;

    // vt+0x60: the stable owner key used by rabbids_save::AIModelRef (0x101B7600).
    virtual u32 saveKeyGet() const = 0;

    // vt+0x68 (0x710B60): whether the object applies, its run-time control bit 0x400 (control 8
    // with its fathers', 0x632BA0)
    virtual bool controlAppliedGet() const = 0;

    // vt+0xAC (0x710CB0 -> 0x631100): every modifier vt+0xA0 inserted (its header flag 0x10,
    // which 0x631CF0 sets) removed and deleted
    virtual void mdfCopiesRemove() = 0;

    // Tool-only identity: the host assigns a new serial when an object enters wor::Objects.
    virtual u32 debugSerialGet() const = 0;

protected:
    ~OBJ() = default;
};
