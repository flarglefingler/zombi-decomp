#include "rabbids/player/player_manager.h"

#include "core/log.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/managers/characters_cycling_manager.h"
#include "rabbids/class_registration.h"
#include "rabbids/flow/key_by_mission.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/flow/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/random.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/weapons/weapon_entity.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {

// The keyboard table's slots as Windows virtual keys (DLL 0x10355000, read by 0x10001710);
// negative entries are mouse button masks (slots 106 / 107, MWUp / MWDn, the wheel's 8 / 16), 0
// unused (slot 102, bound to Look, is the mouse's movement). Code, not data: the bindings per slot are Mng_Player's.
constexpr i32 kSlotKeys[128] = {
    27,  112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 38,  40,  37,  //
    39,  42,  145, 19,  64,  15,  61,  8,   45,  36,  34,  33,  46,  35,  9,   20,  //
    160, 161, 162, 163, 164, 165, 49,  50,  51,  52,  53,  54,  55,  56,  57,  48,  //
    65,  66,  67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  //
    81,  82,  83,  84,  85,  86,  87,  88,  89,  90,  28,  29,  58,  26,  60,  62,  //
    63,  16,  32,  97,  98,  99,  100, 101, 102, 103, 104, 105, 96,  109, 107, 110, //
    111, 144, 106, 14,  116, 13,  0,   -1,  -4,  -2,  -8,  -16, 0,   0,   0,   0,   //
    0,   0,   0,   0,   0,   0,   146, 151, 148, 0,   0,   0,   0,   0,   0,   0,   //
};

// The first two database survivors' first-person bodies, verified in the shipped character
// kit (the first man and the casual woman). The later families need their outfit manager's
// key selection; until that is mirrored the first man's template is the fallback [I].
constexpr const char* kCasualMan = "Casual_First_H_M_Reg_Test.obj";
constexpr const char* kCasualWoman = "Casual_First_F_M_Reg.obj";

PlayerManager* g_instance = nullptr;

// 0x102BC930: the survivor template copied (its vt+0x80), with the fixed part's modifiers copied
// in by class and ID at their places in the list (vt+0xA0): the ZDEs 11, 4, 13, 14 at 2..5, the
// MTNs 0 and 1 at 6 and 7, the DYN 0 at 2, the action kit 0 at 9, the AI 0 at 3; with a sound bank
// object (the characters manager's +0xF4), its object's sound kits 0 and 1 at 13 and 14; then
// vt+0xB0. (OBJ_ControlOldPosSet(1) isn't mirrored.)
zd_OBJ* createPuppet(zd_OBJ* survivor, zd_OBJ* fixedPart, zd_OBJ* soundBank) {
    zd_OBJ* p = survivor->zd_Duplicate(false);
    if (!p) return nullptr;
    constexpr i32 kZde = 0x13, kMtn = 0x44, kDyn = 0x15, kActionKit = 0xF, kAi = 0x45, kSoundKit = 0x16;
    p->zd_MdfCopy(fixedPart, kZde, 0xB, 2);
    p->zd_MdfCopy(fixedPart, kZde, 4, 3);
    p->zd_MdfCopy(fixedPart, kZde, 0xD, 4);
    p->zd_MdfCopy(fixedPart, kZde, 0xE, 5);
    p->zd_MdfCopy(fixedPart, kMtn, 0, 6);
    p->zd_MdfCopy(fixedPart, kMtn, 1, 7);
    p->zd_MdfCopy(fixedPart, kDyn, 0, 2);
    p->zd_MdfCopy(fixedPart, kActionKit, 0, 9);
    p->zd_MdfCopy(fixedPart, kAi, 0, 3);
    if (soundBank) {
        p->zd_MdfCopy(soundBank, kSoundKit, 0, 0xD);
        p->zd_MdfCopy(soundBank, kSoundKit, 1, 0xE);
    }
    p->zd_Reinit();
    return p;
}

}  // namespace

PlayerManager::PlayerManager(const reflx::View& mng) {
    // 0x102D75F0: DAT_103952F4
    g_instance = this;
    Tuning m(mng, kClassName);
    forceUseNetworkPlayer_ = mng.boolField("m_ForceUseNetworkPlayer").value_or(false);  // +0x44
    actorModel_ = m.u("m_KeyPlayableModelObject");  // PC_Actor.obj
    cameraModel_ = m.u("m_KeyCameraModelObject");   // CineCAM_mesh.obj
    loadingSoundBank_ = m.key("m_LoadingSoundBank");  // +0x1018: SND_Menu_Music_Loading.obj
    localizationMenuBank_ = m.key("m_LocalizationMenuBank");  // +0x1000: the menus' texts' owner
    for (size_t i = 0, n = mng.arraySize("m_WogList"); i < n; i++) {
        const reflx::View w = mng.element("m_WogList", i);
        wogList_.push_back({zd_EnumValue(w, "m_Family"), w.keyField("m_WogKey").value_or(0)});
    }
    for (size_t i = 0, n = mng.arraySize("m_NameDatabase"); i < n; i++) {
        const reflx::View entry = mng.element("m_NameDatabase", i);
        nameDatabase_.push_back({entry.structField("m_SpawnData"),
                                 entry.boolField("m_CanBeReUsed").value_or(false),
                                 entry.boolField("m_HasBeenUsed").value_or(false),
                                 false});
        // The shipped first three alternate M/F/M; later entries' gender is selected by the
        // data's template table (1 or 3 male, 2 or 4 female) in survivorNext.
    }
    // The keyboard and mouse table: per key slot, the actions it drives (0x102DDC30)
    const size_t slots = mng.arraySize("m_PadMapping_KeyboardMouse");
    bindings_.resize(slots);
    for (size_t s = 0; s < slots; s++) {
        const reflx::View b = mng.element("m_PadMapping_KeyboardMouse", s);
        for (size_t i = 0, n = b.arraySize("m_BindedActions"); i < n; i++)
            if (auto a = b.keyElement("m_BindedActions", i)) bindings_[s].push_back(*a);
    }
    if (slots != 128) LOG_WARN("rabbids::PlayerManager: %zu keyboard slots, expected 128", slots);
    // The pads' tables: per button group, its actions (the HUD's icons, 0x1012F200)
    auto pad = [&](const char* name, std::vector<std::vector<u32>>& out) {
        out.resize(mng.arraySize(name));
        for (size_t g = 0; g < out.size(); g++) {
            const reflx::View b = mng.element(name, g);
            for (size_t i = 0, n = b.arraySize("m_BindedActions"); i < n; i++)
                if (auto a = b.keyElement("m_BindedActions", i)) out[g].push_back(*a);
        }
    };
    pad("m_PadMapping_Xbox360Pad", padXbox360_);
    pad("m_PadMapping_WiiUPaddle", padWiiUPaddle_);
    pad("m_PadMapping_WiiUDRC", padWiiUDRC_);
    pad("m_PadMapping_WiiUMoteWithNunchuck", padWiiUMote_);
}

PlayerManager::~PlayerManager() {
    if (g_instance == this) g_instance = nullptr;
}

void PlayerManager::zd_Init() {
    // vt+0x14 (0x102DD2B0): of its work, the sound helper (+0x11A4) on m_LoadingSoundBank's object
    // (+0x1018, 0x10039B30), which the camera's death flag plays from (0x10191E10). [I] The rest
    // (the lists, the localisation and dialog banks, +0x1198 = 99) isn't mirrored
    loadingSounds_.init(g_ai_EngineInterface->zd_ObjectGet(loadingSoundBank_));
}

PlayerManager* PlayerManager::instance() { return g_instance; }

u32 PlayerManager::wogOf(i32 family) const {
    // 0x102DB6C0: the first entry of that family's value
    for (const WogData& w : wogList_)
        if (w.family == family) return w.wog;
    return 0;  // DAT_10397C98
}

std::vector<u8> PlayerManager::survivorUsed() const {
    std::vector<u8> result;
    result.reserve(nameDatabase_.size());
    for (const NameEntry& e : nameDatabase_) result.push_back(e.used);
    return result;
}

void PlayerManager::survivorUsedSet(const std::vector<u8>& used) {
    for (size_t i = 0; i < nameDatabase_.size() && i < used.size(); i++) nameDatabase_[i].used = used[i] != 0;
}

PlayerManager::Survivor PlayerManager::survivorNext(i32 current, std::vector<u8>& used) {
    // 0x102D8FB0: starting after the old DNA's name index, skip only an entry that is
    // non-reusable and has already been used. The first three are non-reusable in the data.
    Survivor result;
    if (nameDatabase_.empty()) return result;
    if (used.size() == nameDatabase_.size()) survivorUsedSet(used);
    size_t index = size_t(current < 0 ? 0 : current) % nameDatabase_.size();
    for (size_t i = 0; i < nameDatabase_.size(); i++) {
        index = (index + 1) % nameDatabase_.size();
        const NameEntry& e = nameDatabase_[index];
        if (e.reusable || !e.used) break;
    }
    NameEntry& entry = nameDatabase_[index];
    result.index = u32(index);
    const reflx::View& data = entry.spawn;
    // 0x1026E3A0: for each nonempty table, a single choice consumes no random number;
    // multiple choices consume one DAT_1035C010 step. Empty tables keep the zero default,
    // except shape, whose default is -1. One final step chooses the voice modulo three.
    const char* tables[] = {"m_FamilyTab", "m_TemplateTab", "m_ShapeIdxTab", "m_HeadIdTab", "m_SkinSetTab",
                            "m_SkinColorTab", "m_UpBodyMatTab", "m_UpBodyColorTab", "m_LowBodyMatTab",
                            "m_LowBodyColorTab"};
    result.spawn[2] = -1;
    for (size_t fieldIndex = 0; fieldIndex < std::size(tables); fieldIndex++) {
        const size_t count = data.arraySize(tables[fieldIndex]);
        if (!count) continue;
        const size_t choice = count == 1 ? 0 : size_t(g_zd_Random.step()) % count;
        const reflx::View element = data.element(tables[fieldIndex], choice);
        result.spawn[fieldIndex] = element.valid() ? element.i32Field("m_value").value_or(0)
                                                    : i32(data.keyElement(tables[fieldIndex], choice).value_or(0));
    }
    result.spawn[10] = i32(g_zd_Random.step() % 3);
    result.woman = result.spawn[1] == 2 || result.spawn[1] == 4;
    entry.used = true;
    used = survivorUsed();
    return result;
}

bool zd_KeySlotJustPressed(i32 slot, bool force) {
    // 0x100015C0
    if (!force && g_io_Interface && !g_io_Interface->zd_WindowActive()) return false;
    if (slot < 0 || slot >= 128) return false;
    const i32 key = kSlotKeys[slot];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (key < 0) {
        // (a mouse button: -key, the wheel's included)
        return ai.IO_MouseButtonJustPressed(-key) != 0;
    }
    return ai.IO_KeyboardKeyJustPressed(key) != 0;
}

zd_Player* PlayerManager::nearestPlayer(core::Vec3 pos, f32* distance) {
    // 0x102DB110: the four slots (+0x10C4 active, +0x10C8 the player), each player's actor's object
    // (0x1019A080: +0x44's +0x1C) at its position (vt+0x18)
#pragma clang fp contract(off)
    zd_Player* best = nullptr;
    f32 bestD2 = 3.402822e+38f;
    for (int i = 0; i < 4; i++) {
        zd_Player* p = slot(i);
        if (!p || !p->actor || !p->actor->object) continue;
        const core::Vec3 at = p->actor->object->zd_PosGet();
        const f32 d2 = (pos.x - at.x) * (pos.x - at.x) + (pos.y - at.y) * (pos.y - at.y) + (pos.z - at.z) * (pos.z - at.z);
        if (d2 < bestD2) {
            bestD2 = d2;
            best = p;
        }
    }
    *distance = best ? std::sqrt(bestD2) : 3.402822e+38f;
    return best;
}

void PlayerManager::playersRemove() {
    // 0x102DC5B0: slot 0 (the one single player has); its player (0x10199C60, deleted) [I] kept
    if (active_ && count_ > 0) count_--;
    active_ = false;
}

void PlayerManager::playerAdd(u32 index, i32 pad, i32 type, bool flag) {
    // 0x102DC630: none with that pad already (a slot's +0x2C, the requests' first word), room left
    // (+0x10F4 + +0x10E4 < +0x10B8), then the request (0x1026B9C0, 0x102DA610, 0x102D92C0(index, ...)).
    // [I] Single player's one slot, made now
    if (index != 0 || active_) return;
    active_ = true;
    count_++;
    player_.pad = pad;
    player_.type = type;
    player_.drc = flag;
}

void PlayerManager::playerSpawn(u32 index) {
    // 0x102D93A0: an active slot's player; 0x102DDBA0(&player) [I] not mirrored; state 1 (the
    // commander's model, +0x10C0) or m_ForceUseNetworkPlayer (the playable model, +0x10BC): the entity
    // manager's request of a copy, its callback 0x102DC1D0 making the player
    if (index >= 4 || index != 0 || !active_) return;
    // 0x601BC0 deletes the previous area's duplicated player and inventory before the next
    // set-up's 0x102D93A0 request. The host has no general duplicate sweep yet; retire this
    // player's copies here so rebirth gets the new DNA, inventory and puppet.
    if (actor_) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (Inventory* inventory = actor_->inventory()) {
            for (i32 i = 0; i < inventory->itemCount(); i++) {
                if (Weapon_Entity* weapon = inventory->weaponOf(i)) ai.OBJ_DestroyRequest(weapon->object);
                if (zd_OBJ* item = inventory->itemObject(i)) ai.OBJ_DestroyRequest(item);
            }
            ai.OBJ_DestroyRequest(inventory->object);
        }
        if (Weapon_Entity* kick = actor_->frontKick()) ai.OBJ_DestroyRequest(kick->object);
        if (zd_OBJ* torch = actor_->flashLightObject()) ai.OBJ_DestroyRequest(torch);
        if (puppet_) ai.OBJ_DestroyRequest(puppet_->object);
        if (camera_) ai.OBJ_DestroyRequest(camera_->object);
        ai.OBJ_DestroyRequest(actor_->object);
        actor_ = nullptr;
        puppet_ = nullptr;
        camera_ = nullptr;
        player_.actor = nullptr;
        player_.cameras[0] = nullptr;  // the camera slot 0 (0x1019A7C0), its object just destroyed
        spawned_ = false;
    }
    // (the tools' start override makes the player in a state without a MapOverwriter too: a test
    // switch, abi/tools.h)
    if (player_.state == 1 || forceUseNetworkPlayer_ || hasStartOverride_) createPlayer();
}

void PlayerManager::playerPlace(u32 index, const core::Mat4& m) {
    // 0x102DC6D0: an active slot's player with an actor (+0x44): its network entity's vt+0x3C (none
    // here), else the actor's vt+0x58 with the matrix's position and axes (spawn() stands in)
    if (index != 0 || !active_ || !actor_) return;
    // The override belongs to the session's first placement, not to a player's lifetime: rebirth
    // makes another actor, whose first placement must use the destination world's start.
    const bool useOverride = hasStartOverride_ && !startOverrideUsed_;
    if (useOverride) startOverrideUsed_ = true;
    spawn(useOverride ? startOverride_ : m);
}

bool PlayerManager::createPlayer() {
    if (actor_) return true;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai::EngineInterface& engine = *g_ai_EngineInterface;
    // The actor and the camera, copies of the model objects (0x102DC1D0: OBJ_Duplicate, then the
    // object's instance of the class, 0x1001AE70 / 0x102D7300)
    zd_OBJ* actorModel = engine.zd_ObjectGet(actorModel_);
    zd_OBJ* cameraModel = engine.zd_ObjectGet(cameraModel_);
    if (!actorModel || !cameraModel) {
        LOG_ERROR("rabbids::PlayerManager: no actor or camera model object (%08X, %08X)", actorModel_, cameraModel_);
        return false;
    }
    PlayableActor* actor = instanceOf<PlayableActor>(ai.OBJ_Duplicate(actorModel));
    CAM_PlayableActorCamera* camera = instanceOf<CAM_PlayableActorCamera>(ai.OBJ_Duplicate(cameraModel));
    if (!actor || !camera) {
        LOG_ERROR("rabbids::PlayerManager: the actor or the camera has no gamecode instance");
        return false;
    }
    camera->setTarget(actor);  // 0x10190970
    actor->setCamera(camera);  // actor +0xBC4

    // The first-person puppet (PlayableActor::Init 0x100E2BD0 -> SetupPuppets 0x100E47B0 ->
    // 0x102BC930): the survivor with the characters manager's fixed part
    const CharactersCyclingManager* cycling = CharactersCyclingManager::instance();
    zd_OBJ* fixedPart = cycling ? engine.zd_ObjectGet(cycling->playerPuppetFixedPartFirst()) : nullptr;
    const SaveManager* saves = Universe::instance() ? &Universe::instance()->saves() : nullptr;
    const bool casualWoman = saves && saves->family() == 12 && saves->kind() == 2;
    zd_OBJ* survivor = engine.zd_ObjectGetByName(casualWoman ? kCasualWoman : kCasualMan);
    if (!fixedPart || !survivor) {
        LOG_ERROR("rabbids::PlayerManager: no puppet fixed part or survivor template");
        return false;
    }
    const ai::Model* soundBank = cycling->soundBankObject();
    if (!soundBank) LOG_WARN("rabbids::PlayerManager: no sound bank object: the puppet has no sound kits");
    HumanPuppetFPS* puppet = instanceOf<HumanPuppetFPS>(createPuppet(survivor, fixedPart, soundBank ? soundBank->object : nullptr));
    if (!puppet) {
        LOG_ERROR("rabbids::PlayerManager: the puppet has no rabbids::HumanPuppetFPS");
        return false;
    }
    actor->puppetSet(puppet);  // 0x1025C7C0: actor +0xBC, the puppet's actor (0x10274B00)
    actor->setManager(this);
    // Slot 0's player (0x102D93A0's chain), which the actor points back to (+0x328)
    player_.controller = this;
    player_.cameraSet(0, camera);  // 0x1019A7C0(0, camera)
    player_.actor = actor;
    actor->setPlayer(&player_);
    // 0x100E2BD0's start: the inventory (PlayerInventory.obj's copy) and its game player. [I] Here
    // after the puppet, which the original's SetupPuppets makes after it: the objects' order only
    actor->inventoryCreate();
    // The puppet's outfit (SetupPuppets' end, 0x100E4CE8..0x100E4D4C): the survivor's
    // Shape_Manager on the puppet (0x100717C0) takes the actor's spawn data (+0xFB4, 0x1027B0D0)
    // and sets the puppet up (0x10278FD0) as the first-person kind (puppet +0x288 = 1 gives 1).
    // The save's chosen shape comes from 0x1026E3A0 on rebirth.
    // (0x10278FD0's other puppet, [I] none, and its accessories flag, the game flags' bit 6, [I] 0:
    // docs/deviations.md T12)
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(puppet->object)) {
        shapes->shapeIndexSet(saves && saves->shape() >= 0 ? saves->shape() : 18);
        shapes->zd_PuppetSetup(nullptr, puppet->object, 1, false);
    }
    // 0x100E2BD0, after SetupPuppets: the front kick's weapon (the push's boots)
    actor->frontKickCreate();
    actor_ = actor;
    puppet_ = puppet;
    camera_ = camera;
    return true;
}

void PlayerManager::spawn(const core::Mat4& start) {
    if (!actor_) return;
    // The transform (0x1025C850): the feet at the start's position, facing its sight, upright
    const core::Vec3 up = core::normalize({start.at(0, 2), start.at(1, 2), start.at(2, 2)});
    core::Vec3 sight{start.at(0, 1), start.at(1, 1), start.at(2, 1)};
    sight = core::normalize(sight - up * core::dot(sight, up));
    const core::Vec3 right = core::cross(sight, up);
    core::Mat4 m = core::Mat4::identity();
    const core::Vec3 axes[3] = {right, sight, up};
    for (int c = 0; c < 3; c++) {
        m.at(0, c) = axes[c].x;
        m.at(1, c) = axes[c].y;
        m.at(2, c) = axes[c].z;
        m.at(c, 3) = start.at(c, 3);
    }
    // 0x100E2BD0, the first spawn: the save manager's player state applied (0x101BE380: its
    // inventory part, docs/gameplay/inventory.md 3.1) before the placement (0x1025C850). [I] The
    // viewer's teleport spawns again: only the first applies it
    const bool first = !spawned_;
    if (first && hasInventoryState_) actor_->inventoryLoad(inventoryState_);
    puppet_->setMatrix(m);
    // The actor's object there too, the puppet's position and the fall's reference kept
    // (0x10255A20; the actor follows its puppet after every frame, AfterPhysics_CB)
    actor_->object->zd_MatrixSetM44(&m);
    actor_->placed();
    // The game flow's spawn applies and renders the player's objects, which their files leave out
    // of the object pass (PC_Actor.obj 0x820CD1, the survivor 0x400C43, CineCAM_mesh.obj 0xC20C43:
    // no control bit 4) and the survivor out of the render (no bit 0x10): the actor's spawn is its
    // vt+0x58 (0x100E2BD0: the weapons, then 0x1025C850), which ends in vt+0x54 (0x1025B820:
    // the actor's apply and render, then the puppet's vt+0x84, HumanPuppet's 0x10071BF0: its
    // object's apply and render, its copies'). The survivor's table's shape objects, the
    // first-person arms, render only while the puppet does (0x632D10, 0x63DB30). [I] Who calls
    // vt+0x58 for the player and with what (the entity manager's duplicate, 0x102DC1D0) isn't
    // traced (docs/deviations.md T10): apply and render are taken as 1, and the actor's placement
    // above stands in for the rest of 0x1025C850
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    actor_->controlSet(true, true);  // vt+0x54 (0x1025B820)
    ai.OBJ_ControlApplySet(camera_->object, 1);
    camera_->update(0.0f);
    // 0x100E2BD0's end: behaviour 0x26 with the Browning when the inventory has one
    if (first) actor_->inventorySpawned();
    spawned_ = true;
}

void PlayerManager::teleport(const core::Mat4& to) {
    spawn(to);
    if (puppet_) puppet_->stopDyn();
}

void PlayerManager::readActions() {
    // Each slot's key through IO (0x10001A80: IO_KeyboardKeyPressed for a key, IO_MouseButtonPressed
    // for a mouse button), then each Xbox group through io::Interface's pad half.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    wasHeld_ = held_;
    held_.fill(false);
    changed_.fill(false);
    menuHeld_.fill(false);
    menuChanged_.fill(false);
    if (g_io_Interface && !g_io_Interface->zd_WindowActive()) {
        readPadActions(ai.TIME_GetDT());  // also clears the pad bindings' transient state
        return;
    }
    // The "changed" test (0x10001840 | 0x10001960): just pressed or just released; Tab doesn't
    // count with a Shift held (DAT_10355078 = 9 with DAT_10355080 / 84 = 160 / 161)
    const bool shift = ai.IO_KeyboardKeyPressed(160) != 0 || ai.IO_KeyboardKeyPressed(161) != 0;
    for (size_t s = 0; s < bindings_.size() && s < 128; s++) {
        const i32 key = kSlotKeys[s];
        const bool down = key > 0 ? ai.IO_KeyboardKeyPressed(key) != 0 : key < 0 ? ai.IO_MouseButtonPressed(-key) != 0 : false;
        bool changed = false;
        if (key > 0)
            changed = (ai.IO_KeyboardKeyJustPressed(key) != 0 || ai.IO_KeyboardKeyJustReleased(key) != 0) && !(key == 9 && shift);
        else if (key < 0)
            changed = ai.IO_MouseButtonJustPressed(-key) != 0 || ai.IO_MouseButtonJustReleased(-key) != 0;
        for (u32 a : bindings_[s]) {
            if (a - 0x100 < 0x21) {
                if (down) menuHeld_[a - 0x100] = true;
                if (changed) menuChanged_[a - 0x100] = true;
            }
            if (a >= action::kCount) continue;
            if (down) held_[a] = true;
            if (changed) changed_[a] = true;
        }
    }
    readPadActions(ai.TIME_GetDT());
}

bool PlayerManager::menuStick(core::Vec3* out) const {
    // 0x10004EA0 → 0x10004860 in the menus' set: stick 0 (1 with the sticks swapped, [DAT_10379E8C]
    // +0x10D1: [I] not mirrored, as for the move stick), z 0
    *out = {};
    if (actionSet_ != 1) return false;
    if (g_io_Interface) g_io_Interface->zd_PadStick(out, player_.pad, 0);
    auto held = [&](u32 a) { return menuHeld_[a - 0x100]; };
    if (held(0x111))
        out->y = 1;
    else if (held(0x112))
        out->y = -1;
    if (held(0x114))
        out->x = 1;
    else if (held(0x113))
        out->x = -1;
    out->z = 0;
    return true;
}

ControlInput PlayerManager::controlInput() {
    // [I] Step the AI rumble manager once per player frame (docs/deviations.md T64); its exact
    // position in the original AI manager's update has not been recovered.
    PadRumble::update(g_AIFunctionTable->TIME_GetDT());
    // The controller's update (vt+0x3C, 0x10197FE0) first: the platform to the movies
    initializeEventSend();
    readActions();
    ControlInput c;
    // 0x10004860: the dead-zoned left stick, with W/S and D/A over its axes (W and D win).
    if (g_io_Interface) g_io_Interface->zd_PadStick(&c.stick, player_.pad, 0);
    if (held(action::Forward))
        c.stick.y = 1;
    else if (held(action::Back))
        c.stick.y = -1;
    if (held(action::Right))
        c.stick.x = 1;
    else if (held(action::Left))
        c.stick.x = -1;
    c.run = held(action::Run);
    c.uturn = pressed(action::UTurn);
    // FUN_10196E70: IO_MouseMove, y flipped unless inverted, × mouseMul
    core::Vec3 move;
    g_AIFunctionTable->IO_MouseMove(&move);
    c.mouse = {move.x, move.y};
    if (!options.invertY) c.mouse.y = c.mouse.y * -1.0f;
    const f32 mul = options.mouseMul();
    c.mouse = {c.mouse.x * mul, c.mouse.y * mul};
    c.padSensitivity = options.padSensitivityCoef();
    // 0x10004EA0: group 18's right stick. The actor's rotation controller applies the curves.
    core::Vec3 look;
    if (g_io_Interface) g_io_Interface->zd_PadStick(&look, player_.pad, 1);
    c.padLook = {look.x, look.y};
    return c;
}

u32 zd_Player::weaponLevel(u32 category) const {
    // 0x1019ABE0
    if (5 < category) return 0;
    const GameManager* g = GameManager::instance();
    return g ? g->weaponLevel(category, weaponXp[category]) : 0;
}

}  // namespace rabbids
