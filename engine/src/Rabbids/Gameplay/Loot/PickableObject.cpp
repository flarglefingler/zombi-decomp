// rabbids::PickableObject (registered 0x1016A100, constructor 0x10168E60): an item the player picks
// up (the PFB_Pick_* prefabs) and the inventory's item instances. The file holds its constructor
// and reflected fields, the callback's prompt and use (0x101698D0), the highlight's material
// animation layers (0x10169690, 0x10169C50) and the item instance (0x10169600).
// docs/gameplay/inventory.md 2.1, 7; the parts not mirrored: docs/deviations.md T71.
// Was: pickable_object.cpp (moved only).
#include "Rabbids/Gameplay/Loot/PickableObject.h"

#include "Rabbids/Coop/CoopLink.h"

#include <bit>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {
// m_TextFull's default (0x101697F0, when its rank is −1): InteractiveText.obj's entry 0x24
constexpr u32 kInteractiveText = 0xA6D027CE;
constexpr i32 kTextFullRank = 0x24;

// The material animation's groups of the highlight (0x10169690)
constexpr i64 kGroup33 = 0x33;
constexpr i64 kGroup34 = 0x34;
constexpr i64 kLayerActive = 0x10000001;  // MATANIM_SetInt's parameter that switches a layer on or off
constexpr i64 kLayerCount = 0x10000002;   // MATANIM_GetInt's parameter: how many layers an instance has

// The sound kit's items a pickup plays (0x101698D0 its use, 0x102F6510 a dropped item's fall), with
// the flags argument of the sound helper's play 0x1003A180 as the code passes it (0xFFFFFFFF)
constexpr i32 kPickupSoundItem = 1;
constexpr i32 kDropSoundItem = 2;
constexpr i64 kPlayItemFlags = i64(0xFFFFFFFFu);

// The object's visuals are its OBJ_MDFGet type 3 (0x10169690, 0x10169EA0)
constexpr i32 kVisualType = 3;

// The inventory type of the bat (0x10169EA0: its visual follows the player's reward variant)
constexpr i32 kBatInventoryType = 6;

// m_TextFull's duration when the inventory is full (0x101697F0): 1.5 s
constexpr f32 kTextFullSeconds = 1.5f;

// The offset's translation is "not zero" when a component has bits besides the sign (0x10169DB0)
constexpr u32 kSignClearMask = 0x7FFFFFFFu;

std::vector<PickableObject*>& all() {
    static std::vector<PickableObject*> result;
    return result;
}
}  // namespace

const std::vector<PickableObject*>& PickableObject::allInstances() { return all(); }

PickableObject::~PickableObject() { std::erase(all(), this); }

PickableObject::PickableObject(const reflx::View& values) : PickableObject(values, kClassName) {}

PickableObject::PickableObject(const reflx::View& values, const char* className) : Entity(values, className) {
    all().push_back(this);

    // 0x10168E60 with the reflected fields (0x1016A100). (m_Pickable_FireFrameItem, m_Pickable_Text,
    // the heal's ratio and probability and m_Pickable_Offset aren't read by
    // what's mirrored)
    Tuning tuning(values, kClassName);
    m_PickUpCallback = std::make_unique<InteractiveCallback>(values.structField("m_PickUpCallback"));
    m_TextFull = StringStruct(values, "m_TextFull");
    m_Save = tuning.readBool("m_Save");
    m_MustBeScannedToBePickable = tuning.readBool("m_MustBeScannedToBePickable");
    m_Pickable_InventoryType = values.i32Field("m_Pickable_InventoryType").value_or(-1);
    m_Pickable_CapacityCount = values.i32Field("m_Pickable_CapacityCount").value_or(0);
    m_Pickable_CapacityMax = values.i32Field("m_Pickable_CapacityMax").value_or(0);
    m_TemplateItem_Reference = values.keyField("m_TemplateItem_Reference").value_or(0);
    if (const auto offset = values.mat4Field("m_Pickable_Offset")) m_Pickable_Offset = *offset;
    for (size_t i = 0, n = values.arraySize("m_PickedUpExecTriggers"); i < n; ++i)
        m_PickedUpExecTriggers.emplace_back(values.element("m_PickedUpExecTriggers", i));
}

void PickableObject::reset() {
    // 0x1016A0B0: the Entity's (0x1025CE00); not picked, the objectives' flag cleared; a copy (the
    // object's vt+0x84: its +0x18's 0x10000000) never saved
    Entity::reset();
    picked_ = false;
    ressource_ = false;
    if (g_AIFunctionTable->OBJ_IsDuplicated(object) != 0) m_Save = false;
}

void PickableObject::init() {
    // 0x10169EA0
    Entity::init();  // 0x1025CAA0 (the spawn queued with the entity manager)
    InteractiveCallback& callback = *m_PickUpCallback;
    callback.objectSet(object, modifier);  // +0x1C8 = +0x20, 0x1015E270
    callback.reset();                      // vt+0x10
    callback.endsAtUseSet(true);           // +0x308 (cb+0x160)
    callback.activationSet([this] { use(); });  // +0x340: 0x102F643D -> vt+0xEC
    callback.beginCheckSet([this](Player* player) { return beginCheck(player); });  // +0x330: 0x101697F0
    for (ai::Trigger& trigger : m_PickedUpExecTriggers) trigger.bind(modifier);

    // (+0x628..+0x638: the callback's text copied, which nothing mirrored reads)
    item_ = nullptr;  // +0x4A8 released

    // The bat (type 6) with the players list (DAT_103952F4): the visual of the player's reward
    // variant (0x102DC9D0(1): Ubisoft's services' vt+0x30 asked whether it's unlocked, then the
    // list's +0x104D) rendered alone, the others not (+0x63C). [I] No Ubisoft services here: not
    // unlocked, so variant 0
    if (m_Pickable_InventoryType == kBatInventoryType && PlayerManager::instance()) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        const i64 variant = 0;
        for (i64 i = 0; i < ai.OBJ_MdfCountGet(object); i++) {
            if (MDF* visual = ai.OBJ_MDFGet(object, kVisualType, i))
                ai.MDF_ControlRenderSet(visual, i == variant ? 1 : 0);
        }
    }

    // 0x101BE310: only objects with m_Save and a stable resource key restore their taken bit.
    picked_ = m_Save && Universe::instance() && Universe::instance()->saves().pickupTaken(object->saveKeyGet());
    highlightFind();  // 0x10169690
}

void PickableObject::start() {
    // 0x10169E70: the Entity's (0x1025CA20); picked already: destroyed (vt+0xE8); else the
    // highlight's group 0x33 on
    Entity::start();
    if (picked_) {
        destroy();
        return;
    }

    display(shown34_, true, false);
}

void PickableObject::update1(f32 dt) {
    // 0x10169490: the Entity's update (0x1025B790), then, not picked, the callback's (vt+0x48)
    entityUpdate(dt);
    if (!picked_) m_PickUpCallback->callbackUpdate(dt);
}

void PickableObject::update3(f32) {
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
    InteractiveCallback& callback = *m_PickUpCallback;
    callback.basePositionSet(object->posGet());
    bool enabled = true;
    if (m_MustBeScannedToBePickable) {
        if (const ScannerPickable* scannerPickable = instanceOf<ScannerPickable>(object))
            enabled = scannerPickable->scanDone();
    }

    callback.enable(enabled);
    display(callback.offered(), shown33_, shownThird_);
}

bool PickableObject::beginCheck(Player* player) {
    // 0x101697F0: with a user (the callback's +0xA8) whose actor's inventory (vt+0x12C, 0x100DCF60 ->
    // Inventory 0x1024A290) has no room for the count: m_TextFull (its rank −1: InteractiveText's
    // 0x24) shown for 1.5 s in place of the prompt to the player asking (the user set to it for the
    // text, then cleared), no use
    InteractiveCallback& callback = *m_PickUpCallback;
    Player* user = callback.user();
    if (!user) return true;
    const PlayableActor* actor = user->actor;
    const Inventory* inventory = actor ? actor->inventory() : nullptr;
    if (!inventory || inventory->fits(m_Pickable_InventoryType, m_Pickable_CapacityCount)) return true;
    if (m_TextFull.txdRank == -1) {
        m_TextFull.txdRank = kTextFullRank;
        m_TextFull.owner = kInteractiveText;
    }

    callback.userSet(player);
    callback.timedTextShow(m_TextFull, kTextFullSeconds);  // 0x1015DF70
    callback.userSet(nullptr);
    return false;
}

bool PickableObject::use() {
    // 0x101698D0: the pickup's sound (its kit's item 1), then with the callback's user (+0x250) and
    // room in its actor's inventory: the item added at the pickup's matrix (the actor's 0x100DC1D0 ->
    // Inventory 0x1024A110(type, matrix, count, max, 1)) and the pickup destroyed (vt+0xE8); otherwise
    // the prompt hidden (the callback's vt+0x58(0))
    sounds_.playItem(kPickupSoundItem, false, nullptr, 0, false, kPlayItemFlags);  // +0x78, 0x1003A180
    InteractiveCallback& callback = *m_PickUpCallback;
    Player* user = callback.user();
    PlayableActor* actor = user ? user->actor : nullptr;
    Inventory* inventory = actor ? actor->inventory() : nullptr;

    // (the map items 0x1C3..0x1C8: the objectives' notice 0x102E1280(0x21): [I] not mirrored)
    if (inventory && inventory->fits(m_Pickable_InventoryType, m_Pickable_CapacityCount)) {
        // Ours (co-op, coop.md 12.28): a guest asks the host, which owns the world's items (the first claim wins)
        if (CoopLink::pickupClaim(*this)) return true;

        Gear::Mat4 matrix = Gear::Mat4::identity();
        object->matrixGetM44(&matrix);  // vt+0x3C
        inventory->add(m_Pickable_InventoryType, matrix, m_Pickable_CapacityCount, m_Pickable_CapacityMax, true);
        taken();
        return true;
    }

    callback.promptShow(false);
    return false;
}

void PickableObject::taken() {
    destroy();
    if (m_Save && Universe::instance())
        Universe::instance()->saves().pickupWrite(object->saveKeyGet(), true);  // 0x101BFCA0

    // 0x101698D0 runs each bound m_PickedUpExecTriggers after the item is
    // added, the pickup destroyed and its taken record written
    for (const ai::Trigger& trigger : m_PickedUpExecTriggers)
        if (trigger.hasMethod()) trigger.run();

    // A resources manager's copy (+0x640): the manager told (0x102C4D80(type, count))
    if (ressource_) {
        if (RessourcesManager* ressourcesManager = RessourcesManager::instance())
            ressourcesManager->taken(m_Pickable_InventoryType, m_Pickable_CapacityCount);
    }

    CoopLink::pickupGone(*this);  // ours (co-op): the other machines' copies go
}

void PickableObject::takenBy(Inventory* inventory) {
    if (inventory) {
        Gear::Mat4 matrix = Gear::Mat4::identity();
        object->matrixGetM44(&matrix);
        inventory->add(m_Pickable_InventoryType, matrix, m_Pickable_CapacityCount, m_Pickable_CapacityMax, true);
    }

    taken();
}

void PickableObject::destroy() {
    // vt+0xE8 (0x10169B50): with the AI manager's game manager, its marker out (0x102893A0(object,
    // none)); the callback disabled (+0x249, cb+0xA1) and its prompt hidden (vt+0x58(0)), the object's
    // destruction asked (OBJ_DestroyRequest)
    if (GameManager* gameManager = GameManager::instance()) gameManager->markerRemove(object, nullptr);
    m_PickUpCallback->enable(false);
    m_PickUpCallback->promptShow(false);
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

void PickableObject::display(bool group34, bool group33, bool third) {
    // 0x10169C50: each group's layers (MATANIM_SetInt 0x10000001) when its flag changes
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto apply = [&](bool& shown, bool on, const Layer* layers) {
        if (shown == on) return;
        shown = on;
        for (size_t i = 0; i < kLayerSlots; i++) {
            if (layers[i].instance != -1 && layers[i].level != -1)
                ai.MATANIM_SetInt(layers[i].instance, layers[i].level, kLayerActive, on ? 1 : 0);
        }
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
    visual_ = ai.OBJ_MDFGet(object, kVisualType, 0);
    MAT* material = visual_ ? ai.VIS_MaterialGet(visual_) : nullptr;
    const i64 subCount = material ? ai.MAT_SubCountGet(material) : 0;
    for (i64 sub = 0; sub < subCount && sub < i64(kLayerSlots); sub++) {
        const i64 instance = ai.MATANIM_CreateInstanceAnim(visual_, sub);
        if (instance == 0) continue;
        const i64 levels = ai.MATANIM_GetInt(instance, 0, kLayerCount);
        for (i64 level = 0; level < levels; level++) {
            const i64 bits = ai.MATANIM_CustomBitsGetInst(visual_, instance, level);
            if (bits == kGroup34)
                group34_[sub] = {instance, i32(level)};
            else if (bits == kGroup33)
                group33_[sub] = {instance, i32(level)};
        }
    }
}

OBJ* PickableObject::itemInstance() {
    // 0x10169600: none yet (or gone) and a template: the template duplicated (OBJ_Duplicate) and
    // referenced (0x1000B810)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* item = item_ ? ai.SCR_ObjRefResolve(item_) : nullptr;
    if (!item && m_TemplateItem_Reference) {
        if (OBJ* model = g_ai_EngineInterface->objectGet(m_TemplateItem_Reference)) {
            OBJ* copy = ai.OBJ_Duplicate(model);
            item_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
            item = copy;
        }
    }

    return item;
}

void PickableObject::dropSound() {
    // 0x102F6510
    sounds().playItem(kDropSoundItem, false, nullptr, 0, false, kPlayItemFlags);
}

void PickableObject::offsetApply() {
    // 0x10169DB0 (its first read of the matrix, OBJ_MatrixGetM44 1107, is overwritten by vt+0x3C
    // before any use: not made). With m_Pickable_Offset's translation (+0x488) not zero: the object
    // moved by it, then its matrix's three axes those of the offset (0x10300440: the rows copied,
    // their fourth words 0, the last 1)
    Gear::Mat4 matrix;
    if ((std::bit_cast<u32>(m_Pickable_Offset.m[12]) | std::bit_cast<u32>(m_Pickable_Offset.m[13]) |
         std::bit_cast<u32>(m_Pickable_Offset.m[14])) &
        kSignClearMask) {
        const Gear::Vec3 position = object->posGet();  // vt+0x18
        const Gear::Vec3 moved{m_Pickable_Offset.m[12] + position.x, m_Pickable_Offset.m[13] + position.y,
                               m_Pickable_Offset.m[14] + position.z};

        object->posSet(&moved);       // vt+0x1C
        object->matrixGetM44(&matrix);  // vt+0x3C
        for (int i = 0; i < 12; i++) matrix.m[i] = m_Pickable_Offset.m[i];  // 0x10300440: the three rows
        matrix.m[3] = 0.0f;
        matrix.m[7] = 0.0f;
        matrix.m[11] = 0.0f;
        matrix.m[15] = 1.0f;
        object->matrixSetM44(&matrix);  // vt+0x40
    }
}

}  // namespace Rabbids
