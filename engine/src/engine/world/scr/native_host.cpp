#include "scr/native_host.h"

#include <cstdlib>
#include <cmath>
#include <cstring>

#include "abi/reflx.h"
#include "ai/class_registrator.h"
#include "ai/modifier.h"
#include "core/log.h"
#include "cam/view.h"
#include "cam/modifier.h"
#include "k3d/material_anim/material_anim.h"
#include "k3d/material_anim/material_anim_natives.h"
#include "k3d/visual/natives.h"
#include "obj/game_object.h"
#include "obj/modifier.h"
#include "obj/natives.h"
#include "wor/objects.h"
#include "str/system.h"
#include "snd/natives.h"
#include "vfx/modifier.h"
#include "vfx/natives.h"

namespace scr {
namespace {

// ZOMBI.exe 0x680C20, also the DLL's 0x1000B040. Use the engine's own copy of the hash so the
// SCR dispatcher does not link to the gamecode reflection implementation.
u32 methodHash(std::string_view name) {
    u32 hash = 0;
    for (const char c : name) {
        const u64 value = (u64(hash) * 61) ^ u64(i64(static_cast<signed char>(c)) - 32);
        hash = u32(value >> 32) ^ u32(value);
    }
    return hash;
}

}  // namespace

WorldNativeHost::WorldNativeHost(wor::Objects& world) : world_(world), curves_(world.library()) {}

bool WorldNativeHost::sectionInactive(u16 sector) const { return world_.sectorInactive(sector); }

std::optional<std::array<f32, 3>> WorldNativeHost::cameraVectorGet(i32 view, u32 opcode) {
    if (view < 0) return std::nullopt;
    const cam::View* selected = cam::view(size_t(view));
    if (!selected) return std::nullopt;
    // 0x64A280/0x64AA40/0x64A5A0 copy the viewport's X/Y/T columns.
    const i32 column = opcode == 0x1C8D0000 ? 0 : opcode == 0x1C8E0000 ? 1 :
                       opcode == 0x1C920000 ? 3 : -1;
    if (column < 0) return std::nullopt;
    return std::array<f32, 3>{selected->matrix.at(0, column), selected->matrix.at(1, column),
                              selected->matrix.at(2, column)};
}

std::optional<std::array<f32, 3>> WorldNativeHost::cameraProject(
    i32 view, std::array<f32, 3> position) {
    if (view < 0 || !cam::view(size_t(view))) return std::nullopt;
    const core::Vec3 world{position[0], position[1], position[2]};
    core::Vec3 projected{};
    cam::CAM_View3Dto2D(view, &world, &projected);  // 0x649DF0 -> 0x48C7A0
    return std::array<f32, 3>{projected.x, projected.y, projected.z};
}

i32 WorldNativeHost::textDisplay(std::u16string_view value, std::array<f32, 3> position,
                                 u32 viewport, u32 option) {
    return str::system().display(value, position, viewport, option);  // 0x517C30
}

void WorldNativeHost::textErase(i32 index) { str::system().erase(index); }  // 0x517540

void WorldNativeHost::textInsert(i32 index, i32 position, std::u16string_view value) {
    str::system().insert(index, position, value);  // 0x517690
}

std::optional<std::u16string_view> WorldNativeHost::textString(i32 index) const {
    return str::system().string(index);  // 0x517650
}

void WorldNativeHost::textSet3D(i32 index, u32 selected, u8 option) {
    obj::GameObject* target = selected ? object(selected) : nullptr;
    str::system().set3D(index, target ? target->zd_DebugSerialGet() : 0, option); // 0x6767A0
}

void WorldNativeHost::textSetOrder(i32 index, u8 order) {
    str::system().setOrder(index, order);  // 0x676930
}

std::optional<u32> WorldNativeHost::visualMaterialGet(u32 id) {
    obj::Modifier* selected = modifier(id);
    if (id && !selected) return std::nullopt;
    if (!selected || !k3d::VIS_MaterialGet(selected->handle())) return 0;
    const u32 token = nextHandle_;
    nextHandle_ += 2;
    textMaterialHandles_.emplace(token, id);
    return token;  // 0x7DB960 returns the visual's .mat pointer on PC.
}

bool WorldNativeHost::visualInstanceColorSet(u32 id, u32 rgba) {
    obj::Modifier* selected = modifier(id);
    if (id && !selected) return false;
    // 0x7DB0A0 -> 0x7DB1E0 accepts a null modifier and otherwise forwards
    // to the visual instance colour setter.
    k3d::VIS_InstanceColorSet(selected ? selected->handle() : nullptr, rgba);
    return true;
}

std::optional<i32> WorldNativeHost::textMaterialSet(u32 token) {
    const auto found = textMaterialHandles_.find(token);
    if (found == textMaterialHandles_.end()) return std::nullopt;
    obj::Modifier* selected = modifier(found->second);
    if (!selected) return std::nullopt;
    zd_MAT* mat = k3d::VIS_MaterialGet(selected->handle());
    if (!mat) return std::nullopt;
    const auto& submaterials = *reinterpret_cast<const std::vector<u32>*>(mat);
    return str::system().selectMaterial(mat, str::materialSources(world_.library(), submaterials));
}

obj::GameObject* WorldNativeHost::object(u32 keyOrHandle) {
    // A resolved SCR object reference is a pointer on PC. The world's 32-bit token retains
    // its live object serial, including copies that share a resource key (0x606D50); the
    // gamecode's raw-stock methods resolve the same words (wor::Objects::scrObject).
    const bool loaded = world_.loadedObject(keyOrHandle) != nullptr;
    obj::GameObject* result = world_.scrObject(keyOrHandle);
    if (result && !loaded && result->key() == keyOrHandle && std::getenv("ZD_SCR_TRACE"))
        LOG_INFO("SCR take-in %08X %s", keyOrHandle, world_.library().nameOf(keyOrHandle).c_str());
    return result;
}

std::optional<u32> WorldNativeHost::resolveObjectRef(u32 reference) {
    // 0x66E120 -> 0x606D50 returns null for a dead or absent reference. The DLL's
    // Exec_GetPlayerObject (0x102DF010) obtains OBJ_ObjRefGet; its 64-bit host wrapper
    // returns the object's serial to the SCR interpreter [I, T108].
    if (!reference) return 0;
    obj::GameObject* selected = world_.loadedObjectBySerial(reference);
    if (!selected) return 0;
    const u32 word = world_.scrObjectWord(selected);
    if (!word) return std::nullopt;
    return word;
}

std::optional<u32> WorldNativeHost::resolveModifierRef(u32 reference, u32 selectedObject) {
    // 0x66E140: bit 0 marks an encoded reference, bits 17..31 its component type,
    // bits 1..15 its ordinal, and bit 16 selects the main world rather than the
    // object in the SCR interpreter's +0x24008 slot (0x6FBD40).
    if (!(reference & 1u)) return reference;
    const u32 type = reference >> 17;
    const i32 ordinal = i32((reference & 0xffffu) >> 1);
    obj::Modifier* selected = nullptr;
    if (reference & 0x10000u) {
        // [I, T108] The host's combined world-modifier list represents the PC
        // main world at DAT_00D32724+0xC. The type/ordinal lookup itself is
        // 0x6A2980 -> 0x6A2B50.
        selected = world_.worldModifierByGlobalIndex(type, ordinal);
    } else {
        obj::GameObject* target = object(selectedObject);
        selected = target ? obj::Modifier::from(obj::OBJ_MDFGet(target, type, ordinal)) : nullptr;
    }
    return handle(selected);  // PC 0x6339A0 returns null for an absent component.
}

std::optional<u32> WorldNativeHost::soundPlay(u32 kit, u32 item, u32 owner, u32 flags) {
    // 0x80CDC0 registers 0x10000 + sound component 22 as SND_Play. Its script
    // wrapper 0x811C80 pops item, owner and flags, then calls native 0x811E80.
    obj::Modifier* selected = modifier(kit);
    if (kit && !selected) return std::nullopt;
    obj::GameObject* source = owner ? object(owner) : nullptr;
    if (owner && !source) return std::nullopt;
    return u32(snd::SND_Play(selected ? selected->handle() : nullptr, item, source, flags));
}

std::optional<f32> WorldNativeHost::floatCurve(u32 curve, f32 x) {
    // 0x64FB60 returns zero for a null curve; the world resolved a non-null
    // .crv reference before passing the native its pointer.
    if (!curve) return 0.0f;
    const k3d::Curve* loaded = curves_.get(curve);
    return loaded ? std::optional<f32>(loaded->evaluate(x)) : std::nullopt;
}

std::optional<u32> WorldNativeHost::colorCurve(u32 curve, f32 x) {
    // 0x64F080 returns zero for null and delegates to 0xB61C40 otherwise.
    if (!curve) return 0;
    const k3d::Curve* loaded = curves_.get(curve);
    return loaded ? std::optional<u32>(loaded->evaluateColor(x)) : std::nullopt;
}

bool WorldNativeHost::floatCurveMarkerSet(u32 curve, f32 marker) {
    // 0x64F790 stores the marker at +0x1C and sets bit 4 in the same shared curve.
    if (!curve) return true;
    k3d::Curve* loaded = curves_.getMutable(curve);
    if (!loaded) return false;
    loaded->marker = marker;
    loaded->flags |= 4;
    return true;
}

std::optional<f32> WorldNativeHost::floatCurveBound(u32 curve, u32 opcode) {
    // 0x64F920/0x64F9A0/0x64F820/0x64F8A0 read four floats
    // at curve +0/+8/+4/+C respectively; null returns zero.
    if (!curve) return 0.0f;
    const k3d::Curve* loaded = curves_.get(curve);
    if (!loaded) return std::nullopt;
    switch (opcode) {
        case 0x20270000: return loaded->minX;
        case 0x20280000: return loaded->minY;
        case 0x20290000: return loaded->maxX;
        case 0x202A0000: return loaded->maxY;
        default: return std::nullopt;
    }
}

i32 WorldNativeHost::callAINative(u32 object, std::string_view name, std::span<u8> stock) {
    // 0x6688B0 receives the selected SCR object context. The PC has already loaded the level's
    // objects; this host takes a placed object in on demand (T22) before searching class 69.
    obj::GameObject* target = this->object(object);
    const i32 result = target ? callOnObject(*target, world_.classes(), name, stock) : -1;
    if (std::getenv("ZD_SCR_TRACE")) {
        if (name == "Test_ActorPivotInBV") {
            u32 zone = 0;
            if (stock.size() >= 0x2C) std::memcpy(&zone, stock.data() + 0x28, 4);
            LOG_INFO("SCR AI %08X %.*s zone %08X -> %d", object, int(name.size()), name.data(), zone, result);
        } else {
            LOG_INFO("SCR AI %08X %.*s -> %d", object, int(name.size()), name.data(), result);
        }
    }
    return result;
}

u32 WorldNativeHost::handle(obj::Modifier* modifier) {
    if (!modifier) return 0;
    if (const auto found = reverseHandles_.find(modifier); found != reverseHandles_.end())
        return found->second;
    // The PC stores an even pointer. The bytecode is 32-bit, so a 64-bit host keeps an
    // even stable ID and maps it back at the native boundary (T108).
    const u32 id = nextHandle_;
    nextHandle_ += 2;
    handles_.emplace(id, Handle{modifier->owner() ? modifier->owner()->zd_serial : 0,
                                modifier->type(), modifier->id(), modifier});
    reverseHandles_.emplace(modifier, id);
    return id;
}

obj::Modifier* WorldNativeHost::modifier(u32 id) const {
    if (!id) return nullptr;
    const auto found = handles_.find(id);
    if (found == handles_.end()) return nullptr;
    if (!found->second.ownerSerial) {
        return world_.worldModifierAlive(found->second.pointer) ? found->second.pointer : nullptr;
    }
    obj::GameObject* owner = world_.loadedObjectBySerial(found->second.ownerSerial);
    if (!owner) return nullptr;
    for (const auto& item : owner->modifiers())
        if (item.get() == found->second.pointer) return item.get();
    return nullptr;
}

std::optional<u32> WorldNativeHost::objectModifierGet(u32 object, u32 type, i32 index) {
    obj::GameObject* target = this->object(object);
    // 0x754610 -> OBJ_MDFGet returns null if the object or requested modifier is absent.
    zd_MDF* found = target ? obj::OBJ_MDFGet(target, type, index) : nullptr;
    return handle(obj::Modifier::from(found));
}

std::optional<u32> WorldNativeHost::worldModifierGetById(u32 type, i32 id) {
    // 0x755890 -> 0x6CC350: last matching world's own modifier.
    return handle(world_.worldModifierById(type & 0xFFFFu, id));
}

std::optional<u32> WorldNativeHost::scriptModifierMe() {
    return scriptModifier_ && world_.worldModifierAlive(scriptModifier_)
               ? std::optional<u32>(handle(scriptModifier_)) : std::nullopt;
}

std::optional<u32> WorldNativeHost::worldScriptModifierGet(u32 script, u32 type, i32 index) {
    // 0x755780 checks bit 0x40 on its selected SCR world modifier, then
    // 0x6A2980 indexes that modifier's owning world by type and ordinal.
    obj::Modifier* source = modifier(script);
    if (!source || source != scriptModifier_) return std::nullopt;
    return handle(world_.worldModifierByIndex(source->objectKey(), type & 0xFFFFu, index));
}

std::optional<u32> WorldNativeHost::objectControlGet(u32 object) {
    obj::GameObject* target = this->object(object);
    return target ? std::optional<u32>(target->control) : std::nullopt;
}

bool WorldNativeHost::objectControlApplySet(u32 object, bool on) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    obj::OBJ_ControlApplySet(target, on);
    return true;
}

bool WorldNativeHost::objectControlRenderSet(u32 object, bool on) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    obj::OBJ_ControlRenderSet(target, on);
    return true;
}

bool WorldNativeHost::objectRotateGlobalZ(u32 object, f32 angle) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    // 0x6D1430 -> 0x6D14C0 -> 0x6D1500 -> 0x6D7C00 rotates the world X/Y
    // coordinates of each basis vector; it leaves translation unchanged.
    const f32 c = std::cos(angle), s = std::sin(angle);
    core::Mat4 matrix = target->matrix;
    for (int axis = 0; axis < 3; ++axis) {
        const f32 x = matrix.at(0, axis), y = matrix.at(1, axis);
        matrix.at(0, axis) = x * c - y * s;
        matrix.at(1, axis) = x * s + y * c;
    }
    target->zd_MatrixSetM44(&matrix);
    return true;
}

bool WorldNativeHost::objectRotateLocal(u32 selected, u32 axis, f32 angle) {
    obj::GameObject* target = object(selected);
    if (!target || axis > 2) return false;
    // 0x6D1790/0x6D1930 -> 0x6D1A00 applies the rotation to the object's
    // local basis. 0x6D7D30 mixes Y/Z for X, 0x6D7E60 X/Z for Y,
    // and 0x6D7F90 X/Y for Z.
    core::Mat4 matrix = target->matrix;
    const f32 c = std::cos(angle), s = std::sin(angle);
    if (axis == 1) {
        for (int row = 0; row < 3; ++row) {
            const f32 first = matrix.at(row, 0), second = matrix.at(row, 2);
            matrix.at(row, 0) = first * c - second * s;
            matrix.at(row, 2) = second * c + first * s;
        }
        target->zd_MatrixSetM44(&matrix);
        return true;
    }
    const int a = axis == 0 ? 1 : 0, b = axis == 0 ? 2 : 1;
    for (int row = 0; row < 3; ++row) {
        const f32 first = matrix.at(row, a), second = matrix.at(row, b);
        matrix.at(row, a) = first * c + second * s;
        matrix.at(row, b) = second * c - first * s;
    }
    target->zd_MatrixSetM44(&matrix);
    return true;
}

bool WorldNativeHost::objectRejoin(u32 selected, u32 target, bool orient) {
    obj::GameObject* destination = object(selected);
    obj::GameObject* source = object(target);
    if (!destination || !source) return false;
    // 0x6D0C20 passes the target's transform to 0x62F880; 0x6D0C70
    // passes only its translation to zd_OBJ_SetPosition.
    if (orient) destination->zd_MatrixSetM44(&source->matrix);
    else {
        const core::Vec3 position = source->zd_PosGet();
        destination->zd_PosSet(&position);
    }
    return true;
}

std::optional<f32> WorldNativeHost::objectDistance(u32 selected, u32 target) {
    obj::GameObject* a = object(selected);
    obj::GameObject* b = object(target);
    if (!a || !b) return std::nullopt;
    // 0x6CDFD0 subtracts the two transform translations, then 0x478EA0's
    // squared length and scalar square root.
    const core::Vec3 pa = a->zd_PosGet(), pb = b->zd_PosGet();
    const f32 x = pa.x - pb.x, y = pa.y - pb.y, z = pa.z - pb.z;
    return std::sqrt((x * x + y * y) + z * z);
}

std::optional<u32> WorldNativeHost::objectDuplicate(
    u32 selected, std::optional<std::array<f32, 3>> position) {
    obj::GameObject* source = object(selected);
    if (!source) return std::nullopt;
    // 0x6CE090 -> 0x6CE3F0 duplicates at the model's transform; 0x6CE260
    // -> 0x6CE340 replaces its translation before making the copy.
    zd_OBJ* copy = nullptr;
    if (position) {
        const core::Vec3 pos{(*position)[0], (*position)[1], (*position)[2]};
        copy = obj::OBJ_DuplicatePosSet(source, &pos);
    } else copy = obj::OBJ_Duplicate(source);
    if (!copy) return 0;
    return resolveObjectRef(copy->zd_DebugSerialGet());
}

bool WorldNativeHost::objectDestroyRequest(u32 selected) {
    obj::GameObject* target = object(selected);
    if (!target) return false;
    obj::OBJ_DestroyRequest(target);  // 0x6CDDC0 -> 0x6CDCF0
    return true;
}

bool WorldNativeHost::objectResurrect(u32 selected) {
    obj::GameObject* target = object(selected);
    if (!target) return false;
    // 0x6D0F30 sets control +0x14 bits 0x8 and 0x20, invoking the
    // corresponding apply and render refreshes only when each bit was off.
    if (!(target->control & obj::GameObject::kControlApply)) target->zd_ControlApplySet(true);
    if (!(target->control & obj::GameObject::kControlRender)) target->zd_ControlRenderSet(true);
    return true;
}

bool WorldNativeHost::cameraFocalSet(i32 view, f32 focal) {
    if (view < 0 || !cam::view(size_t(view))) return false;
    cam::CAM_ViewFocalSet(view, focal);  // 0x64A190
    return true;
}

bool WorldNativeHost::cameraViewSet(i32 view, u32 selected) {
    // 0x64A940 -> 0x64A9A0: camera MDF vt+0x3C (0x767AE0) first refreshes
    // its view block from its owner (0x4B5B40), then 0x4B5A30 copies that
    // block, clamped focal, ratio and flag bit 0 into the target view.
    if (view < 0) return false;
    cam::View* target = cam::viewMutable(size_t(view));
    auto* camera = dynamic_cast<cam::Modifier*>(modifier(selected));
    if (!target || !camera || !camera->owner()) return false;
    cam::CAM_ViewMatrixSet(view, camera->owner());
    cam::CAM_ViewFocalSet(view, camera->focal());
    target->cameraRatio = camera->ratio();
    target->cameraFlags = (target->cameraFlags & ~1u) | (camera->cameraFlags() & 1u);
    return true;
}

std::optional<std::array<f32, 3>> WorldNativeHost::objectVectorGet(u32 object, u32 opcode) {
    obj::GameObject* target = this->object(object);
    if (!target) return std::nullopt;
    core::Vec3 value{};
    switch (opcode) {
        case 0x189CFFFF: obj::OBJ_PosGet(target, &value); break;        // 0x6D04B0 -> 0x6D0510
        case 0x189DFFFF: obj::OBJ_PosInitGet(target, &value); break;    // 0x6D0560
        case 0x18A3FFFF: obj::OBJ_SightGet(target, &value); break;      // 0x6D3070
        case 0x18A4FFFF: value = target->zd_BankingGet(); break;       // 0x6CD010
        case 0x18A2FFFF: value = {target->matrix.at(0, 0), target->matrix.at(1, 0),
                                   target->matrix.at(2, 0)}; break;  // 0x6CEAF0
        default: return std::nullopt;
    }
    return std::array<f32, 3>{value.x, value.y, value.z};
}

bool WorldNativeHost::objectPosSet(u32 object, std::array<f32, 3> position) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    const core::Vec3 value{position[0], position[1], position[2]};
    target->zd_PosSet(&value);  // 0x6D05F0 -> 0x6D0A50 -> 0x710F40
    return true;
}

bool WorldNativeHost::objectPosSetCut(u32 object, std::array<f32, 3> position) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    const core::Vec3 value{position[0], position[1], position[2]};
    obj::OBJ_PosSetCut(target, &value);  // 0x6D06A0 -> 0x6D0730
    return true;
}

bool WorldNativeHost::objectSightSet(u32 object, std::array<f32, 3> sight,
                                     std::array<f32, 3> banking) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    const core::Vec3 y{sight[0], sight[1], sight[2]};
    const core::Vec3 z{banking[0], banking[1], banking[2]};
    target->zd_SightBankingSet(&y, &z);  // 0x6D31B0 -> 0x6D3270 -> 0xB63050
    return true;
}

bool WorldNativeHost::objectAxesSet(u32 object, u32 opcode, std::array<f32, 3> first,
                                     std::array<f32, 3> second) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    const core::Vec3 a{first[0], first[1], first[2]};
    const core::Vec3 b{second[0], second[1], second[2]};
    if (opcode == 0x18A8FFFF) target->zd_XAxisBankingSet(&a, &b);  // 0x6CEC90 -> 0xB62F00
    else if (opcode == 0x18AAFFFF) obj::OBJ_BankingSet(target, &a, &b); // 0x6CD210
    else return false;
    return true;
}

std::optional<u32> WorldNativeHost::objectCustomBitsGet(u32 object) {
    obj::GameObject* target = this->object(object);
    return target ? std::optional<u32>(u32(obj::OBJ_CustomBitsGet(target))) : std::nullopt;
}

bool WorldNativeHost::objectCustomBitsSet(u32 object, u32 set, u32 clear) {
    obj::GameObject* target = this->object(object);
    if (!target) return false;
    obj::OBJ_CustomBitsSet(target, set, clear);
    return true;
}

std::optional<u32> WorldNativeHost::worldPauseIsActive(i32 level) {
    // 0x6B3160: only levels 0 and 1 read the world's pause bits.
    return (level == 0 || level == 1) && world_.paused(level) ? 1u : 0u;
}

bool WorldNativeHost::modifierApplySet(u32 id, bool on) {
    if (id && !modifier(id)) return false;
    obj::MDF_ControlApplySet(modifier(id) ? modifier(id)->handle() : nullptr, on);
    return true;
}

bool WorldNativeHost::modifierRenderSet(u32 id, bool on) {
    if (id && !modifier(id)) return false;
    obj::MDF_ControlRenderSet(modifier(id) ? modifier(id)->handle() : nullptr, on);
    return true;
}

bool WorldNativeHost::modifierFloatSet(u32 id, i32 param, i32 index, f32 value) {
    if (id && !modifier(id)) return false;
    obj::MDF_Setf(modifier(id) ? modifier(id)->handle() : nullptr, param, index, value);
    return true;
}

bool WorldNativeHost::modifierVectorSet(u32 id, i32 param, i32 index,
                                        std::array<f32, 3> value) {
    obj::Modifier* selected = modifier(id);
    if (!selected) return false;  // 0x7545E0 dereferences its selected modifier.
    const core::Vec3 vector{value[0], value[1], value[2]};
    return selected->zd_Setv(u64(u32(param)) | (u64(u32(index)) << 16), vector);
}

std::optional<u32> WorldNativeHost::modifierIntGet(u32 id, i32 param, i32 index) {
    obj::Modifier* selected = modifier(id);
    if (id && !selected) return std::nullopt;
    const i64 value = obj::MDF_Geti(selected ? selected->handle() : nullptr, param, index);
    if (selected && selected->type() == vfx::kComponent &&
        (param == 0x33 || param == 0x34 || param == 0x35)) {
        // 0x7ECAB0 returns a 32-bit sub-FX pointer. The SCR word needs a host token,
        // validated against the live PAR modifier when PAR_SubFX_Seti consumes it.
        auto* emitter = reinterpret_cast<vfx::Emitter*>(static_cast<intptr_t>(value));
        if (!emitter) return 0;
        if (auto found = reverseSubFxHandles_.find(emitter); found != reverseSubFxHandles_.end())
            return found->second;
        const u32 token = nextHandle_;
        nextHandle_ += 2;
        subFxHandles_.emplace(token, SubFxHandle{id, emitter});
        reverseSubFxHandles_.emplace(emitter, token);
        return token;
    }
    return u32(value);
}

bool WorldNativeHost::particleSubFxIntSet(u32 token, i32 param, i32 index, i32 value) {
    // 0x7EE6F0 pops four addresses; 0x7EE810 treats a null sub-FX as a no-op.
    if (!token) return true;
    const auto found = subFxHandles_.find(token);
    if (found == subFxHandles_.end()) return false;
    auto* selected = dynamic_cast<vfx::Modifier*>(modifier(found->second.modifier));
    if (!selected || !selected->system()) return false;
    for (vfx::Emitter& emitter : selected->system()->emitters) {
        if (&emitter == found->second.emitter) {
            vfx::subFxSeti(emitter, u32(param), index, value);  // 0x84A950
            return true;
        }
    }
    return false;
}

bool WorldNativeHost::particleResetOldMatrix(u32 id) {
    auto* selected = dynamic_cast<vfx::Modifier*>(modifier(id));
    if (!selected) return false;
    selected->resetOldMatrix();
    return true;
}

namespace {
// ZOMBI.exe DAT_00DA7338 is the SCR_MainActorGet/Set/Clear pointer array.
// No call to Set or Clear is reachable from the shipped DLL or EXE outside
// their unused script wrappers, so its zero-initialised slots stay empty.
std::array<u32, 4> g_scrMainActors{};
}

void mainActorsClear() { g_scrMainActors = {}; }

std::optional<u32> WorldNativeHost::mainActorGet(i32 slot) {
    if (slot < 0 || size_t(slot) >= g_scrMainActors.size()) return std::nullopt;
    return g_scrMainActors[size_t(slot)];
}

bool WorldNativeHost::mainActorSet(i32 slot, u32 actor) {
    if (slot < 0 || size_t(slot) >= g_scrMainActors.size()) return false;
    g_scrMainActors[size_t(slot)] = actor;
    return true;
}

bool WorldNativeHost::modifierIntSet(u32 id, i32 param, i32 index, i32 value) {
    obj::Modifier* selected = modifier(id);
    if (id && !selected) return false;
    obj::MDF_Seti(selected ? selected->handle() : nullptr, param, index, value);
    return true;
}

std::optional<u32> WorldNativeHost::materialAnimCreate(u32 id, i32 sub) {
    obj::Modifier* selected = modifier(id);
    if (id && !selected) return std::nullopt;
    const i64 value = k3d::MATANIM_CreateInstanceAnim(selected ? selected->handle() : nullptr, sub);
    if (!value) return 0;
    auto* instance = reinterpret_cast<k3d::MatAnimInstance*>(value);
    if (const auto old = reverseAnimHandles_.find(instance); old != reverseAnimHandles_.end()) {
        const auto live = animHandles_.at(old->second).lock();
        if (live && live.get() == instance) return old->second;
    }
    const u32 handleId = nextHandle_;
    nextHandle_ += 2;
    animHandles_[handleId] = instance->shared_from_this();
    reverseAnimHandles_[instance] = handleId;
    return handleId;
}

bool WorldNativeHost::materialAnimFloatSet(u32 id, i32 level, i32 param, f32 value) {
    if (!id) return true;  // 0x7D6E30 returns without an instance.
    const auto found = animHandles_.find(id);
    if (found == animHandles_.end()) return false;
    const auto instance = found->second.lock();
    if (!instance) return false;
    k3d::MATANIM_SetFloat(reinterpret_cast<i64>(instance.get()), level, param, value);
    return true;
}

bool WorldNativeHost::materialAnimFloat4Set(u32 id, i32 level, i32 param,
                                             std::array<f32, 4> value) {
    if (!id) return true;  // 0x7D6C20 returns without an instance.
    const auto found = animHandles_.find(id);
    if (found == animHandles_.end()) return false;
    const auto instance = found->second.lock();
    if (!instance) return false;
    k3d::MATANIM_SetFloat4(reinterpret_cast<i64>(instance.get()), level, param,
                           value[0], value[1], value[2], value[3]);
    return true;
}

i32 WorldNativeHost::callOnObject(obj::GameObject& object, const ai::ClassRegistrator& classes,
                                  std::string_view name, std::span<u8> stock) {
    if (stock.size() != 0x8c) return -1;
    const u32 operation = methodHash(name);
    for (const auto& item : object.modifiers()) {
        if (item->type() != ai::kComponent) continue;
        const auto* modifier = dynamic_cast<const ai::Modifier*>(item.get());
        if (!modifier || !modifier->model()) continue;
        const u32 classHash = methodHash(modifier->component().className);
        const reflx::zd_Method* method = classes.method(classHash, operation);
        if (!method || !method->function) continue;
        const reflx::zd_MethodParams params{stock.data(), 0x8c, 0xA423B612u, false};
        return method->function(modifier->model(), &params);
    }
    return -1;
}

}  // namespace scr
