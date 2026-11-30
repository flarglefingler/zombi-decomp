#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "Abi/AiEngineInterface.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "K3D/ObjectVolume.h"
#include "Resource/ResourceContainer.h"

// ObjectModifier (header): the base class of every component of a game object, and the header a modifier file starts
// with.
//   Modifier        one component of an object (MDF) at run time: its class, its file, its apply and render flags, the
//                   virtual slots the object's passes call (vt+0x1C ... vt+0xCC), and the callbacks the AI hooks on it
//   modifierOf      the modifier behind an MDF handle when it has the wanted class
//   ModifierHeader  what a modifier file's data starts with (class, ID, flags), read by readModifierHeader (0x6ECC80)
// The classes that do something have their own header (the skeleton, the DYN, the AI, the action kit, ...); this one
// is included by all of them.
// Was: modifier.h (Modifier, modifierOf) and modifier_header.h (ModifierHeader, readModifierHeader).

namespace LyN::Objects {

class GameObject;

}  // namespace LyN::Objects

namespace LyN::Skeleton {
class Modifier;
}

// A modifier (MDF): one of a game object's components at run time, in the order of the
// object's list. The object pass applies them in that order (0x63D530) and runs each one's
// after-apply callbacks right after it (0x63E7F0). The component classes are the .obj's
// reference roles (Objects/Object.h); the ones the engine implements have their own modifier (the
// skeleton, Skeleton/SkeletonModifier.h; the DYN, Dynamics/DynamicsModifier.h; the AI, AiNative/AiNativeModifier.h; the action kit,
// Actions/ActionModifier.h). The others are kept in the list with their class, so that indices and
// OBJ_MDFGet's counts are the original's, but do nothing.
namespace LyN::Objects {

class Modifier {
public:
    Modifier(u32 type, u32 fileKey, u32 objectKey) : type_(type), fileKey_(fileKey), objectKey_(objectKey) {}

    // A copy has the component's data, not the original's owner or callbacks.
    Modifier(const Modifier& original)
        : type_(original.type_), fileKey_(original.fileKey_), objectKey_(original.objectKey_), id_(original.id_) {}
    Modifier& operator=(const Modifier&) = delete;
    virtual ~Modifier() = default;

    u32 type() const { return type_; }            // the component class (6 SKL, 15 action kit, 21 DYN, 69 AI...)
    u32 fileKey() const { return fileKey_; }      // the component's file (.skl, .dyn, .ai...)
    u32 objectKey() const { return objectKey_; }  // the .obj that lists it (the model's, for a copy)

    // The ID in the file's modifier header (mu16_ID, Objects/ObjectModifier.h); -1 when the file
    // has no readable header.
    i32 id() const { return id_; }
    void setId(i32 id) { id_ = id; }
    GameObject* owner() const { return owner_; }

    // [I] A number no other modifier made in this process has, and no later one will (a copy has its
    // own). The host keys what it keeps per modifier by it rather than by its address, which a modifier
    // made after another was freed can take over, so that what a frame decides doesn't ride on the
    // allocator (docs/engine.md, Headless determinism; deviations.md T311).
    u64 identity() const { return identity_; }

    // [I] The kinds the world's lists (World/ObjectLists.h) file this modifier under, worked out from its class once,
    // the first time a list is built: 0 until then (a copy starts at 0 too: its class decides)
    u32 kinds() const { return kinds_; }
    void kindsSet(u32 kinds) const { kinds_ = kinds; }

    // The apply in the object pass, with the frame's dt.
    virtual void apply(f32 dt) {}

    // The modifier's apply flag (+0xC bit 2; MDF_ControlApplySet, 0x752A30): the object pass
    // (0x63D530) applies only the modifiers that have it. [I] The files' own (the header's bit 0,
    // 0x63EBC0) is read by the AI, COB, ANI and PAR modifiers; the other classes' start applied.
    bool applied() const { return applied_; }

    // (virtual: the COB modifier's is its instance's, which the DYN's candidates test, CollisionObject/CollisionModifier.h)
    virtual void appliedSet(bool on) { applied_ = on; }

    // The render flag (+0xC bit 8; MDF_ControlRenderSet 653, 0x752BE0; MDF_IsRender 663, 0x753970).
    // [I] It starts set: the files' own bit (the header's bit 2, 0x63EBC0) is read for the visuals,
    // the lights, the lens flares and the particle systems only, every object's
    // (K3D/Visual/VisualModifier.h, K3D/LightModifier.h, K3D/LensFlare.h, Particles/ParticleModifier.h).
    bool rendered() const { return rendered_; }
    void renderedSet(bool on) { rendered_ = on; }

    // vt+0xA0: MDF_ControlRenderSet changed the render flag while the object renders (+0x14 & 0x40):
    // a visual registers its item or takes it out (K3D/Visual/VisualModifier.h); the others ignore it.
    virtual void renderChanged(bool render) { (void)render; }

    // vt+0x5C (from the object's 0x632B40, OBJ_SetViewportVisibility): the viewport bits under
    // `mask` replaced by `value`'s. A visual's sends them to its instance (K3D/Visual/VisualModifier.h,
    // 0x756450), a table's to its links' objects (Tables/TableModifier.h, 0x69EE80); the others do nothing.
    virtual void viewportVisibilitySet(u32 value, u32 mask) {
        (void)value;
        (void)mask;
    }

    // vt+0x9C: its object's apply (run-time control 0x400) changed (0x630A10, for an applied
    // modifier): a zone's body enters or leaves its world (Zones/ZoneModifier.h, 0x75CA50); a COB's
    // instance follows its object's activity (CollisionObject/CollisionModifier.h, 0x6B9830). [I] The others' aren't
    // mirrored.
    virtual void applyChanged(bool applies, bool flag) {
        (void)applies;
        (void)flag;
    }

    // The object's matrix was set (0x62F880 and its kin, which queue the object for the world's list of changed
    // objects, 0x60CE30, 0x6316D0): the COB's and the DYN's modifiers join the list their box update is served from
    // (SweepAndPrune/Manager.h). The others ignore it.
    virtual void matrixSet() {}

    // The object it's on is in the world (loaded or copied there, or it was inserted into such
    // an object): the AI modifier creates its gamecode instance.
    virtual void enterWorld() {}

    // The object is complete (its creation, OBJ::reinit): the AI modifier initialises its
    // instance, once.
    virtual void init() {}

    // The load separates vt+0x1C from vt+0xCC: world managers finish before level objects.
    // Only AI needs both phases; other modifiers keep their existing initialization.
    virtual void initReset() { init(); }
    virtual void initFinish() {}

    // The world's reinit (WOR_Reinit, 0x601880), on a world's own modifiers: vt+0x1C (0x6A2870, an
    // AI modifier's 0x7032B0: its instance's vt+0x10 and the first-apply call armed again), then,
    // once every world's had that, vt+0xCC (0x6A3030, with the modifier's flag 0x40: the
    // instance's vt+0x14, 0x702F30; the universe's load calls vt+0x1C then vt+0xCC, 0x61E650). The others
    // ignore them.
    virtual void reinit() {}
    virtual void reinitInit() {}

    // One object's initialisation again (OBJ::reinit, vt+0xB0 -> 0x632560: every modifier's
    // vt+0x1C from 0x632250, then vt+0xCC from 0x6E9680, as the world's reinit runs them): the
    // first init by default; the AI and event modifiers, once initialised, run the pair of the
    // world's reinit (its callbacks freed first), so their instance and their cues start over
    virtual void objectReinit() { init(); }

    // The world's old-transform pass after the frame (0x610BE0): the DYN takes its owner's
    // current transform as the old one it sweeps from next time.
    virtual void frameEnd() {}

    // vt+0x3C: before the frame renders, the pass over the visible objects' modifiers whose
    // flags have 0x2002 (0x63B910 -> 0x63B9C0 -> 0x63D8B0). The action kit drops the signals that
    // ended (Actions/ActionModifier.h); the others do nothing yet.
    virtual void prepare() {}

    // A copy for another object (OBJ_Duplicate, OBJ::mdfCopy): the component's data, not
    // its run-time links (callbacks, an AI modifier's instance).
    virtual std::unique_ptr<Modifier> copy() const { return std::make_unique<Modifier>(*this); }

    // The gamecode instance of an AI modifier; null for the others.
    virtual ai::Model* model() const { return nullptr; }

    // vt+0x40: its object's state changed (0x63DB30 hands every modifier the change flags: 1 the
    // render state, 2 the matrix, 8 the dynamic state, ...). The light and visual modifiers
    // register their items here (K3D/LightModifier.h, K3D/Visual/VisualModifier.h), the skeleton hands
    // its object's matrix on to the skinned visuals (Skeleton/SkeletonModifier.h).
    virtual void stateChange(u32 flags) {}

    // vt+0x4C: the component's bounding volume in its object's space, from which the object's
    // own (+0x64) is built (0x63DB30 with flag 4, GameObject::stateChange). The base class has
    // none (0x567E10); the visual's (0x7DDE10: the instance's +0x60), the light's (0x7671E0: its
    // +0x90, the light's volume) and the table's (0x69EAA0: its +0x68) override it.
    virtual std::optional<LyN::K3D::ObjectVolume> volume() const { return std::nullopt; }

    // vt+0x44 (0x63DA50 calls it on each modifier of an object): a skeleton binds the object's
    // skinned visuals to its bones (0x638050: its bone count, matrix buffer, inverse bind poses
    // and bone hashes; the visual modifier's 0x7DDE40). The others ignore it.
    virtual void skinBind(LyN::Skeleton::Modifier& skeleton) {}

    // vt+0x48 (0x63DAC0, from the skeleton's vt+0x40 when its object moved, 0x6382C0): the
    // skeleton's object's world matrix, its Hips' world position and the skeleton, for the skinned
    // draws (the visual modifier's 0x7DDEB0); the TBL hands them on to the objects it links
    // (0x69EBC0). The others ignore it.
    virtual void skinPlace(const Gear::Mat4& world, Gear::Vec3 position, LyN::Skeleton::Modifier& skeleton) {}

    // A table's (Tables/TableModifier.h), for the volume of a skinned visual it links (0x63EDD0): the bone
    // hash of its link to `object` (0x6A0BA0: the first link whose object it is; 0xFF for none), and
    // its skeleton (+0x3C). The others: 0xFF (kNoLinkChannel) and null.
    static constexpr u32 kNoLinkChannel = 0xFF;  // the bone hash of "no link" (0x6A0BA0)

    virtual u32 linkChannel(const GameObject& object) const {
        (void)object;
        return kNoLinkChannel;
    }

    virtual LyN::Skeleton::Modifier* tableSkeleton() const { return nullptr; }

    // A table's: the link to `object`, which is being deleted, undone (0x632690). The others: nothing.
    virtual void linkForget(const GameObject& object) { (void)object; }

    // MDF_Seti / MDF_Setf / MDF_Getf (669 / 668 / 656: 0x7542A0, 0x7540F0, 0x753020) call the
    // modifier's vt+0x7C / +0x80 / +0x8C with a key: the parameter in the low 16 bits, the index
    // above (param | index << 16). Each class answers its own parameters (the light's: 0x7E9060,
    // 0x7E8750, 0x7E7730); the others ignore sets and read 0.
    virtual void seti(u64 key, i64 value) {}
    virtual void setf(u64 key, f32 value) {}

    // MDF_Setv 671 (0x7545E0) calls vt+0x84. A class without a vector setter
    // must not silently consume a scripted vector operation.
    virtual bool setv(u64 key, const Gear::Vec3& value) {
        (void)key;
        (void)value;
        return false;
    }

    virtual f32 getf(u64 key) const { return 0.0f; }

    // MDF_Geti (657, 0x7531D0) calls vt+0x88 with the key: the PAR modifier's sub-systems
    // (Particles/ParticleModifier.h, 0x7ECAB0); the others read 0.
    virtual i64 geti(u64 key) const { return 0; }

    // [I] The K3D render's update of the modifier's registered item, once a frame after the flush
    // of the objects' changes (wor::Objects::renderUpdate): a particle system steps (Particles/ParticleModifier.h,
    // the item's 0x538420 -> 0x538480). The others have nothing to update.
    virtual void renderUpdate(f32 dt) { (void)dt; }

    // Callbacks (ai::EngineInterface vt+0x48): `callback` runs on `aiModifier`'s instance when
    // this modifier runs the callbacks of `id`.
    void callbackAdd(u32 id, Modifier* aiModifier, ai::ModifierCallback callback);
    void callbackRemove(u32 id, Modifier* aiModifier, ai::ModifierCallback callback);
    void callbacksRun(u32 id) const;

    // 0x63E8F0, first thing in the modifier's own init (0x63EBC0, which every class's vt+0x1C runs:
    // 37 call it and 7 vtables hold it as it is): every callback hooked on it freed. The instances
    // hook theirs again from their reset, init or start, which all follow.
    void callbacksClear() { callbacks_.clear(); }

    MDF* handle() { return reinterpret_cast<MDF*>(this); }
    static Modifier* from(MDF* m) { return reinterpret_cast<Modifier*>(m); }

private:
    friend class GameObject;
    struct Callback {
        u32 id = 0;
        Modifier* aiModifier = nullptr;
        ai::ModifierCallback callback = nullptr;
    };

    u32 type_ = 0;
    u32 fileKey_ = 0;
    u32 objectKey_ = 0;
    i32 id_ = -1;
    u64 identity_ = nextIdentity();

    static u64 nextIdentity() {
        static u64 lastIdentity = 0;
        return ++lastIdentity;
    }

    bool applied_ = true;
    bool rendered_ = true;
    bool inserted_ = false;  // +0xC bit 0x10: inserted by OBJ::mdfCopy (0x631CF0)
    mutable u32 kinds_ = 0;  // kinds
    GameObject* owner_ = nullptr;
    std::vector<Callback> callbacks_;
};

// The modifier of this class behind a handle, or null (the handle is null or of another
// class). The natives check it, where the original would read another modifier's memory.
template <class T>
T* modifierOf(MDF* handle, u32 type) {
    Modifier* modifier = Modifier::from(handle);
    return modifier && modifier->type() == type ? static_cast<T*>(modifier) : nullptr;
}

// The words of a modifier file's header (the layout of ModifierHeader below)
constexpr u32 kModifierFileMagic = 0xC0DEC0DE;      // the first word of a modifier file with the new header
constexpr u16 kModifierVersionWithPadding = 3;      // a header of this version has 2 more bytes after the version
constexpr size_t kModifierVersionPaddingBytes = 2;  // the padding after a version 3 header's version

// The header a modifier file's data starts with (.dyn, .ai, .zde, .mtn, .aci...; read by
// 0x6ECC80): which class it is and its ID, which an object's modifiers of one class are told
// apart by (OBJ::mdfCopy finds them by it, 0x633930).
struct ModifierHeader {
    u16 version = 0;  // mu16_MDF_Version (+8)
    u32 flags = 0;    // mu32_Flags (+0xC)
    u16 type = 0;     // u16Type (+0x10): the component class
    u16 id = 0;       // mu16_ID (+0x14)
};

// Reads it from the start of a modifier file's data (the prefab reference after it isn't read).
// Throws core::LoadError.
ModifierHeader readModifierHeader(const LyN::Resource::Resource& resource);

}  // namespace LyN::Objects
