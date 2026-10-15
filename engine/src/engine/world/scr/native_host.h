#pragma once

#include <memory>
#include <unordered_map>

#include "ai/curves.h"
#include "scr/evaluator.h"

namespace ai { class ClassRegistrator; }
namespace k3d { class MatAnimInstance; }
namespace obj { class GameObject; class Modifier; }
namespace wor { class Objects; }
namespace vfx { struct Emitter; }

namespace scr {

// The four SCR_MainActor slots (DAT_00DA7338..0xDA7344) zeroed, as the world's SCR reinit
// (0x618D10) does
void mainActorsClear();

// The object and modifier half of ZOMBI.exe 0x6688B0. This accepts the actual SCR stock, not an
// ai::Trigger reflection view. Unregistered methods return -1 as the PC dispatcher does.
class WorldNativeHost final : public NativeHost {
public:
    explicit WorldNativeHost(wor::Objects& world);
    i32 callAINative(u32 object, std::string_view name, std::span<u8> stock) override;
    std::optional<f32> floatCurve(u32 curve, f32 x) override;
    std::optional<u32> colorCurve(u32 curve, f32 x) override;
    bool floatCurveMarkerSet(u32 curve, f32 marker) override;
    std::optional<f32> floatCurveBound(u32 curve, u32 opcode) override;
    std::optional<std::array<f32, 3>> cameraVectorGet(i32 view, u32 opcode) override;
    std::optional<std::array<f32, 3>> cameraProject(i32 view,
                                                     std::array<f32, 3> position) override;
    i32 textDisplay(std::u16string_view value, std::array<f32, 3> position,
                    u32 viewport, u32 option) override;
    void textErase(i32 index) override;
    void textInsert(i32 index, i32 position, std::u16string_view value) override;
    std::optional<std::u16string_view> textString(i32 index) const override;
    void textSet3D(i32 index, u32 object, u8 option) override;
    void textSetOrder(i32 index, u8 order) override;
    std::optional<u32> visualMaterialGet(u32 modifier) override;
    bool visualInstanceColorSet(u32 modifier, u32 rgba) override;
    std::optional<i32> textMaterialSet(u32 material) override;
    std::optional<u32> objectModifierGet(u32 object, u32 type, i32 index) override;
    std::optional<u32> resolveObjectRef(u32 reference) override;
    std::optional<u32> resolveModifierRef(u32 reference, u32 selectedObject) override;
    std::optional<u32> soundPlay(u32 modifier, u32 item, u32 owner, u32 flags) override;
    std::optional<u32> worldModifierGetById(u32 type, i32 id) override;
    void setScriptModifier(obj::Modifier* modifier) { scriptModifier_ = modifier; }
    bool sectionInactive(u16 sector) const;
    std::optional<u32> scriptModifierMe() override;
    std::vector<u8>* scriptGlobals(u32 modifier) override;
    std::optional<u32> worldScriptModifierGet(u32 script, u32 type, i32 index) override;
    std::optional<u32> objectControlGet(u32 object) override;
    bool objectControlApplySet(u32 object, bool on) override;
    bool objectControlRenderSet(u32 object, bool on) override;
    bool objectRotateGlobal(u32 object, std::array<f32, 3> angles) override;
    bool objectRotateLocal(u32 object, std::array<f32, 3> angles) override;
    bool objectRejoin(u32 object, u32 target, bool orient) override;
    std::optional<f32> objectDistance(u32 object, u32 target) override;
    std::optional<u32> objectDuplicate(u32 object,
                                       std::optional<std::array<f32, 3>> position) override;
    bool objectDestroyRequest(u32 object) override;
    bool objectResurrect(u32 object) override;
    bool cameraFocalSet(i32 view, f32 focal) override;
    bool cameraViewSet(i32 view, u32 modifier) override;
    std::optional<std::array<f32, 3>> objectVectorGet(u32 object, u32 opcode) override;
    bool objectPosSet(u32 object, std::array<f32, 3> position) override;
    bool objectPosSetCut(u32 object, std::array<f32, 3> position) override;
    bool objectSightSet(u32 object, std::array<f32, 3> sight,
                        std::array<f32, 3> banking) override;
    bool objectAxesSet(u32 object, u32 opcode, std::array<f32, 3> first,
                       std::array<f32, 3> second) override;
    std::optional<u32> objectCustomBitsGet(u32 object) override;
    bool objectCustomBitsSet(u32 object, u32 set, u32 clear) override;
    std::optional<u32> worldPauseIsActive(i32 level) override;
    bool modifierApplySet(u32 modifier, bool on) override;
    bool modifierRenderSet(u32 modifier, bool on) override;
    bool modifierFloatSet(u32 modifier, i32 param, i32 index, f32 value) override;
    bool modifierVectorSet(u32 modifier, i32 param, i32 index,
                           std::array<f32, 3> value) override;
    std::optional<u32> modifierIntGet(u32 modifier, i32 param, i32 index) override;
    bool particleSubFxIntSet(u32 subFx, i32 param, i32 index, i32 value) override;
    bool particleResetOldMatrix(u32 modifier) override;
    std::optional<u32> mainActorGet(i32 slot) override;
    bool mainActorSet(i32 slot, u32 actor) override;
    bool modifierIntSet(u32 modifier, i32 param, i32 index, i32 value) override;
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
    obj::GameObject* object(u32 keyOrHandle);
    wor::Objects& world_;
    ai::Curves curves_;
    obj::Modifier* scriptModifier_ = nullptr;
    u32 nextHandle_ = 2;
    std::unordered_map<u32, Handle> handles_;
    std::unordered_map<obj::Modifier*, u32> reverseHandles_;
    std::unordered_map<u32, std::weak_ptr<k3d::MatAnimInstance>> animHandles_;
    std::unordered_map<k3d::MatAnimInstance*, u32> reverseAnimHandles_;
    std::unordered_map<u32, u32> textMaterialHandles_;  // STR's .mat token -> visual modifier handle
    struct SubFxHandle { u32 modifier = 0; vfx::Emitter* emitter = nullptr; };
    std::unordered_map<u32, SubFxHandle> subFxHandles_;
    std::unordered_map<vfx::Emitter*, u32> reverseSubFxHandles_;
};

}  // namespace scr
