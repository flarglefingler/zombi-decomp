#include "Rabbids/Gameplay/Hazards/c4_wall.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Gameplay/MiniMap/minimap_danger.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/effect_zone.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {
namespace {

// 0x10011010: one layer of one submaterial on a visual, through its instance animation.
void layerSet(OBJ* object, i32 layer, bool on) {
    const auto& ai = *g_AIFunctionTable;
    MDF* visual = ai.OBJ_MDFGet(object, 3, 0);
    if (!visual) return;
    if (ai.MAT_SubCountGet(ai.VIS_MaterialGet(visual)) <= 0) return;
    const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, 0);
    if (layer < ai.MATANIM_GetInt(instance, 0, 0x10000002)) ai.MATANIM_SetInt(instance, layer, 0x10000001, on);
}

void visualSet(OBJ* object, i32 rank, bool on) {
    if (MDF* visual = g_AIFunctionTable->OBJ_MDFGet(object, 3, rank))
        g_AIFunctionTable->MDF_ControlRenderSet(visual, on);
}

}  // namespace

C4_Wall::C4_Wall(const reflx::View& values) : m_interactiveCallback(values.structField("m_interactiveCallback")) {
    // 0x10183AC0 / 0x10184830
    const Tuning tuning(values, kClassName);
    timeBeforeExplosion_ = tuning.f("m_TimeBeforeExplosion");
    explosionTemplate_ = tuning.key("m_ZoneEffectExplosionObj");
    chargeTemplate_ = tuning.key("m_C4Obj_Template");
}

OBJ* C4_Wall::charge() const { return charge_ ? g_AIFunctionTable->SCR_ObjRefResolve(charge_) : nullptr; }

void C4_Wall::init() {
    // 0x10184350: restore before configuring the interaction.
    DRCManager* drc = DRCManager::instance();
    inventory_ = drc ? drc->inventory() : nullptr;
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
    finalBeep_ = false;
    sounds_.init(object);

    const PlayerManager* players = PlayerManager::instance();
    failureText_.owner = players ? players->localizationMenuBank() : 0;
    failureText_.txtRank = 5;
    failureText_.txdRank = 0x9A;
    failureText_.subRank = 0;
}

bool C4_Wall::beginCheck(Player* player) {
    // 0x101841E0: an analysed blocker offers a prompt even without a charge.
    if (inventory_ && inventory_->countOf(0x200) > 0) return true;
    m_interactiveCallback.userSet(player);
    m_interactiveCallback.timedTextShow(failureText_, 1.5f);
    m_interactiveCallback.userSet(nullptr);

    return false;
}

void C4_Wall::activate() {
    // 0x10184240: normal material replaces the ghost, then take the quest item.
    if (OBJ* c = charge()) {
        layerSet(c, 0, true);
        layerSet(c, 1, false);
    }

    if (inventory_) inventory_->take(0x200, 1);
    m_interactiveCallback.promptOff();
    countdown_ = timeBeforeExplosion_;
    available_ = false;
    sounds_.playItem(1, false, object, 0, false, -1);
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
    const auto& ai = *g_AIFunctionTable;
    object->controlRenderSet(true);
    visualSet(object, 0, !exploded);
    visualSet(object, 1, exploded);
    if (MDF* m = ai.OBJ_MDFGet(object, 0x51, 0)) ai.MDF_ControlApplySet(m, !exploded);
    for (i32 type : {0x14, 0x44}) {
        const i64 count = ai.OBJ_MdfCountGetByType(object, type);
        for (i64 rank = 0; rank < count; ++rank) ai.MDF_ControlApplySet(ai.OBJ_MDFGet(object, type, rank), !exploded);
    }

    if (MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(object)) {
        ai.MDF_ControlApplySet(danger->modifier, false);
        danger->goneSet();
    }

    countdown_ = -1;
    exploded_ = exploded;
    available_ = !exploded;

    if (!exploded && !charge()) {
        if (OBJ* model = g_ai_EngineInterface->objectGet(chargeTemplate_)) {
            OBJ* c = ai.OBJ_Duplicate(model);
            core::Mat4 matrix;
            object->matrixGetM44(&matrix);
            c->matrixSetM44(&matrix);
            charge_ = ai.OBJ_ObjRefGet(c);
        }
    }

    if (OBJ* c = charge()) {
        c->controlApplySet(!exploded);
        c->controlRenderSet(!exploded);
        if (exploded) {
            ai.OBJ_DestroyRequest(c);
        } else {
            layerSet(c, 0, false);
            layerSet(c, 1, true);
            visualSet(c, 0, true);
            visualSet(c, 1, false);
        }
    }

    if (exploded) {
        if (GameManager* game = GameManager::instance()) game->markerRemove(object, nullptr);
        if (scanner_) scanner_->retiredSet(true);
    }
}

void C4_Wall::chargeLight(bool on) {
    if (OBJ* c = charge()) visualSet(c, 1, on);
}

void C4_Wall::update(f32 dt) {
    // 0x10184500: the callback runs even while its enable bit is clear.
    m_interactiveCallback.enable(
        available_ && ((inventory_ && inventory_->countOf(0x200) > 0) || (scanner_ && scanner_->scanDone())));
    m_interactiveCallback.callbackUpdate(dt);
    if (countdown_ <= 0) return;
    countdown_ -= dt;
    if (countdown_ <= 0) {
        if (OBJ* model = g_ai_EngineInterface->objectGet(explosionTemplate_)) {
            OBJ* copy = g_AIFunctionTable->OBJ_Duplicate(model);
            core::Mat4 matrix;
            object->matrixGetM44(&matrix);
            copy->matrixSetM44(&matrix);
            if (Effect_Zone* effect = instanceOf<Effect_Zone>(copy)) {
                const WeaponPafRecord paf;
                effect->apply({0, 0, 1}, paf, true, nullptr, -1, nullptr, 0, true);
                effect->effectStart();
            }
        }

        if (Universe* universe = Universe::instance()) universe->saves().c4Write(object->saveKeyGet(), true);
        stateApply(true);
    } else if (countdown_ <= 1.0f) {
        if (finalBeep_) return;
        sounds_.playItem(4, false, object, 0, false, -1);
        finalBeep_ = true;
        chargeLight(true);
    } else {
        const f32 interval = countdown_ > (timeBeforeExplosion_ - 1.0f) * 0.5f + 1.0f ? 0.5f : 0.2f;
        beepTime_ += dt;
        if (beepTime_ > interval) {
            sounds_.playItem(3, false, object, 0, false, -1);
            beepTime_ = 0;
            chargeLight(true);
        } else if (beepTime_ > 0.1f) {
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
    rabbids::methodsRegister(kClassName, methods);
}

}  // namespace rabbids
