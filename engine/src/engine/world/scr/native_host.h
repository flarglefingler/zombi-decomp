#pragma once

#include <memory>
#include <unordered_map>

#include "scr/evaluator.h"

namespace ai { class ClassRegistrator; }
namespace k3d { class MatAnimInstance; }
namespace obj { class GameObject; class Modifier; }
namespace wor { class Objects; }

namespace scr {

// The object and modifier half of ZOMBI.exe 0x6688B0. This accepts the actual SCR stock, not an
// ai::Trigger reflection view. Unregistered methods return -1 as the PC dispatcher does.
class WorldNativeHost final : public NativeHost {
public:
    explicit WorldNativeHost(wor::Objects& world) : world_(world) {}
    i32 callAINative(u32 object, std::string_view name, std::span<u8> stock) override;
    std::optional<u32> objectModifierGet(u32 object, u32 type, i32 index) override;
    std::optional<u32> worldModifierGetById(u32 type, i32 id) override;
    std::optional<u32> objectControlGet(u32 object) override;
    bool objectControlApplySet(u32 object, bool on) override;
    bool objectControlRenderSet(u32 object, bool on) override;
    std::optional<u32> objectCustomBitsGet(u32 object) override;
    bool objectCustomBitsSet(u32 object, u32 set, u32 clear) override;
    std::optional<u32> worldPauseIsActive(i32 level) override;
    bool modifierApplySet(u32 modifier, bool on) override;
    bool modifierRenderSet(u32 modifier, bool on) override;
    bool modifierFloatSet(u32 modifier, i32 param, i32 index, f32 value) override;
    std::optional<u32> materialAnimCreate(u32 modifier, i32 sub) override;
    bool materialAnimFloatSet(u32 instance, i32 level, i32 param, f32 value) override;
    bool materialAnimFloat4Set(u32 instance, i32 level, i32 param,
                               std::array<f32, 4> value) override;

    // The same dispatcher with an already-resolved object, for checks and object references.
    static i32 callOnObject(obj::GameObject& object, const ai::ClassRegistrator& classes,
                            std::string_view name, std::span<u8> stock);

private:
    struct Handle { u32 ownerSerial = 0; u32 worldType = 0; i32 worldId = -1;
                    obj::Modifier* pointer = nullptr; };
    obj::Modifier* modifier(u32 handle) const;
    u32 handle(obj::Modifier* modifier);
    wor::Objects& world_;
    u32 nextHandle_ = 2;
    std::unordered_map<u32, Handle> handles_;
    std::unordered_map<obj::Modifier*, u32> reverseHandles_;
    std::unordered_map<u32, std::weak_ptr<k3d::MatAnimInstance>> animHandles_;
    std::unordered_map<k3d::MatAnimInstance*, u32> reverseAnimHandles_;
};

}  // namespace scr
