#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "K3D/ObjectVolume.h"
#include "K3D/Visibility.h"
#include "Objects/ObjectModifier.h"

// GameObject (header): the game object at run time, a hub header that most of the engine includes.
//   ObjectRef    what an object's reference (OBJRef) points at: the object, or null once it is destroyed
//   GameObject   the object (the exe's, 0x98 bytes): its world matrix and scale, its control and run-time flags, its
//                volume and sectors, its father and children, its modifiers in their order, and the OBJ methods the
//                gamecode calls through the AI table (Abi/Handles.h)
// The change flags (kChange*) tell the modifiers what changed, as the exe's 0x63DB30 hands them on; the control
// and run-time flag bits (kControl*, kFlag*) are the exe's object words +0x14 and +0x18.
// Specified in docs/formats/world.md (Placing objects) and docs/deviations.md (T34, T80, T130).

namespace LyN::World {
class Objects;
}

// A game object at run time (the exe's object, 0x98 bytes, vtable 0xC94070): its world matrix,
// its apply rank and its modifiers. Loaded from an .obj (Objects/Object.h) by the world
// (World/Objects.h), either as a model, which the object pass doesn't run (a template the gamecode
// copies: PC_Actor.obj, the survivor), or into the world. The gamecode reaches it through the
// table's OBJ_* natives (Objects/ObjectNatives.h) and the methods of OBJ (Abi/Handles.h).
namespace LyN::Objects {

// What a OBJRef points at: the object, null once it's destroyed. The world keeps them.
struct ObjectRef {
    class GameObject* object = nullptr;
};

class GameObject final : public OBJ {
public:
    GameObject(LyN::World::Objects& world, u32 key, bool inWorld) : world_(world), key_(key), inWorld_(inWorld) {}
    ~GameObject();
    GameObject(const GameObject&) = delete;
    GameObject& operator=(const GameObject&) = delete;

    // --- OBJ ---
    Gear::Vec3 posGet() const override { return {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)}; }

    // (zd_OBJ_SetPosition's flags 1, 1: the change noted as a matrix change, as matrixSetM44)
    void posSet(const Gear::Vec3* position) override;
    void xAxisBankingSet(const Gear::Vec3* xAxis, const Gear::Vec3* banking) override;
    void sightBankingSet(const Gear::Vec3* sight, const Gear::Vec3* banking) override;
    void bankingSightSet(const Gear::Vec3* banking, const Gear::Vec3* sight) override;

    // vt+0x24 (0x7107E0), vt+0x2C (0x710970), vt+0x34 (0x710780): the transform block's rotation
    // rows (+0x40, +0x50, +0x60 of +0x74), without the scale OBJ_ScaleSet gave. [I] The engine's
    // object keeps one matrix, a loaded object's scale included: its axes stand for the rotation's
    // rows (the same for an unscaled object).
    Gear::Vec3 xAxisGet() const override { return axis(0); }
    Gear::Vec3 sightGet() const override { return axis(1); }
    Gear::Vec3 bankingGet() const override { return axis(2); }
    void matrixGetM44(Gear::Mat4* out) const override { *out = matrix; }

    // 0x710F00 -> 0x62F880: the matrix, and the change noted for the flush (0x62F3F0: pending
    // flag 2), which hands it to the modifiers before the frame renders (wor::Objects::flush).
    void matrixSetM44(const Gear::Mat4* newMatrix) override;
    void hierarchyMatrixSet(const Gear::Mat4& worldMatrix);
    bool controlRenderGet() const override { return (control & kControlRender) != 0; }  // 0x710B90
    void controlRenderSet(bool render) override;
    OBJ* duplicate(bool flag) override;
    void mdfCopy(OBJ* source, i32 type, i32 id, i32 at) override;
    void mdfCopiesRemove() override;
    bool controlAppliedGet() const override { return (control & kControlApplied) != 0; }  // 0x710B60
    void reinit() override;
    u32 saveKeyGet() const override { return key_; }
    u32 debugSerialGet() const override { return serial; }

    u32 key() const { return key_; }  // the .obj it was loaded from (its model's, for a copy)
    bool inWorld() const { return inWorld_; }
    LyN::World::Objects& world() const { return world_; }

    Gear::Mat4 matrix;  // the world matrix (the transform block at +0x74)

    // The block's scale (its flag +0x8C bit 1, the scale matrix in its drawn +0x00 times the
    // rotation rows at +0x40), which OBJ_ScaleSet gives (scaleSet): `matrix`'s axes are the
    // rotation's times this while `scaled`. The rotation setters keep it (rotationSet), the
    // axis getters leave it out.
    Gear::Mat4 scale = Gear::Mat4::identity();
    bool scaled = false;

    // 0x62FA40: the rotation's three axes set, times the scale (the position kept)
    void rotationSet(const Gear::Vec3 (&axes)[3]);

    // 0x6D2AC0: OBJ_ScaleSet's scale
    void scaleSet(Gear::Vec3 factors);

    // The rotation's axis `row` (0 X, 1 the sight, 2 the banking), without the scale
    Gear::Vec3 axis(int row) const;

    // The initial transform's copy (the block's +0x90, kept with control flag 0x80): the matrix it
    // was loaded with (its world matrix for a level object). zd_OBJ_GetInitTransform (0x633B70):
    // the copy with control flag 0x80, else the current matrix. OBJ_PosInitGet / SightInitGet /
    // BankingInitGet (1119 / 1154 / 1061) read it.
    Gear::Mat4 initMatrix;
    const Gear::Mat4& initTransform() const { return (control & kControlInitCopy) ? initMatrix : matrix; }
    static constexpr u32 kControlInitCopy = 0x80;
    u8 applyRank = 0;   // mu8_ApplyPrio (+0x24): the object pass runs the objects in its order
    u8 renderRank = 0;  // mu8_ApplyAlwaysPrio (+0x25): OBJ_RenderRankSet's ([I] the renderer doesn't read it)

    // +0x18 & 0x10000000: a copy OBJ_Duplicate made (0x633320 with its flag 1), OBJ_IsDuplicated
    bool duplicated = false;

    // The volume its modifiers give (+0x64, 0x63DB30 flag 4: volumeUpdate), which places it in the
    // sectors: a level object's, from the scene (K3D/ObjectVolume.h); a run-time object's from its
    // components' (vt+0x4C, obj::Modifier::volume) at each flag 4; none when they give none (or
    // [I] when one's class isn't traced), and the object is placed by its position
    std::optional<LyN::K3D::ObjectVolume> volume;

    // 0x63DB30's flag 4 keeps the first component's volume object itself (+0x64, its count +0xC raised) when it's
    // the only one that gives a volume, so a change to that object (the particle system's preparation, 0x7E9B60)
    // is the object's too, without a flag 4 (the next placement, a matrix change or a flush, then uses it); with
    // two or more it makes a box of its own (0xB6ECF0), which later changes of the components leave as it is.
    // volumeShared_ is that one component (null otherwise).
    void modifierVolumeChanged(const Modifier& changed);

    // [I] A level object the world runs (wor::Objects::loadLevel): its visuals and lights are the
    // scene's draws and lights, which follow it (k3d::ObjectPlacement), not run-time items.
    bool level = false;

    // [I] The level world it was taken in from (k3d::SceneAiObject::worldKey), which an area change's
    // unload drops it with (wor::Objects::worldsDrop; the exe's objects belong to their world's lists)
    u32 worldKey = 0;
    bool unloaded = false;  // destroyed with its world (its scene draws went with the scene)

    // Added by the level's load and waiting for its turn of the init walk (wor::Objects::levelInitStep;
    // the exe's object flag 0x10 until 0x601E90 inits it); not applied until then [I]
    bool initPending = false;

    // Its reset (0x632250 -> model vt+0x10) made by the level's init walk, its init (model vt+0x14, `0x6E9680`, which
    // reads the save's records) not yet: wor::Objects::levelInitFinish ends it. The exe's commit slices its objects'
    // init over frames as well (`0x60D9F0`, 5 ms: per object `0x6E9680`, then `0x63DB30(0x101)`), and the object pass
    // runs between them; whether its test (`0x602FE0`: the pause bits, `+0x18 & 0x4000000` without `0x400000`) keeps
    // an object whose init hasn't come out of that pass isn't traced. Here the asynchronous commit's frames ran it:
    // a door applied before its init updated with its locks as the reset left them, saved that default state over
    // its record in its first update, and read the default back at its init (docs/gpe/doors.md 11.8). Not applied
    // until the load's init ends [I].
    bool initFinishPending = false;

    // [I] The world's order of the objects it took in (wor::Objects::add, from 1), and the one being
    // applied in the object pass when this one came in (0 none: the universe, the worlds' modifiers,
    // the callbacks, a load), which an area change's unload follows to the copies a dropped object
    // made (wor::Objects::worldsDrop; docs/deviations.md T80)
    u32 serial = 0;
    u32 maker = 0;
    u32 customBitsInit = 0;  // +0x1C: mu32_CustomBitsInit, the file's
    u32 customBits = 0;  // +0x20: the custom bits (OBJ_CustomBitsGet), +0x1C's at each init and reinit (0x632250)
    u16 listFlagInit = 0;  // .obj +0x50: the initial membership in the world's object lists
    u8 dynamicState = 0;  // mu8_DynamicState (+0x4D): its visuals take SH from 3 on (0x63F550, flag 8)

    // Where it's placed among the sectors (0x63E1E0, from the file's mu8_SectoMask and exception
    // table): its lights are items of these sectors (K3D/Visibility.h).
    u8 sectoMask = 0;
    std::vector<u16> sectoExceptions;
    LyN::K3D::SectorList sectors;

    // The render state. Run-time control flags (+0x14): 0x20 asked to render (the file's control
    // flag 0x10 at load, 0x6322AC; vt+0x74), 0x40 renders (0x632D10: asked, and its fathers render;
    // the objects here have none). Run-time flags (+0x18), set by 0x63DB30: 0x1000 its lights
    // show, 0x800 its visuals.
    static constexpr u32 kControlRender = 0x20;
    static constexpr u32 kControlRendered = 0x40;

    // 0x8 asked to apply (the file's 0x4 at load; OBJ_ControlApplySet), 0x400 applies (what the
    // object pass and a table's apply test, 0x63D530)
    static constexpr u32 kControlApply = 0x8;
    static constexpr u32 kControlApplied = 0x400;

    // 0x1000000: destroyed by OBJ_DestroyRequest (0x6CDCF0), whose deletion runs its modifiers'
    // callbacks of 0xEFFFF too (0x6311A0)
    static constexpr u32 kControlDestroyRequested = 0x1000000;

    // [I, T130] Host marker: switched off by OBJ_DestroyRequest without being destroyed (not a
    // copy), so the world's reinit gives it its file's apply and render again (0x632250)
    bool destroyRequestedOff = false;

    static constexpr u32 kFlagLights = 0x1000;
    static constexpr u32 kFlagVisuals = 0x800;

    // +0x18 & 0x200: a table's shape object (0x6A0760 sets 0x300): it isn't placed in the world's
    // lists or the sectors, and it renders, and shows its lights and visuals, only while its table's
    // owner does (0x632D10, 0x63DB30)
    static constexpr u32 kFlagTableShape = 0x200;
    u32 control = 0;
    u32 flags = 0;

    // OBJ_ControlApplySet (0x6CD450): control bit 0x8 set or cleared, then 0x632BA0 when it
    // changed. [I] 0x632BA0 isn't traced: 0x400 follows 0x8 (these objects have no fathers).
    void controlApplySet(bool apply) override;  // vt+0x6C (0x710E20)

    // OBJ_ControlSet (0x6CD790): control |= set, &= ~clear; then the applied bit (0x632BA0: 0x400
    // follows 0x8) and the rendered bit (0x632D10: 0x40 follows 0x20), each handing the change on as
    // controlApplySet / controlRenderSet do. (Bit 0x10000's 0x627F00 and bit 0x1000's
    // 0x63DB30(0x101) aren't mirrored: nothing sets them here.)
    void controlSet(u32 set, u32 clear);
    void appliedUpdate();  // 0x632BA0: requested activity filtered through containing groups

    // OBJ_MdfMergeById (0x631C70): a copy of `from`'s modifier of that class and ID (0x633930) put
    // among this object's by class order (0x631E40: before the first component whose class sort
    // key, the class descriptor's +0x18, is greater). [I] The sort keys aren't traced: appended.
    void mdfMerge(OBJ* source, i32 type, i32 id);

    // OBJ_ObjRefGet (0x6541B0): the object's reference (+0x5C, made once by 0x606980), which the
    // world keeps after the object is destroyed (wor::Objects::destroy nulls it)
    OBJRef* ref();

    // The reference's object, null once it's destroyed (SCR_ObjRefResolve, 0x606D50)
    static GameObject* resolve(OBJRef* ref);

    // A table's shape object (Tables/TableModifier.h, 0x6A0760 sets +0x18 | 0x300): its table applies it
    // (0x69E710), not the object pass. [I] What 0x300 does in the exe isn't traced.
    bool appliedByOwner = false;

    // ... and isn't placed in the sectors (+0x18 & 0x200, 0x63E1E0): it keeps those its copy took
    // from its owner (0x63D960). (An object TBL_LinkCreate linked isn't one: it's placed by itself,
    // Tables/TableModifier.h.)
    bool ownerSectors = false;

    // Linked by a table (+0x18 & 0x100 and +0x58: a table's shape object, 0x6A0760, or an object
    // TBL_LinkCreate linked, 0x6A0580): +0x58 holds {the table's owner, the table's skeleton
    // (+0x3C), the table}; TBL_LinkDestroy (0x6A09F0) frees it and clears the bit, and a copy
    // (OBJ_Duplicate, 0x633320) starts without it. A skinned visual of such an object takes its
    // volume in its bone's space (K3D/Visual/VisualModifier.h, 0x63EDD0), which reads the owner.
    struct TableLink {
        GameObject* owner = nullptr;  // +0x58[0]
        Modifier* skeleton = nullptr;  // +0x58[1]: the table's skeleton modifier (its +0x3C)
        Modifier* table = nullptr;  // +0x58[2]: the table, whose link the object's deletion undoes
    };

    std::optional<TableLink> tableLink;

    // Destroyed (0x632A60: +0x18 | 2), waiting for the world to drop it (wor::Objects::destroy).
    bool destroyed = false;

    // +0x90: the visits of the world's deletion queue (0x6014C0) it waits out before it is deleted: 1 for a destroy
    // (0x632A60's argument, at least 1), each visit takes one off and the visit that finds 0 deletes it
    u16 destroyCountdown = 0;

    // Its father in a hierarchy (+0xC's +8, set by 0x62F1D0: OBJ_HieSetFather) and its matrix in the
    // father's space, which it follows. [I] The exe brings a child's transform block up to date
    // from its father's when it's read (flag 0x8000000, 0x62F340; 0x62EC80 when set); here the
    // world puts the child at local × father before the child applies (wor::Objects::pass), and a
    // father's matrix set places its children at once (matrixSetM44), the local the child's
    // matrix in the father's when it was set
    Modifier* group = nullptr;  // +0x60: containing GRP modifier (0x7E0B40), not the transform father
    GameObject* father = nullptr;
    u32 hierarchyFlags = 0;  // the hierarchy's +0xC
    Gear::Mat4 hierarchyLocal;

    // Its children (+0x10's list, which 0x62F250 walks), in the order they were given it
    std::vector<GameObject*> children;

    // 0x62F1D0: out of its father's children, into the new one's (null: none)
    void fatherSet(GameObject* newFather);

    // Out of its hierarchy before it's deleted: out of its father's children, its children
    // without a father
    void hierarchyLeave();

    // 0x63DB30: with change flag 1, its lights and visuals bits from the render state; then every
    // modifier gets the flags (vt+0x40).
    void stateChange(u32 changes);

    // 0x63DB30's flag 4: `volume` from the components' (vt+0x4C)
    void volumeUpdate();

    // 0x632B40 (OBJ_SetViewportVisibility): each modifier's vt+0x5C with the viewport bits' value
    // and the mask of those it replaces
    void viewportVisibilitySet(u32 value, u32 mask);

    // 0x632D10: the rendered bit (control 0x40) from the asked one (0x20) and, for a table's shape
    // object (kFlagTableShape), up its owners while they're shape objects: each owner rendered
    // (0x40) and, when it's linked itself, its link's skeleton modifier rendered (+0x58[1]'s +0xC &
    // 8). A change runs 0x630B40: 0x63DB30(1), then each rendered modifier's vt+0xA0 (the visuals
    // register again, a table hands the change on to its shape objects). [I] The hierarchy
    // fathers' part (+0x60: the father rendered) and 0x630B40's list cleanup when hidden
    // (0x606DA0(3)) aren't mirrored.
    void renderedUpdate();

    // Change flags waiting for the flush (+0x6C, 0x62F3F0 / 0x610AE0); the world queues the object.
    u32 pendingChanges = 0;

    // Every change flag but 0x80, which an object's initialisation queues for the flush (0x632250:
    // +0x6C | 0xFFFFFF7F, the object queued with 0x60CEB0 when nothing was pending), so its
    // modifiers get them all before the frame renders (0x610AE0).
    static constexpr u32 kInitChanges = 0xFFFFFF7Fu;

    // The change flags: the bits of `pendingChanges` and of stateChange's argument (0x63DB30, 0x62F3F0), which each
    // modifier's vt+0x40 gets (Modifier::stateChange). The ones the code names:
    static constexpr u32 kChangeRenderState = 0x1;  // the render state: its lights and visuals bits (0x63DB30 flag 1)
    static constexpr u32 kChangeMatrix = 0x2;  // its matrix (0x62F3F0(0): pending flag 2)
    static constexpr u32 kChangeVolume = 0x4;  // its volume, from the components' (0x63DB30 flag 4)
    static constexpr u32 kChangeScale = 0x10;  // its scale (0x62F3F0(1) sets 0x12: matrix and scale)
    static constexpr u32 kChangeStateRefresh = 0x100;  // the explicit state refresh a group hands on (0x756F00)
    static constexpr u32 kChangeNotInWorld = 0x200;  // lets an object that isn't in the world take the change

    const std::vector<std::unique_ptr<Modifier>>& modifiers() const { return modifiers_; }

    // The index-th modifier of that class in the list, null if none (OBJ_MDFGet, 0x633A10).
    Modifier* modifier(u32 type, size_t index) const;

    // The modifier of that class with that ID, null if none (0x633930).
    Modifier* modifierById(u32 type, i32 id) const;

    // How many modifiers of that class it has.
    size_t modifierCount(u32 type) const;

    // Adds a modifier at the end (loading) or at `at` (clamped to the list's end).
    void modifierAdd(std::unique_ptr<Modifier> newModifier) {
        modifierInsert(modifiers_.size(), std::move(newModifier));
    }

    void modifierInsert(size_t at, std::unique_ptr<Modifier> newModifier);

    // The object's apply in the object pass (0x63D530): each modifier in list order, then its
    // after-apply callbacks (0x2FFFF, 0x63E7F0).
    void apply(f32 dt);

    // An object copied from this one into the world (OBJ_Duplicate): the matrix, the rank and a
    // copy of each modifier; its AI instances are created and initialised, and its initialisation's
    // change flags queued for the flush (OBJ_Duplicate's 0x632560 -> 0x632250, kInitChanges).
    // `transform`: the copy's block instead of this one's (OBJ_DuplicatePosSet's).
    GameObject* duplicate(const Gear::Mat4* transform = nullptr);

    static GameObject* from(OBJ* handle) { return static_cast<GameObject*>(handle); }

private:
    LyN::World::Objects& world_;
    ObjectRef* ref_ = nullptr;  // +0x5C
    u32 key_ = 0;
    bool inWorld_ = false;
    std::vector<std::unique_ptr<Modifier>> modifiers_;
    const Modifier* volumeShared_ = nullptr;  // see modifierVolumeChanged
};

}  // namespace LyN::Objects
