#include "K3D/Visual/VisualModifier.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "Gear/Logging/Log.h"
#include "K3D/Lights.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/SectorItems.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "Gear/Types.h"
#include "Tables/TableModifier.h"
#include "World/Objects.h"
#include "Script/Registry.h"
#include "Script/Evaluator.h"

// The visual modifier of a run-time object (component class 3, .vii) and the VIS_* natives that act on it:
//   the load and the copy of the modifier, its state changes (registration, matrix, volume, dynamic state), its
//   skin binding to a skeleton and the item the renderer takes,
//   its material animation instances (MATANIM_CreateInstanceAnim, MATANIM_CustomBitsGet, VIS_MaterialGet, the update
//   by the render collection),
//   the VIS_* natives (draw mask, instance colour and extra parameters, the .mat) and their stack wrappers.
// Was: visual_modifier.h / visual_modifier.cpp, visual_modifier_mat_anim.cpp (no header), natives.h / natives.cpp
// (the VIS_* natives). Specified in docs/formats/visual.md (Skinned meshes), docs/formats/material.md (Material
// animation instances) and docs/gameplay/gore.md 7.

namespace LyN::K3D {

namespace {

// A material file (.mat) as its mesh's reference list finds it: the type tag "MAT_" at +0x14 of a header of 0x18 bytes
constexpr size_t kMatHeaderSize = 0x18;
constexpr size_t kMatTagOffset = 0x14;
constexpr size_t kMatTagLength = 4;

// The object's dynamic state (+0x4D) that the instance keeps: 1 to 4, else 0
constexpr int kLastKeptDynamicState = 4;

// A skin of a version below 9 (Skin::flags): a skeleton doesn't bind it (0x7DDE40)
constexpr u32 kSkinFlagBelowVersionNine = 0x10000000;

// A table's link channel (0x6A0BA0) that names no bone: the byte 0xFF, or the hash 0x9D9EEAFF ([I] what it names is
// untraced: the code only skips it); either leaves the volume as it is
constexpr u32 kLinkChannelNone = 0xFF;
constexpr u32 kLinkChannelSkippedHash = 0x9D9EEAFFu;

// A bounding box through a bone's matrix: its eight corners, the three sign bits of a corner's index (x, y, z)
constexpr int kBoxCorners = 8;
constexpr int kCornerFlipX = 1;
constexpr int kCornerFlipY = 2;
constexpr int kCornerFlipZ = 4;

// The capacity of the on-the-stack list of the instances one visual's update has already run (0x52A470)
constexpr size_t kInstancesOnStack = 16;

// The native keys the visual component's interface 3 registers for the scripts (0x7D7630)
constexpr u32 kKeyVisMaterialGet = 0x000D0003;       // 0x7DB960: VIS_MaterialGet
constexpr u32 kKeyVisInstanceColorSet = 0x00290003;  // 0x7DB0A0 -> 0x7DB1E0: VIS_InstanceColorSet

}  // namespace

VisualModifier::VisualModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const VisualInstance> vi,
                               std::shared_ptr<const Skin> skin, const RenderMesh::Volume& volume)
    : LyN::Objects::Modifier(kComponentVisual, fileKey, objectKey), vi_(std::move(vi)), skin_(std::move(skin)),
      storedVolume_(volume), volume_(volume) {  // the loader's (0x7DCB00 -> 0x4D0760: the visual's)
    drawMask_ = vi_ ? vi_->drawMask : 0;
    viewportVisibility_ = vi_ ? vi_->viewportVisibility : u32(kAllViewports);
    instanceColor_ = vi_ ? vi_->instanceColor : u32(kWhiteInstanceColor);
    if (vi_) std::copy(vi_->extra, vi_->extra + kExtraCount, extra_.begin());

    // 0x63EBC0 at the load: the render flag (+0xC & 8) the header's bit 2, for every object's (a
    // copy takes its model's): CineCAM_mesh's camera mesh (header 0x21) doesn't draw though its
    // object renders once it's a game player's camera (0x1019A7C0)
    if (vi_) renderedSet((vi_->modifierFlags & kModifierFlagRendered) != 0);
}

VisualModifier::~VisualModifier() {
    if (commands_) commands_->forget(this);  // its instances' registrations still in the render list

    for (const std::weak_ptr<MatAnimInstance>& weakInstance : made_) {
        if (auto instance = weakInstance.lock()) instance->renderInstanceSet(nullptr);
    }
}

std::unique_ptr<VisualModifier> VisualModifier::load(const LyN::BigFile::Library& library, u32 viiKey, u32 objectKey) {
    auto readResource = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    auto vi = std::make_shared<const VisualInstance>(parseVisualInstance(readResource(viiKey)));

    // The visual's skin (0x4D3200 looks it up on the instance's mesh, 0x4872A0(-1) -> 0x5255E0(2)):
    // a .lod's first level
    // and its bounding volume (+0x10; a .lod's is its first level's, 0x4DBA70)
    std::shared_ptr<const Skin> skin;
    RenderMesh::Volume volume;
    std::vector<u16> elementMaterials;
    u32 materialKey = 0;

    if (vi->visualKey) {
        LyN::Resource::Resource resource = readResource(vi->visualKey);
        Visual visual = parseVisual(resource);
        if (visual.type == VisualType::Lod) {
            resource = readResource(visual.lod.levels[0]);
            visual = parseVisual(resource);
        }

        if (visual.type == VisualType::Mesh) {
            skin = visual.mesh.skin;
            volume = meshVolume(visual.mesh);

            // The elements' .mat entries (element +4), which MATANIM_CreateInstanceAnim looks among
            // (0x4D0B30: the geometry's +0x68 / +0x6C), and the mesh's .mat (the visual's +0x14: the
            // reference that is a MAT_, as k3d::Assets::mesh finds it). [I] A .lod's: its first level's
            for (const Element& element : visual.mesh.elements) elementMaterials.push_back(element.materialId);

            for (const LyN::Resource::Ref& ref : resource.refs()) {
                auto bytes = library.read(ref.key);
                if (bytes && bytes->size() >= kMatHeaderSize &&
                    std::memcmp(bytes->data() + kMatTagOffset, "MAT_", kMatTagLength) == 0) {
                    materialKey = ref.key;
                    break;
                }
            }
        }
    }

    auto modifier = std::make_unique<VisualModifier>(viiKey, objectKey, std::move(vi), std::move(skin), volume);
    modifier->elementMaterials_ = std::move(elementMaterials);
    modifier->visualMaterialKey_ = materialKey;

    return modifier;
}

std::unique_ptr<LyN::Objects::Modifier> VisualModifier::copy() const {
    // (the copy's instance has the visual's volume, as the loader's; [I] and no material animation
    // instances: the copy's render instance is a new one, 0x4D0790)
    auto modifier = std::make_unique<VisualModifier>(fileKey(), objectKey(), vi_, skin_, storedVolume_);
    modifier->setId(id());
    modifier->matrix_ = matrix_;
    modifier->dynamicState_ = dynamicState_;
    modifier->elementMaterials_ = elementMaterials_;
    modifier->visualMaterialKey_ = visualMaterialKey_;
    modifier->instanceColor_ = instanceColor_;
    modifier->extra_ = extra_;

    return modifier;
}

void VisualModifier::stateChange(u32 changes) {
    // 0x7DDEE0 then 0x63F550 for a visual item (+0x71 == 0)
    const LyN::Objects::GameObject* object = owner();
    if (!object) return;

    if (changes & kChangeDynamicState) {
        const bool kept = object->dynamicState >= 1 && object->dynamicState <= kLastKeptDynamicState;
        dynamicState_ = kept ? object->dynamicState : 0;
    }

    if (changes & kChangeVolume) {
        // vt+0x20 (0x4D1D50): the visual's own volume (+0x10) back (0x4D0760); then, for an object
        // a table links (+0x18 & 0x100), 0x63EDD0
        if (vi_->visualKey) {
            volume_ = storedVolume_;
            volumeBone_ = 0;
        }

        if (object->tableLink) boneVolume();
    }

    if (changes & kChangeMatrix) matrix_ = object->matrix;  // 0x4C2B90: the object's transform block

    if (changes & kChangeRegistration) {
        // (+0xC & 0x1008) == 8, with 0x1000 set when the instance has no visual or bounding
        // volume (0x7DDEE0) and bit 8 the render flag (0x63E740 starts the flags at 0x200F;
        // MDF_ControlRenderSet)
        const bool active = vi_->visualKey != 0 && rendered();
        const bool show = (object->flags & LyN::Objects::GameObject::kFlagVisuals) != 0 && active;

        // 0x4D1D70: the item's view distance, from its volume (0x4D1D50) through the object's matrix
        SectorItems::show(object->world().sectors(), sectorItemKey(objectKey(), fileKey()),
                          cullDistance(&volume_, object->matrix, vi_->farCullFactor), object->sectors, show);
        if (show) {
            // K3D_VisibilityManager vt+0x48(item, the object's sectors +0x3C, their count +0x4C)
            registered_ = true;
            sectors_ = object->sectors;
        } else if (registered_) {
            registered_ = false;  // vt+0x48(item, 0, 0)
        }
    }
}

std::optional<ObjectVolume> VisualModifier::volume() const {
    // 0x7DDE10: vi +0x60
    if (!vi_->visualKey) return std::nullopt;

    ObjectVolume result;
    if (volume_.sphere) {
        if (!(volume_.radius > 0.0f)) return std::nullopt;
        result.kind = ObjectVolume::Kind::Sphere;
        result.half = {volume_.radius, volume_.radius, volume_.radius};
    } else {
        if (!(volume_.half.x > 0.0f || volume_.half.y > 0.0f || volume_.half.z > 0.0f)) return std::nullopt;
        result.kind = ObjectVolume::Kind::Box;
        result.half = volume_.half;
    }

    result.center = volume_.center;

    return result;
}

void VisualModifier::boneVolume() {
    // 0x63EDD0
    const LyN::Objects::GameObject* object = owner();
    if (!object || !vi_->visualKey || !skin_) return;  // the first level's Skin mesh modifier (type 2)

    // 0x6338D0: the first applied modifier of a component class, null for none
    auto firstApplied = [](const LyN::Objects::GameObject& gameObject, u32 type) -> LyN::Objects::Modifier* {
        for (size_t i = 0;; i++) {  // 0x6339A0(type, i): the i-th of the class, until none
            LyN::Objects::Modifier* modifier = gameObject.modifier(type, i);
            if (!modifier) return nullptr;
            if (modifier->applied()) return modifier;  // +0xC & 2
        }
    };

    if (firstApplied(*object, LyN::Skeleton::kComponent)) return;  // it has a skeleton of its own

    const LyN::Objects::GameObject* linker = object->tableLink->owner;  // +0x58[0]
    if (!linker) return;

    const LyN::Objects::Modifier* table = firstApplied(*linker, LyN::Tables::kComponent);  // the TBL modifier's class
    if (!table) return;

    const u32 bone = table->linkChannel(*object);  // 0x6A0BA0
    if (bone == kLinkChannelNone || bone == kLinkChannelSkippedHash) return;

    const LyN::Skeleton::Modifier* skeleton = table->tableSkeleton();  // +0x3C, its .skn (+0x2C)
    if (!skeleton) return;

    const int index = skeleton->skeleton().find(bone);  // 0x635660
    if (index < 0 || size_t(index) >= skeleton->skeleton().invBind().size()) return;

    // The volume's box (vt+0x30) and the bone's inverse bind pose (skn +0x38 + index x 0x40)
    const Gear::Vec3 center = volume_.center;
    const Gear::Vec3 half = volume_.sphere ? Gear::Vec3{volume_.radius, volume_.radius, volume_.radius} : volume_.half;

    // rows X, Y, Z, T (as the exe's): the elements 0 to 2 are row X, 4 to 6 row Y, 8 to 10 row Z, 12 to 14 row T
    const f32* inverseBindPose = skeleton->skeleton().invBind()[size_t(index)].m;
    Gear::Vec3 lowCorner, highCorner;

    for (int corner = 0; corner < kBoxCorners; corner++) {
        // the corners (+-x, +-y, +-z) + the centre (0x498AD0), through the matrix (0x48D030)
        const Gear::Vec3 point{((corner & kCornerFlipX) ? -half.x : half.x) + center.x,
                               ((corner & kCornerFlipY) ? -half.y : half.y) + center.y,
                               ((corner & kCornerFlipZ) ? -half.z : half.z) + center.z};

        const Gear::Vec3 moved{
            ((inverseBindPose[4] * point.y + inverseBindPose[0] * point.x) + inverseBindPose[8] * point.z) +
                inverseBindPose[12],
            ((inverseBindPose[1] * point.x + inverseBindPose[5] * point.y) + inverseBindPose[9] * point.z) +
                inverseBindPose[13],
            ((inverseBindPose[2] * point.x + inverseBindPose[6] * point.y) + inverseBindPose[10] * point.z) +
                inverseBindPose[14]};

        if (corner == 0) {
            lowCorner = highCorner = moved;
        } else {
            lowCorner = {std::min(lowCorner.x, moved.x), std::min(lowCorner.y, moved.y),
                         std::min(lowCorner.z, moved.z)};
            highCorner = {std::max(highCorner.x, moved.x), std::max(highCorner.y, moved.y),
                          std::max(highCorner.z, moved.z)};
        }
    }

    // 0xB6FBC0: the centre (min + max) x 0.5, the half max - centre; the instance's new volume
    // (0x4D0760)
    volume_ = RenderMesh::Volume{};
    volume_.center = {(lowCorner.x + highCorner.x) * 0.5f, (lowCorner.y + highCorner.y) * 0.5f,
                      (lowCorner.z + highCorner.z) * 0.5f};
    volume_.half = {highCorner.x - volume_.center.x, highCorner.y - volume_.center.y, highCorner.z - volume_.center.z};
    volumeBone_ = bone;
}

bool VisualModifier::itemShown() const {
    if (!sceneDrawn_) return registered_;

    const LyN::Objects::GameObject* object = owner();
    return drawnAsItem() && rendered() && object && (object->control & LyN::Objects::GameObject::kControlRender);
}

void VisualModifier::sceneDrawnSet() {
    sceneDrawn_ = true;
    renderedSet((vi_->modifierFlags & kModifierFlagRendered) != 0);  // 0x63EBC0: the header's bit 2 (scene.cpp's rule)
}

void VisualModifier::skinBind(LyN::Skeleton::Modifier& skeleton) {
    // 0x7DDE40: only a skin the exe reads at version 9 or more binds
    if (!skin_ || (skin_->flags & kSkinFlagBelowVersionNine) || binding_) return;  // 0x4D3200: once (+0xB0 == 0)

    std::vector<u32> hashes;  // 0x638050: the bones' hashes in bone order (skn+0x28, +4 each)
    for (const LyN::Skeleton::Bone& bone : skeleton.skeleton().bones()) hashes.push_back(bone.hash);

    binding_ = std::make_unique<Binding>();
    binding_->map = boneMap(*skin_, hashes);  // 0x52C8A0
    binding_->skeleton = &skeleton;
    binding_->position = {};
}

void VisualModifier::skinPlace(const Gear::Mat4& world, Gear::Vec3 position, LyN::Skeleton::Modifier& skeleton) {
    // 0x4D31B0: only with a binding; the buffer when the call has one
    if (!binding_) return;

    binding_->matrix = world;
    binding_->position = position;
    binding_->skeleton = &skeleton;
}

bool VisualModifier::bindingBone(i32 rank, Gear::Mat4& bone, Gear::Mat4& matrix) const {
    if (!binding_ || !binding_->skeleton) return false;

    const std::vector<Gear::Mat4>& owners = binding_->skeleton->renderOwners();
    bone = rank >= 0 && size_t(rank) < owners.size() ? owners[size_t(rank)] : Gear::Mat4::identity();
    matrix = binding_->matrix;

    return true;
}

VisualItem VisualModifier::item() const {
    VisualItem visualItem;
    itemInto(visualItem);

    return visualItem;
}

void VisualModifier::itemInto(VisualItem& out) const {
    // The item as a new one is made, only its vectors' storage kept
    std::vector<f32> palette = std::move(out.palette);
    std::vector<MatAnimDraw> matAnims = std::move(out.matAnims);
    out = VisualItem{};
    out.palette = std::move(palette);
    out.matAnims = std::move(matAnims);
    out.objectKey = objectKey();
    out.viiKey = fileKey();
    out.vi = vi_;
    out.instanceColor = instanceColor_;
    std::copy(extra_.begin(), extra_.end(), out.extra);
    out.drawMask = drawMask_;
    out.viewportVisibility = viewportVisibility_;
    out.transform = matrix_;
    out.dynamicState = dynamicState_;
    out.shData = shData_;
    out.sectors = sectors_;
    out.volume = volume_;
    out.volumeBone = volumeBone_;

    if (binding_ && binding_->skeleton) {
        out.skinned = true;
        out.skinTransform = binding_->matrix;
        out.skinPosition = binding_->position;

        // 0x519D60 / 0x5199A0, when the frame's render instances are made (the Skin modifier's
        // vt+0x34, 0x51A490): from the skeleton's matrices as they are
        paletteBuild(binding_->map, binding_->skeleton->skeleton().invBind(), binding_->skeleton->renderOwners(),
                     out.palette);
    }

    // vi +0xD4's instances, in their order (the renderer takes the first of an entry's, 0x4EAAA0)
    out.matAnims.resize(matAnims_.size());
    size_t at = 0;
    for (const auto& [instance, sub] : matAnims_) instance->drawInto(sub, out.matAnims[at++]);
}

// The visual modifier's render instance and its material animation instances (vi +0xD4; k3d/
// material_anim/MaterialAnimation.h): MATANIM_CreateInstanceAnim's 0x4D0B30, MATANIM_CustomBitsGet's 0x4D2610,
// VIS_MaterialGet, and the instances' update by the render collection (0x529FF0 -> 0x52A470).
// docs/formats/material.md, Material animation instances.
Assets* VisualModifier::assets() const {
    const LyN::Objects::GameObject* object = owner();
    return object ? &object->world().assets() : nullptr;
}

const std::vector<u32>* VisualModifier::materialList() const {
    // 0x7DB960: vi +0x94 (the .vii's own list), else the visual's (+0x98 -> +0x14)
    Assets* runtimeAssets = assets();
    const u32 key = vi_->materialListKey ? vi_->materialListKey : visualMaterialKey_;
    auto list = runtimeAssets && key ? runtimeAssets->materialList(key) : nullptr;

    return list.get();  // (the cache keeps it)
}

MatAnimInstance* VisualModifier::matAnimFind(u32 sub) const {
    // 0x4EB170: the first pair with that entry
    for (const auto& [instance, entry] : matAnims_) {
        if (entry == sub) return instance.get();
    }

    return nullptr;
}

MatAnimInstance* VisualModifier::matAnimCreate(u32 sub) { return matAnimCreateSpec(sub, 0); }

MatAnimInstance* VisualModifier::matAnimCreateSpec(u32 sub, u32 materialKey) {
    // 0x4D0B30 / 0x4D0C90: the specified material substitutes the .mat entry's .mta.
    const std::vector<u32>* materials = materialList();
    if (!materials || materials->empty()) return nullptr;

    // An element of the geometry (vt+0x24 of +0x98) whose entry, clamped to the .mat's last, is `sub`
    const u32 last = u32(materials->size() - 1);
    const bool used = std::any_of(elementMaterials_.begin(), elementMaterials_.end(),
                                  [&](u16 id) { return std::min<u32>(id, last) == sub; });

    if (!used) return nullptr;

    // The one registered already (0x4EB170, once the container +0xD4 exists)
    if (MatAnimInstance* registeredInstance = matAnimFind(sub)) return registeredInstance;

    commands_ = &owner()->world().matAnimCommands();
    auto instance = MatAnimInstance::create(*materials, sub, *assets(), commands_, materialKey);  // 0x4EB000 / 0x4EB080
    if (!instance) return nullptr;

    instance->renderInstanceSet(this);  // +0x10
    made_.push_back(instance);

    // The render list's command 1 (0x200C01, 0x4D1180): the pair appended to the container (0x4EAFC0)
    // and the render instance's flag 0x80000000 (+0x10), which makes its parts look for one (0x4EAAA0)
    commands_->post(this, [this, instance, sub] { matAnims_.emplace_back(instance, sub); });

    return instance.get();
}

i32 VisualModifier::matAnimCustomBits(u32 sub, i64 level) const {
    // 0x4D2610 on the render instance's .mat
    const std::vector<u32>* materials = materialList();
    return materials ? LyN::K3D::matAnimCustomBits(*materials, sub, level, *assets()) : 0;
}

void VisualModifier::renderUpdate(f32 dt) {
    // 0x52A470, for a registered item: per part, its entry (clamped to the .mat's last) through
    // 0x4EAAA0, the instance's layers' update (0x499E80); each layer runs once a frame (SplashRabbids'
    // +0x5C), so an instance two parts share updates once
    if (matAnims_.empty() || !itemShown()) return;

    const std::vector<u32>* materials = materialList();
    if (!materials || materials->empty()) return;

    const u32 last = u32(materials->size() - 1);
    Gear::InlineVec<const MatAnimInstance*, kInstancesOnStack> done;  // on the stack: a visual has a few instances
    for (u16 id : elementMaterials_) {
        MatAnimInstance* instance = matAnimFind(std::min<u32>(id, last));
        if (!instance || std::find(done.begin(), done.end(), instance) != done.end()) continue;

        instance->update(dt);
        done.push_back(instance);
    }
}

u32 VIS_DrawMaskGet(MDF* visual) {
    // 0x7DA590 reads the instance's +0x18 unchecked
    const VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual);
    return modifier ? modifier->drawMask() : 0;
}

void VIS_DrawMaskSet(MDF* visual, i64 set, i64 clear) {
    if (VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual)) {
        modifier->drawMaskSet(u32(set), u32(clear));
    }
}

void VIS_InstanceColorSet(MDF* visual, u32 rgba) {
    if (VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual)) {
        modifier->instanceColorSet(rgba);
    }
}

void VIS_InstanceExtraSet(MDF* visual, f32 x, f32 y, f32 z) {
    if (VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual)) {
        modifier->instanceExtraSet(x, y, z);
    }
}

MAT* VIS_MaterialGet(MDF* visual) {
    const VisualModifier* modifier = LyN::Objects::modifierOf<VisualModifier>(visual, kComponentVisual);
    const std::vector<u32>* materials = modifier ? modifier->materialList() : nullptr;
    return reinterpret_cast<MAT*>(const_cast<std::vector<u32>*>(materials));
}

i64 MAT_SubCountGet(MAT* mat) {
    // (the exe reads +0xA of whatever it's given; the DLL never passes null)
    return mat ? i64(u16(reinterpret_cast<const std::vector<u32>*>(mat)->size())) : 0;
}

void visScrRegister(LyN::Script::Registry& registry) {
    registry.add(kKeyVisMaterialGet, [](LyN::Script::Evaluator& evaluator) {  // 0x7DB960: VIS_MaterialGet
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR visual has no world host");

        const u32 handle = evaluator.takeModifier();
        LyN::Objects::Modifier* selected = environment->modifier(handle);
        if (handle && !selected) return LyN::Script::NativeResult::stop("SCR visual material is unresolved");

        // the .mat's pointer on PC: a token here, for STR_MaterialSet (T108)
        evaluator.pushWord(selected && VIS_MaterialGet(selected->handle()) ? environment->materialToken(handle) : 0);
        return LyN::Script::NativeResult{};
    });

    registry.add(kKeyVisInstanceColorSet,
                 [](LyN::Script::Evaluator& evaluator) {  // 0x7DB0A0 -> 0x7DB1E0: VIS_InstanceColorSet
                     LyN::Script::Environment* environment = evaluator.environment();
                     if (!environment) return LyN::Script::NativeResult::stop("SCR visual has no world host");

                     const u32 rgba = evaluator.popWord();
                     const u32 handle = evaluator.takeModifier();
                     LyN::Objects::Modifier* selected = environment->modifier(handle);

                     if (handle && !selected)
                         return LyN::Script::NativeResult::stop("SCR visual modifier is unresolved");

                     // a null modifier passes; 0x7DB1E0 forwards to the instance colour's setter
                     VIS_InstanceColorSet(selected ? selected->handle() : nullptr, rgba);
                     return LyN::Script::NativeResult{};
                 });
}

}  // namespace LyN::K3D
