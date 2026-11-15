#include "rabbids/gpe/pickable_object.h"

#include <bit>

#include "rabbids/class_registration.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/managers/ressources_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
// m_TextFull's default (0x101697F0, when its rank is −1): InteractiveText.obj's entry 0x24
constexpr u32 kInteractiveText = 0xA6D027CE;
constexpr i32 kTextFullRank = 0x24;

// The material animation's groups of the highlight (0x10169690)
constexpr i64 kGroup33 = 0x33, kGroup34 = 0x34;
constexpr i64 kLayerActive = 0x10000001, kLayerCount = 0x10000002;
std::vector<PickableObject*>& all() {
    static std::vector<PickableObject*> result;
    return result;
}
}  // namespace

const std::vector<PickableObject*>& PickableObject::zd_All() { return all(); }

PickableObject::~PickableObject() { std::erase(all(), this); }

PickableObject::PickableObject(const reflx::View& values) : PickableObject(values, kClassName) {}

PickableObject::PickableObject(const reflx::View& values, const char* className) : Entity(values, className) {
    all().push_back(this);

    // 0x10168E60 with the reflected fields (0x1016A100). (m_Pickable_FireFrameItem, m_Pickable_Text,
    // the heal's ratio and probability and m_Pickable_Offset aren't read by
    // what's mirrored)
    Tuning t(values, kClassName);
    callback_ = std::make_unique<InteractiveCallback>(values.structField("m_PickUpCallback"));
    textFull_ = StringStruct(values, "m_TextFull");
    save_ = t.b("m_Save");
    mustBeScanned_ = t.b("m_MustBeScannedToBePickable");
    inventoryType_ = values.i32Field("m_Pickable_InventoryType").value_or(-1);
    capacityCount_ = values.i32Field("m_Pickable_CapacityCount").value_or(0);
    capacityMax_ = values.i32Field("m_Pickable_CapacityMax").value_or(0);
    templateItem_ = values.keyField("m_TemplateItem_Reference").value_or(0);
    if (const auto m = values.mat4Field("m_Pickable_Offset")) offset_ = *m;
    for (size_t i = 0, n = values.arraySize("m_PickedUpExecTriggers"); i < n; ++i)
        pickedUpExec_.emplace_back(values.element("m_PickedUpExecTriggers", i));
}

void PickableObject::zd_Reset() {
    // 0x1016A0B0: the Entity's (0x1025CE00); not picked, the objectives' flag cleared; a copy (the
    // object's vt+0x84: its +0x18's 0x10000000) never saved
    Entity::zd_Reset();
    picked_ = false;
    ressource_ = false;
    if (g_AIFunctionTable->OBJ_IsDuplicated(object) != 0) save_ = false;
}

void PickableObject::zd_Init() {
    // 0x10169EA0
    Entity::zd_Init();  // 0x1025CAA0 (the spawn queued with the entity manager)
    InteractiveCallback& cb = *callback_;
    cb.objectSet(object, modifier);  // +0x1C8 = +0x20, 0x1015E270
    cb.zd_Reset();                   // vt+0x10
    cb.endsAtUseSet(true);           // +0x308 (cb+0x160)
    cb.activationSet([this] { use(); });                                // +0x340: 0x102F643D -> vt+0xEC
    cb.beginCheckSet([this](zd_Player* p) { return beginCheck(p); });  // +0x330: 0x101697F0
    for (ai::Trigger& trigger : pickedUpExec_) trigger.bind(modifier);

    // (+0x628..+0x638: the callback's text copied, which nothing mirrored reads)
    item_ = nullptr;  // +0x4A8 released

    // The bat (type 6) with the players list (DAT_103952F4): the visual of the player's reward
    // variant (0x102DC9D0(1): Ubisoft's services' vt+0x30 asked whether it's unlocked, then the
    // list's +0x104D) rendered alone, the others not (+0x63C). [I] No Ubisoft services here: not
    // unlocked, so variant 0
    if (inventoryType_ == 6 && PlayerManager::instance()) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        const i64 variant = 0;
        for (i64 i = 0; i < ai.OBJ_MdfCountGet(object); i++)
            if (zd_MDF* v = ai.OBJ_MDFGet(object, 3, i)) ai.MDF_ControlRenderSet(v, i == variant ? 1 : 0);
    }

    // 0x101BE310: only objects with m_Save and a stable resource key restore their taken bit.
    picked_ = save_ && Universe::instance() && Universe::instance()->saves().pickupTaken(object->zd_SaveKeyGet());
    highlightFind();  // 0x10169690
}

void PickableObject::zd_Start() {
    // 0x10169E70: the Entity's (0x1025CA20); picked already: destroyed (vt+0xE8); else the
    // highlight's group 0x33 on
    Entity::zd_Start();
    if (picked_) {
        destroy();
        return;
    }

    display(shown34_, true, false);
}

void PickableObject::zd_Update1(f32 dt) {
    // 0x10169490: the Entity's update (0x1025B790), then, not picked, the callback's (vt+0x48)
    entityUpdate(dt);
    if (!picked_) callback_->update(dt);
}

void PickableObject::zd_Update3(f32) {
    // 0x101693B0: the Entity's command resolved (0x1025B300); not picked: the refresh (vt+0xE4).
    // (The bat's reward variant changed since, 0x102DCA30(1): its visuals switched; [I] no Ubisoft
    // services, it never changes)
    commandResolve();
    if (!picked_) refresh();
}

void PickableObject::refresh() {
    // 0x10169BB0: the object's position (vt+0x18) as the callback's base (+0x3D0, cb+0x228); enabled
    // (+0x249, cb+0xA1) unless m_MustBeScannedToBePickable with its object's ScannerPickable
    // (0x1001B0F0) not done (0x101E05B0); the highlight (0x10169C50) with group 0x34 while the
    // callback is offered (0x1015DAA0), the others as they are
    InteractiveCallback& cb = *callback_;
    cb.basePositionSet(object->zd_PosGet());
    bool enabled = true;
    if (mustBeScanned_)
        if (const ScannerPickable* s = instanceOf<ScannerPickable>(object)) enabled = s->scanDone();
    cb.enable(enabled);
    display(cb.offered(), shown33_, shownThird_);
}

bool PickableObject::beginCheck(zd_Player* player) {
    // 0x101697F0: with a user (the callback's +0xA8) whose actor's inventory (vt+0x12C, 0x100DCF60 ->
    // Inventory 0x1024A290) has no room for the count: m_TextFull (its rank −1: InteractiveText's
    // 0x24) shown for 1.5 s in place of the prompt to the player asking (the user set to it for the
    // text, then cleared), no use
    InteractiveCallback& cb = *callback_;
    zd_Player* user = cb.user();
    if (!user) return true;
    const PlayableActor* a = user->actor;
    const Inventory* inv = a ? a->inventory() : nullptr;
    if (!inv || inv->fits(inventoryType_, capacityCount_)) return true;
    if (textFull_.txdRank == -1) {
        textFull_.txdRank = kTextFullRank;
        textFull_.owner = kInteractiveText;
    }

    cb.userSet(player);
    cb.timedTextShow(textFull_, 1.5f);  // 0x1015DF70
    cb.userSet(nullptr);
    return false;
}

bool PickableObject::use() {
    // 0x101698D0: the pickup's sound (its kit's item 1), then with the callback's user (+0x250) and
    // room in its actor's inventory: the item added at the pickup's matrix (the actor's 0x100DC1D0 ->
    // Inventory 0x1024A110(type, matrix, count, max, 1)) and the pickup destroyed (vt+0xE8); otherwise
    // the prompt hidden (the callback's vt+0x58(0))
    sounds_.playItem(1, false, nullptr, 0, false, i64(0xFFFFFFFFu));  // +0x78, 0x1003A180
    InteractiveCallback& cb = *callback_;
    zd_Player* user = cb.user();
    PlayableActor* a = user ? user->actor : nullptr;
    Inventory* inv = a ? a->inventory() : nullptr;

    // (the map items 0x1C3..0x1C8: the objectives' notice 0x102E1280(0x21): [I] not mirrored)
    if (inv && inv->fits(inventoryType_, capacityCount_)) {
        core::Mat4 m = core::Mat4::identity();
        object->zd_MatrixGetM44(&m);  // vt+0x3C
        inv->add(inventoryType_, m, capacityCount_, capacityMax_, true);
        destroy();
        if (save_ && Universe::instance())
            Universe::instance()->saves().pickupWrite(object->zd_SaveKeyGet(), true);  // 0x101BFCA0

        // 0x101698D0 runs each bound m_PickedUpExecTriggers after the item is
        // added, the pickup destroyed and its taken record written
        for (const ai::Trigger& trigger : pickedUpExec_)
            if (trigger.hasMethod()) trigger.run();

        // A resources manager's copy (+0x640): the manager told (0x102C4D80(type, count))
        if (ressource_)
            if (RessourcesManager* m = RessourcesManager::instance()) m->taken(inventoryType_, capacityCount_);
        return true;
    }

    cb.promptShow(false);
    return false;
}

void PickableObject::destroy() {
    // vt+0xE8 (0x10169B50): with the AI manager's game manager, its marker out (0x102893A0(object,
    // none)); the callback disabled (+0x249, cb+0xA1) and its prompt hidden (vt+0x58(0)), the object's
    // destruction asked (OBJ_DestroyRequest)
    if (GameManager* gm = GameManager::instance()) gm->markerRemove(object, nullptr);
    callback_->enable(false);
    callback_->promptShow(false);
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

void PickableObject::display(bool group34, bool group33, bool third) {
    // 0x10169C50: each group's layers (MATANIM_SetInt 0x10000001) when its flag changes
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto apply = [&](bool& shown, bool on, const Layer* layers) {
        if (shown == on) return;
        shown = on;
        for (size_t i = 0; i < 10; i++)
            if (layers[i].instance != -1 && layers[i].level != -1)
                ai.MATANIM_SetInt(layers[i].instance, layers[i].level, kLayerActive, on ? 1 : 0);
    };

    apply(shown34_, group34, group34_);
    apply(shown33_, group33, group33_);
    apply(shownThird_, third, third_);
}

void PickableObject::highlightFind() {
    // 0x10169690: the flags off; the first visual (OBJ_MDFGet type 3), its .mat's entries
    // (VIS_MaterialGet, MAT_SubCountGet): each one's material animation instance and, of its
    // layers (0x10000002), the last in group 0x33 and the last in group 0x34
    // (MATANIM_CustomBitsGetInst)
    shown34_ = shown33_ = shownThird_ = false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    visual_ = ai.OBJ_MDFGet(object, 3, 0);
    zd_MAT* mat = visual_ ? ai.VIS_MaterialGet(visual_) : nullptr;
    const i64 subs = mat ? ai.MAT_SubCountGet(mat) : 0;
    for (i64 s = 0; s < subs && s < 10; s++) {
        const i64 inst = ai.MATANIM_CreateInstanceAnim(visual_, s);
        if (inst == 0) continue;
        const i64 levels = ai.MATANIM_GetInt(inst, 0, kLayerCount);
        for (i64 l = 0; l < levels; l++) {
            const i64 bits = ai.MATANIM_CustomBitsGetInst(visual_, inst, l);
            if (bits == kGroup34)
                group34_[s] = {inst, i32(l)};
            else if (bits == kGroup33)
                group33_[s] = {inst, i32(l)};
        }
    }
}

zd_OBJ* PickableObject::itemInstance() {
    // 0x10169600: none yet (or gone) and a template: the template duplicated (OBJ_Duplicate) and
    // referenced (0x1000B810)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* item = item_ ? ai.SCR_ObjRefResolve(item_) : nullptr;
    if (!item && templateItem_) {
        if (zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(templateItem_)) {
            zd_OBJ* copy = ai.OBJ_Duplicate(model);
            item_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
            item = copy;
        }
    }

    return item;
}

void PickableObject::dropSound() {
    // 0x102F6510
    sounds().playItem(2, false, nullptr, 0, false, i64(0xFFFFFFFFu));
}

void PickableObject::offsetApply() {
    // 0x10169DB0 (its first read of the matrix, OBJ_MatrixGetM44 1107, is overwritten by vt+0x3C
    // before any use: not made). With m_Pickable_Offset's translation (+0x488) not zero: the object
    // moved by it, then its matrix's three axes those of the offset (0x10300440: the rows copied,
    // their fourth words 0, the last 1)
    core::Mat4 m;
    if ((std::bit_cast<u32>(offset_.m[12]) | std::bit_cast<u32>(offset_.m[13]) | std::bit_cast<u32>(offset_.m[14])) &
        0x7FFFFFFFu) {
        const core::Vec3 p = object->zd_PosGet();  // vt+0x18
        const core::Vec3 to{offset_.m[12] + p.x, offset_.m[13] + p.y, offset_.m[14] + p.z};
        object->zd_PosSet(&to);         // vt+0x1C
        object->zd_MatrixGetM44(&m);    // vt+0x3C
        for (int i = 0; i < 12; i++) m.m[i] = offset_.m[i];  // 0x10300440: the three rows
        m.m[3] = 0.0f;
        m.m[7] = 0.0f;
        m.m[11] = 0.0f;
        m.m[15] = 1.0f;
        object->zd_MatrixSetM44(&m);    // vt+0x40
    }
}

}  // namespace rabbids
