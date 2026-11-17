#include "K3D/Visual/VisualModifier.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "Gear/Logging/Log.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "Gear/InlineVec.h"
#include "World/Objects.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"

// VisualModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   visual_modifier.cpp                (no class of its own)
//   visual_modifier_mat_anim.cpp       (no class of its own)
//   natives.cpp                        (no class of its own)

namespace LyN::K3D {

VisualModifier::VisualModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const VisualInstance> vi,
                               std::shared_ptr<const Skin> skin, const RenderMesh::Volume& volume)
    : LyN::Objects::Modifier(kComponentVisual, fileKey, objectKey), vi_(std::move(vi)), skin_(std::move(skin)),
      storedVolume_(volume), volume_(volume) {  // the loader's (0x7DCB00 -> 0x4D0760: the visual's)
    drawMask_ = vi_ ? vi_->drawMask : 0;
    viewportVisibility_ = vi_ ? vi_->viewportVisibility : 0xFFFF;
    instanceColor_ = vi_ ? vi_->instanceColor : 0xFFFFFFFF;
    if (vi_) std::copy(vi_->extra, vi_->extra + 3, extra_.begin());

    // 0x63EBC0 at the load: the render flag (+0xC & 8) the header's bit 2, for every object's (a
    // copy takes its model's): CineCAM_mesh's camera mesh (header 0x21) doesn't draw though its
    // object renders once it's a game player's camera (0x1019A7C0)
    if (vi_) renderedSet((vi_->modifierFlags & 4) != 0);
}

VisualModifier::~VisualModifier() {
    if (commands_) commands_->forget(this);  // its instances' registrations still in the render list
    for (const std::weak_ptr<MatAnimInstance>& w : made_)
        if (auto inst = w.lock()) inst->renderInstanceSet(nullptr);
}

std::unique_ptr<VisualModifier> VisualModifier::load(const LyN::BigFile::Library& library, u32 viiKey, u32 objectKey) {
    auto read = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    auto vi = std::make_shared<const VisualInstance>(parseVisualInstance(read(viiKey)));

    // The visual's skin (0x4D3200 looks it up on the instance's mesh, 0x4872A0(-1) -> 0x5255E0(2)):
    // a .lod's first level
    // and its bounding volume (+0x10; a .lod's is its first level's, 0x4DBA70)
    std::shared_ptr<const Skin> skin;
    RenderMesh::Volume volume;
    std::vector<u16> elementMaterials;
    u32 materialKey = 0;

    if (vi->visualKey) {
        LyN::Resource::Resource resource = read(vi->visualKey);
        Visual v = parseVisual(resource);
        if (v.type == VisualType::Lod) {
            resource = read(v.lod.levels[0]);
            v = parseVisual(resource);
        }

        if (v.type == VisualType::Mesh) {
            skin = v.mesh.skin;
            volume = meshVolume(v.mesh);

            // The elements' .mat entries (element +4), which MATANIM_CreateInstanceAnim looks among
            // (0x4D0B30: the geometry's +0x68 / +0x6C), and the mesh's .mat (the visual's +0x14: the
            // reference that is a MAT_, as k3d::Assets::mesh finds it). [I] A .lod's: its first level's
            for (const Element& e : v.mesh.elements) elementMaterials.push_back(e.materialId);
            for (const LyN::Resource::Ref& ref : resource.refs()) {
                auto bytes = library.read(ref.key);
                if (bytes && bytes->size() >= 0x18 && std::memcmp(bytes->data() + 0x14, "MAT_", 4) == 0) {
                    materialKey = ref.key;
                    break;
                }
            }
        }
    }

    auto m = std::make_unique<VisualModifier>(viiKey, objectKey, std::move(vi), std::move(skin), volume);
    m->elementMaterials_ = std::move(elementMaterials);
    m->visualMaterialKey_ = materialKey;
    return m;
}

std::unique_ptr<LyN::Objects::Modifier> VisualModifier::copy() const {
    // (the copy's instance has the visual's volume, as the loader's; [I] and no material animation
    // instances: the copy's render instance is a new one, 0x4D0790)
    auto m = std::make_unique<VisualModifier>(fileKey(), objectKey(), vi_, skin_, storedVolume_);
    m->setId(id());
    m->matrix_ = matrix_;
    m->dynamicState_ = dynamicState_;
    m->elementMaterials_ = elementMaterials_;
    m->visualMaterialKey_ = visualMaterialKey_;
    m->instanceColor_ = instanceColor_;
    m->extra_ = extra_;

    return m;
}

void VisualModifier::stateChange(u32 changes) {
    // 0x7DDEE0 then 0x63F550 for a visual item (+0x71 == 0)
    const LyN::Objects::GameObject* o = owner();
    if (!o) return;
    if (changes & 8) dynamicState_ = o->dynamicState >= 1 && o->dynamicState <= 4 ? o->dynamicState : 0;
    if (changes & 4) {
        // vt+0x20 (0x4D1D50): the visual's own volume (+0x10) back (0x4D0760); then, for an object
        // a table links (+0x18 & 0x100), 0x63EDD0
        if (vi_->visualKey) volume_ = storedVolume_, volumeBone_ = 0;
        if (o->tableLink) boneVolume();
    }

    if (changes & 2) matrix_ = o->matrix;  // 0x4C2B90: the object's transform block
    if (changes & 1) {
        // (+0xC & 0x1008) == 8, with 0x1000 set when the instance has no visual or bounding
        // volume (0x7DDEE0) and bit 8 the render flag (0x63E740 starts the flags at 0x200F;
        // MDF_ControlRenderSet)
        const bool active = vi_->visualKey != 0 && rendered();
        const bool show = (o->flags & LyN::Objects::GameObject::kFlagVisuals) != 0 && active;
        if (show) {
            // K3D_VisibilityManager vt+0x48(item, the object's sectors +0x3C, their count +0x4C)
            registered_ = true;
            sectors_ = o->sectors;
        } else if (registered_) {
            registered_ = false;  // vt+0x48(item, 0, 0)
        }
    }
}

std::optional<ObjectVolume> VisualModifier::volume() const {
    // 0x7DDE10: vi +0x60
    if (!vi_->visualKey) return std::nullopt;
    ObjectVolume v;
    if (volume_.sphere) {
        if (!(volume_.radius > 0.0f)) return std::nullopt;
        v.kind = ObjectVolume::Kind::Sphere;
        v.half = {volume_.radius, volume_.radius, volume_.radius};
    } else {
        if (!(volume_.half.x > 0.0f || volume_.half.y > 0.0f || volume_.half.z > 0.0f)) return std::nullopt;
        v.kind = ObjectVolume::Kind::Box;
        v.half = volume_.half;
    }

    v.center = volume_.center;
    return v;
}

void VisualModifier::boneVolume() {
    // 0x63EDD0
    const LyN::Objects::GameObject* o = owner();
    if (!o || !vi_->visualKey || !skin_) return;  // the first level's Skin mesh modifier (type 2)
    auto firstApplied = [](const LyN::Objects::GameObject& g, u32 type) -> LyN::Objects::Modifier* {  // 0x6338D0
        for (size_t i = 0;; i++) {  // 0x6339A0(type, i): the i-th of the class, until none
            LyN::Objects::Modifier* m = g.modifier(type, i);
            if (!m) return nullptr;
            if (m->applied()) return m;  // +0xC & 2
        }
    };
    if (firstApplied(*o, LyN::Skeleton::kComponent)) return;  // it has a skeleton of its own
    const LyN::Objects::GameObject* linker = o->tableLink->owner;  // +0x58[0]
    if (!linker) return;
    const LyN::Objects::Modifier* table = firstApplied(*linker, 7);  // the TBL modifier's class
    if (!table) return;
    const u32 bone = table->linkChannel(*o);  // 0x6A0BA0
    if (bone == 0xFF || bone == 0x9D9EEAFFu) return;
    const LyN::Skeleton::Modifier* skeleton = table->tableSkeleton();  // +0x3C, its .skn (+0x2C)
    if (!skeleton) return;
    const int index = skeleton->skeleton().find(bone);  // 0x635660
    if (index < 0 || size_t(index) >= skeleton->skeleton().invBind().size()) return;

    // The volume's box (vt+0x30) and the bone's inverse bind pose (skn +0x38 + index x 0x40)
    const Gear::Vec3 c = volume_.center;
    const Gear::Vec3 h = volume_.sphere ? Gear::Vec3{volume_.radius, volume_.radius, volume_.radius} : volume_.half;
    const f32* m = skeleton->skeleton().invBind()[size_t(index)].m;  // rows X, Y, Z, T (as the exe's)
    Gear::Vec3 lo, hi;

    for (int k = 0; k < 8; k++) {
        // the corners (+-x, +-y, +-z) + the centre (0x498AD0), through the matrix (0x48D030)
        const Gear::Vec3 p{((k & 1) ? -h.x : h.x) + c.x, ((k & 2) ? -h.y : h.y) + c.y, ((k & 4) ? -h.z : h.z) + c.z};
        const Gear::Vec3 q{((m[4] * p.y + m[0] * p.x) + m[8] * p.z) + m[12],
                           ((m[1] * p.x + m[5] * p.y) + m[9] * p.z) + m[13],
                           ((m[2] * p.x + m[6] * p.y) + m[10] * p.z) + m[14]};

        if (k == 0) {
            lo = hi = q;
        } else {
            lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
            hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
        }
    }

    // 0xB6FBC0: the centre (min + max) x 0.5, the half max - centre; the instance's new volume
    // (0x4D0760)
    volume_ = RenderMesh::Volume{};
    volume_.center = {(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f};
    volume_.half = {hi.x - volume_.center.x, hi.y - volume_.center.y, hi.z - volume_.center.z};
    volumeBone_ = bone;
}

bool VisualModifier::itemShown() const {
    if (!sceneDrawn_) return registered_;
    const LyN::Objects::GameObject* o = owner();
    return drawnAsItem() && rendered() && o && (o->control & LyN::Objects::GameObject::kControlRender);
}

void VisualModifier::sceneDrawnSet() {
    sceneDrawn_ = true;
    renderedSet((vi_->modifierFlags & 4) != 0);  // 0x63EBC0: the header's bit 2 (scene.cpp's rule)
}

void VisualModifier::skinBind(LyN::Skeleton::Modifier& skeleton) {
    // 0x7DDE40: only a skin the exe reads at version 9 or more binds
    if (!skin_ || (skin_->flags & 0x10000000) || binding_) return;  // 0x4D3200: once (+0xB0 == 0)
    std::vector<u32> hashes;  // 0x638050: the bones' hashes in bone order (skn+0x28, +4 each)
    for (const LyN::Skeleton::Bone& b : skeleton.skeleton().bones()) hashes.push_back(b.hash);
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
    VisualItem it;
    itemInto(it);
    return it;
}

void VisualModifier::itemInto(VisualItem& it) const {
    // The item as a new one is made, only its vectors' storage kept
    std::vector<f32> palette = std::move(it.palette);
    std::vector<MatAnimDraw> matAnims = std::move(it.matAnims);
    it = VisualItem{};
    it.palette = std::move(palette);
    it.matAnims = std::move(matAnims);
    it.objectKey = objectKey();
    it.viiKey = fileKey();
    it.vi = vi_;
    it.instanceColor = instanceColor_;
    std::copy(extra_.begin(), extra_.end(), it.extra);
    it.drawMask = drawMask_;
    it.viewportVisibility = viewportVisibility_;
    it.transform = matrix_;
    it.dynamicState = dynamicState_;
    it.shData = shData_;
    it.sectors = sectors_;
    it.volume = volume_;
    it.volumeBone = volumeBone_;
    if (binding_ && binding_->skeleton) {
        it.skinned = true;
        it.skinTransform = binding_->matrix;
        it.skinPosition = binding_->position;

        // 0x519D60 / 0x5199A0, when the frame's render instances are made (the Skin modifier's
        // vt+0x34, 0x51A490): from the skeleton's matrices as they are
        paletteBuild(binding_->map, binding_->skeleton->skeleton().invBind(), binding_->skeleton->renderOwners(),
                     it.palette);
    }

    // vi +0xD4's instances, in their order (the renderer takes the first of an entry's, 0x4EAAA0)
    it.matAnims.resize(matAnims_.size());
    size_t at = 0;
    for (const auto& [inst, sub] : matAnims_) inst->drawInto(sub, it.matAnims[at++]);
}

// The visual modifier's render instance and its material animation instances (vi +0xD4; k3d/
// material_anim/MaterialAnimation.h): MATANIM_CreateInstanceAnim's 0x4D0B30, MATANIM_CustomBitsGet's 0x4D2610,
// VIS_MaterialGet, and the instances' update by the render collection (0x529FF0 -> 0x52A470).
// docs/formats/material.md, Material animation instances.
Assets* VisualModifier::assets() const {
    const LyN::Objects::GameObject* o = owner();
    return o ? &o->world().assets() : nullptr;
}

const std::vector<u32>* VisualModifier::materialList() const {
    // 0x7DB960: vi +0x94 (the .vii's own list), else the visual's (+0x98 -> +0x14)
    Assets* a = assets();
    const u32 key = vi_->materialListKey ? vi_->materialListKey : visualMaterialKey_;
    auto list = a && key ? a->materialList(key) : nullptr;

    return list.get();  // (the cache keeps it)
}

MatAnimInstance* VisualModifier::matAnimFind(u32 sub) const {
    // 0x4EB170: the first pair with that entry
    for (const auto& [inst, s] : matAnims_)
        if (s == sub) return inst.get();
    return nullptr;
}

MatAnimInstance* VisualModifier::matAnimCreate(u32 sub) { return matAnimCreateSpec(sub, 0); }

MatAnimInstance* VisualModifier::matAnimCreateSpec(u32 sub, u32 materialKey) {
    // 0x4D0B30 / 0x4D0C90: the specified material substitutes the .mat entry's .mta.
    const std::vector<u32>* mat = materialList();
    if (!mat || mat->empty()) return nullptr;

    // An element of the geometry (vt+0x24 of +0x98) whose entry, clamped to the .mat's last, is `sub`
    const u32 last = u32(mat->size() - 1);
    const bool used = std::any_of(elementMaterials_.begin(), elementMaterials_.end(),
                                  [&](u16 id) { return std::min<u32>(id, last) == sub; });

    if (!used) return nullptr;

    // The one registered already (0x4EB170, once the container +0xD4 exists)
    if (MatAnimInstance* inst = matAnimFind(sub)) return inst;
    commands_ = &owner()->world().matAnimCommands();
    auto inst = MatAnimInstance::create(*mat, sub, *assets(), commands_, materialKey);  // 0x4EB000 / 0x4EB080
    if (!inst) return nullptr;
    inst->renderInstanceSet(this);  // +0x10
    made_.push_back(inst);

    // The render list's command 1 (0x200C01, 0x4D1180): the pair appended to the container (0x4EAFC0)
    // and the render instance's flag 0x80000000 (+0x10), which makes its parts look for one (0x4EAAA0)
    commands_->post(this, [this, inst, sub] { matAnims_.emplace_back(inst, sub); });
    return inst.get();
}

i32 VisualModifier::matAnimCustomBits(u32 sub, i64 level) const {
    // 0x4D2610 on the render instance's .mat
    const std::vector<u32>* mat = materialList();
    return mat ? LyN::K3D::matAnimCustomBits(*mat, sub, level, *assets()) : 0;
}

void VisualModifier::renderUpdate(f32 dt) {
    // 0x52A470, for a registered item: per part, its entry (clamped to the .mat's last) through
    // 0x4EAAA0, the instance's layers' update (0x499E80); each layer runs once a frame (SplashRabbids'
    // +0x5C), so an instance two parts share updates once
    if (matAnims_.empty() || !itemShown()) return;
    const std::vector<u32>* mat = materialList();
    if (!mat || mat->empty()) return;
    const u32 last = u32(mat->size() - 1);
    Gear::InlineVec<const MatAnimInstance*, 16> done;  // on the stack: a visual has a few instances
    for (u16 id : elementMaterials_) {
        MatAnimInstance* inst = matAnimFind(std::min<u32>(id, last));
        if (!inst || std::find(done.begin(), done.end(), inst) != done.end()) continue;
        inst->update(dt);
        done.push_back(inst);
    }
}

u32 VIS_DrawMaskGet(MDF* m) {
    // 0x7DA590 reads the instance's +0x18 unchecked
    const VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual);
    return v ? v->drawMask() : 0;
}

void VIS_DrawMaskSet(MDF* m, i64 set, i64 clear) {
    if (VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual))
        v->drawMaskSet(u32(set), u32(clear));
}

void VIS_InstanceColorSet(MDF* m, u32 rgba) {
    if (VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual)) v->instanceColorSet(rgba);
}

void VIS_InstanceExtraSet(MDF* m, f32 x, f32 y, f32 z) {
    if (VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual)) v->instanceExtraSet(x, y, z);
}

MAT* VIS_MaterialGet(MDF* m) {
    const VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual);
    const std::vector<u32>* mat = v ? v->materialList() : nullptr;
    return reinterpret_cast<MAT*>(const_cast<std::vector<u32>*>(mat));
}

i64 MAT_SubCountGet(MAT* mat) {
    // (the exe reads +0xA of whatever it's given; the DLL never passes null)
    return mat ? i64(u16(reinterpret_cast<const std::vector<u32>*>(mat)->size())) : 0;
}

void visScrRegister(LyN::Script::Registry& r) {
    r.add(0x000D0003, [](LyN::Script::Evaluator& e) {  // 0x7DB960: VIS_MaterialGet
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR visual has no world host");
        const u32 handle = e.takeModifier();
        LyN::Objects::Modifier* selected = env->modifier(handle);
        if (handle && !selected) return LyN::Script::NativeResult::stop("SCR visual material is unresolved");

        // the .mat's pointer on PC: a token here, for STR_MaterialSet (T108)
        e.pushWord(selected && VIS_MaterialGet(selected->handle()) ? env->materialToken(handle) : 0);
        return LyN::Script::NativeResult{};
    });

    r.add(0x00290003, [](LyN::Script::Evaluator& e) {  // 0x7DB0A0 -> 0x7DB1E0: VIS_InstanceColorSet
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR visual has no world host");
        const u32 rgba = e.popWord();
        const u32 handle = e.takeModifier();
        LyN::Objects::Modifier* selected = env->modifier(handle);

        if (handle && !selected) return LyN::Script::NativeResult::stop("SCR visual modifier is unresolved");

        // a null modifier passes; 0x7DB1E0 forwards to the instance colour's setter
        VIS_InstanceColorSet(selected ? selected->handle() : nullptr, rgba);
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::K3D
