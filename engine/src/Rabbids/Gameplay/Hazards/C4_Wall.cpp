#include "Rabbids/Gameplay/Hazards/C4_Wall.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {
namespace {

// The modifier classes OBJ_MDFGet / OBJ_MdfCountGetByType are asked for (Abi/AiFunctionTable.h)
constexpr i64 kVisualModifier = 3;      // the visual (its meshes and materials)
constexpr i64 kMotionModifier = 0x44;  // the MOTION modifier: with kModifierClass14, the collision classes (0x10183C90)
constexpr i64 kModifierClass14 = 0x14;  // [I] the other collision class stateApply switches (0x10183C90)
constexpr i64 kModifierClass51 = 0x51;  // [I] the class stateApply applies with the blocker (0x10183C90)

// MATANIM_GetInt / MATANIM_SetInt parameters (0x499D00, 0x499850)
constexpr i64 kMaterialLayerCount = 0x10000002;  // MATANIM_GetInt: how many layers the instance has
constexpr i64 kMaterialLayerEnable = 0x10000001;  // MATANIM_SetInt: a layer on or off

// The charge's quest item in the inventory (0x101841E0, 0x10184240)
constexpr i32 kChargeInventoryType = 0x200;

// The failure text the prompt shows without a charge (0x10184350): its ranks in the menu bank
constexpr i32 kFailureTextRank = 5;  // [I] the text's rank (StringStruct txtRank)
constexpr i32 kFailureTextDisplayRank = 0x9A;  // [I] the text's display rank (StringStruct txdRank)
constexpr f32 kFailureTextSeconds = 1.5f;  // how long timedTextShow keeps it (0x101841E0)

// The sound items of the charge's kit (0x10184240, 0x10184500)
constexpr i32 kSoundPlant = 1;  // the charge planted
constexpr i32 kSoundBeep = 3;  // the countdown's beep
constexpr i32 kSoundFinalBeep = 4;  // the last second's beep

// The countdown's beeps (0x10184500): the interval between two, then the light's time on
constexpr f32 kBeepIntervalSlow = 0.5f;  // first half of the countdown
constexpr f32 kBeepIntervalFast = 0.2f;  // second half
constexpr f32 kBeepLightOnTime = 0.1f;  // the light goes off after this

// 0x10011010: one layer of one submaterial on a visual, through its instance animation.
void layerSet(OBJ* object, i32 layer, bool on) {
    const auto& functions = *g_AIFunctionTable;
    MDF* visual = functions.OBJ_MDFGet(object, kVisualModifier, 0);
    if (!visual) return;
    if (functions.MAT_SubCountGet(functions.VIS_MaterialGet(visual)) <= 0) return;
    const i64 instance = functions.MATANIM_CreateInstanceAnim(visual, 0);
    if (layer < functions.MATANIM_GetInt(instance, 0, kMaterialLayerCount))
        functions.MATANIM_SetInt(instance, layer, kMaterialLayerEnable, on);
}

void visualSet(OBJ* object, i32 rank, bool on) {
    if (MDF* visual = g_AIFunctionTable->OBJ_MDFGet(object, kVisualModifier, rank))
        g_AIFunctionTable->MDF_ControlRenderSet(visual, on);
}

}  // namespace

C4_Wall::C4_Wall(const reflx::View& values) : m_interactiveCallback(values.structField("m_interactiveCallback")) {
    // 0x10183AC0 / 0x10184830
    const Tuning tuning(values, kClassName);
    timeBeforeExplosion_ = tuning.readFloat("m_TimeBeforeExplosion");
    explosionTemplate_ = tuning.readKey("m_ZoneEffectExplosionObj");
    chargeTemplate_ = tuning.readKey("m_C4Obj_Template");
}

OBJ* C4_Wall::charge() const { return charge_ ? g_AIFunctionTable->SCR_ObjRefResolve(charge_) : nullptr; }

void C4_Wall::init() {
    // 0x10184350: restore before configuring the interaction.
    DRCManager* drcManager = DRCManager::instance();
    inventory_ = drcManager ? drcManager->inventory() : nullptr;
    scanner_ = instanceOf<ScannerPickable>(object);
    Universe* universe = Universe::instance();
    stateApply(universe && universe->saves().c4Exploded(object->saveKeyGet()));

    m_interactiveCallback.objectSet(object, modifier);
    m_interactiveCallback.reset();
    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    m_interactiveCallback.beginCheckSet([this](Player* player) { return beginCheck(player); });
    m_interactiveCallback.activationSet([this] { activate(); });
    m_interactiveCallback.baseSet(object->posGet(), object->sightGet());
    m_interactiveCallback.pointHeightSet(0);
    m_interactiveCallback.enable(false);
    syncRetry_ = 0;
    finalBeep_ = false;
    sounds_.init(object);

    const PlayerManager* players = PlayerManager::instance();
    failureText_.owner = players ? players->localizationMenuBank() : 0;
    failureText_.txtRank = kFailureTextRank;
    failureText_.txdRank = kFailureTextDisplayRank;
    failureText_.subRank = 0;
}

bool C4_Wall::beginCheck(Player* player) {
    // 0x101841E0: an analysed blocker offers a prompt even without a charge.
    if (inventory_ && inventory_->countOf(kChargeInventoryType) > 0) return true;
    m_interactiveCallback.userSet(player);
    m_interactiveCallback.timedTextShow(failureText_, kFailureTextSeconds);
    m_interactiveCallback.userSet(nullptr);

    return false;
}

void C4_Wall::activate() {
    if (!available_) return;
    if (CoopLink::guest()) {
        coopSend(Sync::Plant);
        return;
    }
    arm(true);
    if (CoopLink::host()) coopSend(Sync::Plant);
}

void C4_Wall::coopReceive(Sync action, f32 remaining, u8 from) {
    if (CoopLink::host()) {
        if (action == Sync::Plant && available_ && inventory_ && inventory_->countOf(kChargeInventoryType) > 0)
            activate();
        else if (action == Sync::Query || action == Sync::Plant)
            coopSend(exploded_ ? Sync::Open : available_ ? Sync::Intact : Sync::Armed, from);
        return;
    }

    // Only the live plant spends a shared charge. A join snapshot already
    // contains the host's inventory and must not spend it again.
    if (!CoopLink::guest() || from != coop::kHostPlayerId || exploded_) return;
    if (action == Sync::Open) {
        openWall();
    } else if (action == Sync::Intact && available_) {
        syncRetry_ = -1;
    } else if ((action == Sync::Plant || action == Sync::Armed) && remaining > 0 && remaining <= timeBeforeExplosion_) {
        if (available_) arm(action == Sync::Plant);
        countdown_ = remaining;
        syncRetry_ = remaining + 1.0f;
    }
}

void C4_Wall::openWall() {
    if (Universe* universe = Universe::instance()) universe->saves().c4Write(object->saveKeyGet(), true);
    m_interactiveCallback.enable(false);
    m_interactiveCallback.promptOff();
    stateApply(true);
}

void C4_Wall::arm(bool spend) {
    // 0x10184240: normal material replaces the ghost, then take the quest item.
    if (OBJ* chargeInstance = charge()) {
        layerSet(chargeInstance, 0, true);
        layerSet(chargeInstance, 1, false);
    }

    if (spend && inventory_ && inventory_->countOf(kChargeInventoryType) > 0) inventory_->take(kChargeInventoryType, 1);
    m_interactiveCallback.promptOff();
    countdown_ = timeBeforeExplosion_;
    available_ = false;
    sounds_.playItem(kSoundPlant, false, object, 0, false, -1);
    if (MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(object)) {
        g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, true);
        OBJ* model = g_ai_EngineInterface->objectGet(explosionTemplate_);
        if (const Effect_Zone* effect = model ? instanceOf<Effect_Zone>(model) : nullptr)
            danger->radiusFromCurve(effect->playerDamageCurve());
        danger->alertSet(true);
    }
}

void C4_Wall::stateApply(bool exploded) {
    // 0x10183C90: both meshes belong to the blocker; all collision modifiers switch together.
    const auto& functions = *g_AIFunctionTable;
    object->controlRenderSet(true);
    visualSet(object, 0, !exploded);
    visualSet(object, 1, exploded);
    if (MDF* blockerModifier = functions.OBJ_MDFGet(object, kModifierClass51, 0))
        functions.MDF_ControlApplySet(blockerModifier, !exploded);
    for (i64 type : {kModifierClass14, kMotionModifier}) {
        const i64 count = functions.OBJ_MdfCountGetByType(object, type);
        for (i64 rank = 0; rank < count; ++rank)
            functions.MDF_ControlApplySet(functions.OBJ_MDFGet(object, type, rank), !exploded);
    }

    if (MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(object)) {
        functions.MDF_ControlApplySet(danger->modifier, false);
        danger->goneSet();
    }

    countdown_ = -1;
    exploded_ = exploded;
    available_ = !exploded;

    if (!exploded && !charge()) {
        if (OBJ* model = g_ai_EngineInterface->objectGet(chargeTemplate_)) {
            OBJ* chargeCopy = functions.OBJ_Duplicate(model);
            Gear::Mat4 matrix;
            object->matrixGetM44(&matrix);
            chargeCopy->matrixSetM44(&matrix);
            charge_ = functions.OBJ_ObjRefGet(chargeCopy);
        }
    }

    if (OBJ* chargeInstance = charge()) {
        chargeInstance->controlApplySet(!exploded);
        chargeInstance->controlRenderSet(!exploded);
        if (exploded) {
            functions.OBJ_DestroyRequest(chargeInstance);
        } else {
            layerSet(chargeInstance, 0, false);
            layerSet(chargeInstance, 1, true);
            visualSet(chargeInstance, 0, true);
            visualSet(chargeInstance, 1, false);
        }
    }

    if (exploded) {
        if (GameManager* game = GameManager::instance()) game->markerRemove(object, nullptr);
        if (scanner_) scanner_->retiredSet(true);
    }
}

void C4_Wall::chargeLight(bool on) {
    if (OBJ* chargeInstance = charge()) visualSet(chargeInstance, 1, on);
}

void C4_Wall::update(f32 dt) {
    // Query once after loading, retrying if the host was still loading its wall.
    if (CoopLink::guest() && !exploded_ && syncRetry_ >= 0 && (syncRetry_ -= dt) <= 0) {
        coopSend(Sync::Query);
        syncRetry_ = 2.0f;
    }
    // 0x10184500: the callback runs even while its enable bit is clear.
    m_interactiveCallback.enable(available_ && ((inventory_ && inventory_->countOf(kChargeInventoryType) > 0) ||
                                                (scanner_ && scanner_->scanDone())));
    m_interactiveCallback.callbackUpdate(dt);
    if (countdown_ <= 0) return;
    countdown_ -= dt;
    if (countdown_ <= 0) {
        // The host replicates the explosion separately through Effect_Explosion.
        if (CoopLink::guest()) return;
        if (OBJ* model = g_ai_EngineInterface->objectGet(explosionTemplate_)) {
            OBJ* copy = g_AIFunctionTable->OBJ_Duplicate(model);
            Gear::Mat4 matrix;
            object->matrixGetM44(&matrix);
            copy->matrixSetM44(&matrix);
            if (Effect_Zone* effect = instanceOf<Effect_Zone>(copy)) {
                const WeaponPafRecord paf;
                effect->apply({0, 0, 1}, paf, true, nullptr, -1, nullptr, 0, true);
                effect->effectStart();
            }
        }

        openWall();
        if (CoopLink::host()) coopSend(Sync::Open);
    } else if (countdown_ <= 1.0f) {
        if (finalBeep_) return;
        sounds_.playItem(kSoundFinalBeep, false, object, 0, false, -1);
        finalBeep_ = true;
        chargeLight(true);
    } else {
        const f32 interval =
            countdown_ > (timeBeforeExplosion_ - 1.0f) * 0.5f + 1.0f ? kBeepIntervalSlow : kBeepIntervalFast;
        beepTime_ += dt;
        if (beepTime_ > interval) {
            sounds_.playItem(kSoundBeep, false, object, 0, false, -1);
            beepTime_ = 0;
            chargeLight(true);
        } else if (beepTime_ > kBeepLightOnTime) {
            chargeLight(false);
        }
    }
}

void C4_Wall::beforeDestroy(ai::Model* model) {
    // 0x1017E870 -> 0x10183C70 -> InteractiveCallback vt+0xF4.
    static_cast<C4_Wall*>(model)->m_interactiveCallback.beforeDestroy();
}

void C4_Wall::methodsRegister() {
    static reflx::Method methods[] = {
        {"BeforeDestroy_InteractiveTemplate_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             beforeDestroy(model);  // 0x1017E870
             return 1;
         }},
        {"Test_IsC4Explosed", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             // 0x101839D0 -> 0x10184340
             return static_cast<C4_Wall*>(model)->exploded();
         }},
    };
    Rabbids::methodsRegister(kClassName, methods);
}

}  // namespace Rabbids
