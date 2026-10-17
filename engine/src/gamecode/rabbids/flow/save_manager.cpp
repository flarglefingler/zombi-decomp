#include "rabbids/flow/save_manager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "core/bytes.h"
#include "core/log.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/universe.h"
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/drc/game_manual/app_game_manual.h"
#include "rabbids/drc/notebook/app_notebook.h"
#include "rabbids/drc/macro_map/app_macro_map.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/ressources_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {
using reflx::Node;

Node makeNode(const char* name, u8 type, u8 flags) {
    Node n;
    n.hash = reflx::hashName(name);
    n.type = type;
    n.flags = flags;
    return n;
}

Node* find(Node& parent, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (Node& n : parent.children)
        if (n.hash == hash && !n.isBaseClass()) return &n;
    for (Node& n : parent.children)
        if (n.isBaseClass())
            if (Node* f = find(n, name)) return f;
    return nullptr;
}

Node& field(Node& parent, const char* name, u8 type, u8 flags = 4) {
    if (Node* n = find(parent, name)) return *n;
    parent.children.push_back(makeNode(name, type, flags));
    return parent.children.back();
}

Node& objectField(Node& parent, const char* name, const char* className) {
    Node& f = field(parent, name, 0x20);
    if (f.children.empty()) f.children.push_back(makeNode(className, 0x20, 0));
    return f.children.front();
}

void put32(Node& node, u32 value) {
    node.value.resize(4);
    for (u32 i = 0; i < 4; i++) node.value[i] = u8(value >> (8 * i));
}

void putF32(Node& node, f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(node, bits);
}

void setI32(Node& parent, const char* name, i32 value) { put32(field(parent, name, 5), u32(value)); }
void setU32(Node& parent, const char* name, u32 value) { put32(field(parent, name, 6), value); }
void setF32(Node& parent, const char* name, f32 value) { putF32(field(parent, name, 0x10), value); }
void setBool(Node& parent, const char* name, bool value) { field(parent, name, 0).value = {u8(value)}; }

void setVec3(Node& parent, const char* name, core::Vec3 v) {
    Node& n = field(parent, name, 0x30);
    n.value.resize(12);
    const f32 values[] = {v.x, v.y, v.z};
    std::memcpy(n.value.data(), values, sizeof(values));
}

Node& array(Node& parent, const char* name) {
    Node& a = field(parent, name, 0x20, 0x14);
    a.flags |= 0x10;
    a.arrayHeader[8] = 1;  // shipped reflection arrays' 13-byte header
    a.children.clear();
    a.elements.clear();
    a.value.clear();
    return a;
}

reflx::View viewOf(const Node& n) { return reflx::View({}, &n, {}, nullptr); }

// An array of u8 elements, readable back through the in-memory profile (View::byteElement reads an
// unparsed node's bytes only with an element size of 1)
void bytesSet(Node& a, const std::vector<u8>& bytes) {
    a.elementSize = 1;
    a.elements.resize(bytes.size());
    for (size_t i = 0; i < bytes.size(); ++i) a.elements[i] = i;
    a.value = bytes;
}

// An array of i32 elements (type 5), read back as View::keyElement's raw u32 (no reference at their
// offsets)
void i32sSet(Node& a, const std::vector<i32>& values) {
    a.elementSize = 4;
    a.elements.resize(values.size());
    a.value.resize(values.size() * 4);
    for (size_t i = 0; i < values.size(); ++i) {
        a.elements[i] = i * 4;
        for (u32 b = 0; b < 4; b++) a.value[i * 4 + b] = u8(u32(values[i]) >> (8 * b));
    }
}

// An array of u32 (type 6) elements as the shipped profiles have them (flags 0x14, the header's
// byte 8 at 1)
void u32sSet(Node& parent, const char* name, const std::vector<u32>& values) {
    Node& a = field(parent, name, 6, 0x14);
    a.flags |= 0x10;
    a.arrayHeader[8] = 1;
    a.children.clear();
    std::vector<i32> v(values.begin(), values.end());
    i32sSet(a, v);
}

Node sequenceNode(u32 key, const SaveManager::SequencerRecord& r) {
    Node n = makeNode("rabbids_save::SequencerLD", 0x20, 4);
    setU32(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    setBool(n, "complete", r.complete);
    bytesSet(field(n, "details", 2, 0x14), r.details);
    return n;
}

Node doorNode(u32 key, const SaveManager::DoorRecord& r) {
    Node n = makeNode("rabbids_save::Door", 0x20, 4);
    setU32(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    field(n, "state", 2).value = {u8(r.state)};
    setU32(n, "unlockedBlockers", r.unlockedBlockers);
    setI32(n, "code", r.digicodeUnlockNumber);
    return n;
}

Node flagNode(const char* className, u32 key, const char* name, bool value) {
    Node n = makeNode(className, 0x20, 4);
    setU32(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    setBool(n, name, value);
    return n;
}

// 0x101BDDF0 (on the save manager, after 0x101BB790's 0x101BAFB0): every item of the player
// state's inventory layout (+0xB9C, count +0xBA0, 0xC bytes {type, count, countMax}) that is a
// torch, 0x1F7 (on) or 0x1F6 (off), gets count and countMax 99: a new survivor's torch is full
void zd_RebirthTorchesFill(Node& state) {
    Node* items = find(objectField(state, "inventoryLayout", "rabbids_save::InventoryLayout"), "items");
    if (!items) return;
    for (Node& item : items->children) {
        const i32 type = viewOf(item).i32Field("type").value_or(-1);
        if (type != 0x1F7 && type != 0x1F6) continue;
        setI32(item, "countMax", 99);
        setI32(item, "count", 99);
    }
}

void note(const char* message) {
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "%s", message);
    zd_FlowLogAdd(e);
}
}  // namespace

SaveManager::SaveManager(const reflx::View& values) {
    // 0x101B9030 / 0x101C2460: the universe's reflected defaults, copied on a new game.
    if (const Node* n = values.structField("m_DefaultProfile").rawNode()) defaultProfile_ = *n;
    if (const Node* n = values.structField("m_RebirthState").rawNode()) rebirthState_ = *n;
    if (const Node* n = values.structField("m_GlobalSave").rawNode()) global_ = *n;
    if (!defaultProfile_.hash) defaultProfile_ = makeNode("rabbids_save::Profile", 0x20, 8);
    profile_ = defaultProfile_;
}

void SaveManager::init() {
    // 0x101BCE60: the two slot names and the operation machine (idle 9).
    requests_.fill(0);
    state_ = 9;
    bool loadedGlobal = false;
    if (g_savegame_SaveInterface) {
        std::vector<u8> payload;
        if (g_savegame_SaveInterface->zd_Read("ZombiU_global", payload, 8)) {
            try {
                Node loaded = reflx::decodeNode(payload);
                if (loaded.hash == reflx::hashName("rabbids_save::Global")) {
                    global_ = std::move(loaded);
                    loadedGlobal = true;
                }
            } catch (const std::exception& e) {
                LOG_WARN("save: global file: %s", e.what());
            }
        }
    }
    if (!loadedGlobal) {
        // 0x1018E490(-1) establishes the live category defaults before
        // 0x1018E740 copies them to the new global Options record. The
        // reflected universe template has zeroes in these fields.
        optionIntSet("padSensitivity", 50);
        optionIntSet("mouseSensitivity", 50);
        optionIntSet("FOV", 60);
        optionIntSet("brightness", 60);
        optionIntSet("resolutionW", 1280);
        optionIntSet("resolutionH", 720);
        optionIntSet("volume", 100);
        optionBoolSet("fullscreen", true);  // (category 2 clears +0x1C / +0x1D: antialiasing, VSync)
        optionBoolSet("noSubtitles", true);
        optionBoolSet("PS4PrepperOnController", true);  // category 3's +7
    }
    // The display and languages the game runs with: the save's command-line block as the launch
    // read it (the live options' +0x53..+0x64)
    running_.width = optionInt("resolutionW", 1280);
    running_.height = optionInt("resolutionH", 720);
    running_.fullscreen = optionBool("fullscreen", true);
    running_.vsync = optionBool("VSync", false);
    running_.languageText = optionInt("languageText", 0);
    running_.languageAudio = optionInt("languageAudio", 0);
    const reflx::View g = viewOf(global_);
    progressionMasks_[0] = g.u32Field("progressionMaskChicken").value_or(0);
    progressionMasks_[1] = g.u32Field("progressionMaskNormal").value_or(0);
    progressionMasks_[2] = g.u32Field("progressionMaskSurvival").value_or(0);
    optionsApply();
}

bool SaveManager::busy() const {
    return state_ != 9 || (g_savegame_SaveInterface && g_savegame_SaveInterface->zd_Busy());
}

bool SaveManager::listing() const { return (requests_[2] && active()) || state_ == 0xB; }
bool SaveManager::erasing() const { return (requests_[3] && active()) || state_ == 0xC; }
bool SaveManager::loadingProfile() const { return (requests_[5] && active()) || state_ == 0xE; }
bool SaveManager::savingProfile() const { return (requests_[4] && active()) || state_ == 0xD; }

void SaveManager::eraseRequest(u32 slot) {
    if (slot >= 2) return;
    ++requests_[3];
    slot_ = slot;
}

void SaveManager::loadRequest(u32 slot) {
    if (slot >= 2) return;
    ++requests_[5];
    slot_ = slot;
}

std::vector<i32> SaveManager::optionsSnapshot() const {
    // 0x1018E1A0's fields (the live block's +0..+5, +0x38, +0x3C, +0x40, +0x4C, +0x50, +0x18, +0x1C,
    // +0xC, +0x1D, +0x24, +0x20, +0x10, +0x2C, +7, +0x28, +0x34, +0x30, +8, +0x51), by their save names
    // (0x1018E740's copy, 0x101B52D0's registration)
    std::vector<i32> v;
    for (const char* name : {"isInvertedYaxis", "isLeftHanded", "noVibration", "noAimingAssist", "noCrosshair",
                             "noSubtitles"})
        v.push_back(optionBool(name, false));
    for (const char* name : {"padSensitivity", "brightness", "soundOutput"}) v.push_back(optionInt(name, 0));
    for (const char* name : {"uplayalreadyasked", "uplayaccepted"}) v.push_back(optionBool(name, false));
    v.push_back(optionInt("FOV", 0));
    for (const char* name : {"antialiasing", "invertMouse", "VSync"}) v.push_back(optionBool(name, false));
    for (const char* name : {"resolutionH", "resolutionW", "mouseSensitivity", "volume"}) v.push_back(optionInt(name, 0));
    for (const char* name : {"PS4PrepperOnController", "fullscreen"}) v.push_back(optionBool(name, false));
    for (const char* name : {"languageAudio", "languageText", "PCControllerIconsHelp"}) v.push_back(optionInt(name, 0));
    v.push_back(optionBool("HasEnteredMenuOnce", false));
    return v;
}

u32 SaveManager::survivorHighScore() const {
    return viewOf(global_).u32Field("survivorHighScore").value_or(0);
}

void SaveManager::newGame(u32 slot) {
    // 0x101BB750: the default profile is copied, and the slot becomes writable.
    if (slot >= 2) return;
    slot_ = slot;
    profile_ = defaultProfile_;
    worlds_.clear();
    worldNodes_.clear();
    hubs_.clear();
    hasProfile_ = true;
    continued_ = false;
    treeRead();
}

bool SaveManager::zd_TestProfileSelect(bool rebirth) {
    // The tools' --profile override must change the SaveManager's state before 0x101BE4F0
    // restores it. Setting only PlayerManager's inventory was overwritten at loading-end.
    newGame(0);
    if (rebirth) {
        if (rebirthState_.hash != reflx::hashName("rabbids_save::PlayerState")) return false;
        // [I] T101: this direct-start fixture selects the rebirth equipment without a death.
        // Retail 0x101BB790 follows the state replacement with 0x102D8FB0, which fills in
        // the next survivor's DNA. Keep the current first survivor for the fixture so the
        // otherwise blank template cannot select mismatched arms, body, head and voice.
        const Node* dna = viewOf(profile_).structField("player").structField("state")
                              .structField("character").rawNode();
        if (!dna || !dna->hash) return false;
        const Node currentDna = *dna;
        Node& player = objectField(profile_, "player", "rabbids_save::Player");
        Node& state = field(player, "state", 0x20);
        state.children = {rebirthState_};
        field(state.children.front(), "character", 0x20).children = {currentDna};
        // 0x101BB790 runs 0x101BDDF0 right after the state's copy: the fixture's torch is the
        // reborn survivor's, full (99 of 99), not the template's 1
        zd_RebirthTorchesFill(state.children.front());
        treeRead();
    }
    return true;
}

void SaveManager::zd_TestSurvivalSet(bool on) {
    if (!hasProfile_) newGame(0);
    survivorMode_ = on;
    setBool(profile_, "survivorMode", on);
}

void SaveManager::zd_TestSequenceDone(i32 map, u32 key, u32 index) {
    if (!hasProfile_) newGame(0);
    // A save made in that map names it as the player state's loadedMapId, which the level's objects
    // read their records under before the state's MapOverwriter publishes the map (currentMap)
    if (!resumeMapId_) resumeMapId_ = map;
    SequencerRecord& r = worlds_[map].sequencers[key];
    if (r.details.size() <= index) r.details.resize(index + 1);
    r.details[index] |= 1;
}

void SaveManager::zd_TestActivatorDone(i32 map, u32 key) {
    if (!hasProfile_) newGame(0);
    if (!resumeMapId_) resumeMapId_ = map;
    worlds_[map].activators[key] = true;
}

void SaveManager::easyModeSet(bool on) {
    // 0x101BE870 writes Profile+5. The default profile is copied before
    // the menu applies this choice (0x101A79A0).
    if (!hasProfile_) return;
    casual_ = on;
    setBool(profile_, "easyMode", on);
}

bool SaveManager::continueLoad(u32 slot) {
    if (slot >= 2 || !g_savegame_SaveInterface) return false;
    const std::string name = "ZombiU_data_" + std::to_string(slot);
    std::vector<u8> payload;
    if (!g_savegame_SaveInterface->zd_Read(name.c_str(), payload, 2)) return false;
    try {
        Node p = reflx::decodeNode(payload);
        if (p.hash != reflx::hashName("rabbids_save::Profile")) return false;
        profile_ = std::move(p);
    } catch (const std::exception& e) {
        LOG_WARN("save: %s: %s", name.c_str(), e.what());
        return false;
    }
    slot_ = slot;
    hasProfile_ = true;
    continued_ = true;
    hubs_.clear();
    treeRead();
    return true;
}

SaveManager::SlotInfo SaveManager::slotInfo(u32 slot) const {
    // 0x101BCD90 / 0x101BD250: the PC menu reads the two ProfileInfo
    // records, with a missing or invalid record treated as an empty slot.
    SlotInfo out;
    if (slot >= 2 || !g_savegame_SaveInterface) return out;
    const std::string name = "ZombiU_info_" + std::to_string(slot);
    std::vector<u8> payload;
    if (!g_savegame_SaveInterface->zd_Read(name.c_str(), payload, 2)) return out;
    try {
        const Node info = reflx::decodeNode(payload);
        if (info.hash != reflx::hashName("rabbids_save::ProfileInfo")) return out;
        const reflx::View v = viewOf(info);
        out.present = true;
        out.gameover = v.boolField("gameover").value_or(false);
        out.dead = v.boolField("dead").value_or(false);
        out.easyMode = v.boolField("easyMode").value_or(false);
        out.survivorMode = v.boolField("survivorMode").value_or(false);
        out.playTime = v.f32Field("playTime").value_or(0);
        out.deaths = v.u32Field("deaths").value_or(0);
        out.score = v.u32Field("score").value_or(0);
        const reflx::View date = v.structField("dateAndTime");
        out.year = date.i32Field("year").value_or(0);
        out.month = date.i32Field("month").value_or(0);
        out.day = date.i32Field("day").value_or(0);
        out.hour = date.i32Field("hour").value_or(0);
        out.minute = date.i32Field("min").value_or(0);
        out.second = date.i32Field("sec").value_or(0);
    } catch (const std::exception& e) {
        LOG_WARN("save: %s: %s", name.c_str(), e.what());
    }
    return out;
}

void SaveManager::progressionMaskSet(u32 mode, u32 mask) {
    if (mode < 3) {
        progressionMasks_[mode] = mask;
        static constexpr const char* names[] = {"progressionMaskChicken", "progressionMaskNormal",
                                                "progressionMaskSurvival"};
        setU32(global_, names[mode], mask);
    }
}

void SaveManager::changed() { ++requests_[1]; }

bool SaveManager::optionBool(const char* name, bool fallback) const {
    return viewOf(global_).structField("options").boolField(name).value_or(fallback);
}

i32 SaveManager::optionInt(const char* name, i32 fallback) const {
    const auto options = viewOf(global_).structField("options");
    if (auto value = options.i32Field(name)) return *value;
    if (auto value = options.u32Field(name)) return i32(*value);
    return fallback;
}

void SaveManager::optionBoolSet(const char* name, bool value) {
    setBool(objectField(global_, "options", "rabbids_save::Options"), name, value);
}

void SaveManager::optionIntSet(const char* name, i32 value) {
    setI32(objectField(global_, "options", "rabbids_save::Options"), name, value);
}

std::vector<i32> SaveManager::keyBindings() const {
    // 0x1018E2C0 -> 0x10001C30 copies 0x84 i32 slots from the reflected
    // Options.keyBindings array into the player manager's current half.
    const reflx::View options = viewOf(global_).structField("options");
    if (options.arraySize("keyBindings") != 0x84) return {};
    std::vector<i32> slots;
    slots.reserve(0x84);
    for (size_t i = 0; i < 0x84; ++i) {
        const auto word = options.keyElement("keyBindings", i);
        if (!word) return {};
        slots.push_back(i32(*word));
    }
    // Older host saves wrote the reflection default's zero-filled array
    // without calling the retail table copier. Do not interpret all 132
    // zeroes as 132 deliberate bindings to Esc (T115).
    if (std::all_of(slots.begin(), slots.end(), [](i32 v) { return v == 0; })) return {};
    return slots;
}

void SaveManager::keyBindingsSet(const std::vector<i32>& slots) {
    if (slots.size() != 0x84) return;
    Node& options = objectField(global_, "options", "rabbids_save::Options");
    Node& a = field(options, "keyBindings", 5, 0x14);
    a.flags |= 0x10;
    a.children.clear();
    a.arrayHeader[8] = 1;
    a.elementSize = 4;
    a.elements.resize(slots.size());
    a.value.resize(slots.size() * 4);
    for (size_t i = 0; i < slots.size(); ++i) {
        a.elements[i] = i * 4;
        const u32 value = u32(slots[i]);
        for (u32 b = 0; b < 4; ++b) a.value[i * 4 + b] = u8(value >> (b * 8));
    }
}

void SaveManager::optionsApply() {
    // 0x1018E0D0's options block feeds the player's input and view, and the
    // subtitle check in 0x10298D60. The engine display/audio setting paths
    // are applied separately by their platform interfaces.
    if (PlayerManager* pm = PlayerManager::instance()) {
        pm->options.mouseSensitivity = optionInt("mouseSensitivity", 50);
        pm->options.padSensitivity = optionInt("padSensitivity", 50);
        pm->options.fov = optionInt("FOV", 60);
        pm->options.invertY = optionBool("isInvertedYaxis", false);
        pm->options.leftHanded = optionBool("isLeftHanded", false);
        pm->options.controllerIcons = optionInt("PCControllerIconsHelp", 0);
        pm->options.invertMouse = optionBool("invertMouse", false);
        if (const auto slots = keyBindings(); !slots.empty()) pm->keyBindingsLoad(slots);
        else if (const auto defaults = pm->keyBindingsSave(); defaults.size() == 0x84)
            keyBindingsSet(defaults);
    }
    if (Universe* universe = Universe::instance())
        universe->subtitlesOffSet(optionBool("noSubtitles", true));
    if (g_TeXTs_DialogSDK_Interface)
        g_TeXTs_DialogSDK_Interface->zd_LanguagesSet(optionInt("languageAudio", 0),
                                                      optionInt("languageText", 0));
    // 0x101A0D00: game-flow update sends volume / 100 to the output voice.
    if (g_slib_ai) g_slib_ai->zd_OutputVolumeSet(std::clamp(optionInt("volume", 100), 0, 100) * 0.01f);
    if (g_lynutils_DisplayInterface) {
        const f32 min = g_lynutils_DisplayInterface->zd_GammaMinGet();
        const f32 max = g_lynutils_DisplayInterface->zd_GammaMaxGet();
        g_lynutils_DisplayInterface->zd_GammaSet(
            min + (max - min) * std::clamp(optionInt("brightness", 60), 0, 100) * 0.01f);
    }
}

void SaveManager::snapshot() {
    // 0x101C0020 -> 0x101BFD50: the live player, inventory and world records into the current
    // in-memory profile. Area changes call this without a disk save.
    if (!hasProfile_) return;
    if (const PlayerManager* pm = PlayerManager::instance()) {
        if (const PlayableActor* actor = pm->actor()) {
            // 0x101BFD50 copies the live slot's +0x450, +0x448 and +0x458
            // into the reflected player state before rebirth replaces it.
            if (const zd_Player* slot = pm->player(0)) {
                Node& state = objectField(objectField(profile_, "player", "rabbids_save::Player"),
                                          "state", "rabbids_save::PlayerState");
                setU32(state, "kills", slot->kills);
                setF32(state, "playTime", f32(slot->playTime));
                // 0x1019AA90 (into +0xBB0): the six handling categories' kills as the state's xp
                // (rabbids_save::PlayerXP +0xB0: weaponsXP, packed u32s, 0x101C36F0)
                Node& weaponsXp = field(objectField(state, "xp", "rabbids_save::PlayerXP"), "weaponsXP", 6, 0x14);
                weaponsXp.flags |= 0x10;
                weaponsXp.arrayHeader[8] = 1;
                weaponsXp.children.clear();
                weaponsXp.elementSize = 4;
                weaponsXp.elements.clear();
                weaponsXp.value.clear();
                for (size_t i = 0; i < slot->weaponXp.size(); i++) {
                    weaponsXp.elements.push_back(i * 4);
                    for (u32 b = 0; b < 4; b++) weaponsXp.value.push_back(u8(u32(slot->weaponXp[i]) >> (8 * b)));
                }
                setU32(objectField(state, "score", "rabbids_save::PlayerScore"), "currentScore", slot->score);
                // 0x1019A5C0 (into +0xC08): the items seen and the weapons' perks as the player's
                // weaponProgression (rabbids_save::WeaponProgression +0x108: weapons, each a
                // rabbids_save::WeaponState {weaponType, known, perks [{perkType, active}]})
                Node& progression = objectField(objectField(profile_, "player", "rabbids_save::Player"),
                                                "weaponProgression", "rabbids_save::WeaponProgression");
                Node& weapons = array(progression, "weapons");
                for (const zd_Player::zd_WeaponState& w : slot->weaponProgressionCapture()) {
                    Node n = makeNode("rabbids_save::WeaponState", 0x20, 4);
                    setI32(n, "weaponType", w.type);
                    setBool(n, "known", w.known);
                    Node& perks = array(n, "perks");
                    for (const auto& perk : w.perks) {
                        Node e = makeNode("rabbids_save::WeaponPerkState", 0x20, 4);
                        setI32(e, "perkType", perk.first);
                        setBool(e, "active", perk.second);
                        perks.children.push_back(std::move(e));
                    }
                    weapons.children.push_back(std::move(n));
                }
            }
            health_ = actor->healthOf(false);
            hasHealth_ = true;
            if (const DRCManager* drc = DRCManager::instance())
                if (const AppInventory* inv = drc->inventory()) {
                    inventory_.nbSlot = inv->slotCount();
                    inventory_.nbHolster = inv->holsterCount();
                    inventory_.currentItem = inv->currentSlot();
                    inventory_.items.clear();
                    inventory_.hotkeys = 0;
                    for (i32 i = 0; i < 4; i++) {
                        const i32 selected = inv->hotkey(i);
                        inventory_.hotkeys |= u32(selected < 0 ? 31 : selected) << (5 * i);
                    }
                    for (i32 i = 0; i < inv->slotCount(); i++) {
                        const auto& s = inv->slot(i);
                        i32 count = s.count;
                        if (s.type == 0x1F6 || s.type == 0x1F7) count = i32(actor->flashLightBattery());
                        inventory_.items.push_back({s.type, count, s.countMax});
                    }
                    for (i32 i = 0; i < inv->holsterCount(); i++) {
                        const auto& s = inv->holster(i);
                        inventory_.items.push_back({s.type, s.count, s.countMax});
                    }
                }
            // 0x101BFD50, with the DRC manager after the inventory's and the quest items': the macro
            // map's state into +0xCC8 (0x102AAE70 -> 0x101BFC00 -> 0x10214E90)
            if (const DRCManager* drc = DRCManager::instance())
                if (const APPMacroMap* map = drc->macroMap()) map->stateRecord(macromap_);
        }
    }
    // 0x101BFD50's end, with the game player whether or not it has an actor: the pad's level
    // (0x1019A920 into +0xD3C)
    if (const PlayerManager* pm = PlayerManager::instance())
        if (const zd_Player* slot = pm->player(0)) drcLevel_ = slot->drcLevel;
    // With the game manager, its discovered shortcuts into +0xD50 (0x101B34A0)
    if (const GameManager* gm = GameManager::instance()) shortcuts_ = gm->shortcutsRecord();
    if (const MissionManager* mm = MissionManager::instance()) missions_ = mm->saveCapture();
    ressourcesCapture();  // 0x102C5C90 (+0xD90)
    questCapture();
    treeUpdate();
    note("save: snapshot in memory");
}

void SaveManager::restore() {
    // 0x101BE4F0 -> 0x101BE380: the profile is read before the loading state's set-up creates
    // the actor. Its inventory and health are applied when that new actor is made.
    if (!hasProfile_) return;
    if (PlayerManager* pm = PlayerManager::instance()) pm->zd_InventoryStateSet(&inventory_);
    if (PlayerManager* pm = PlayerManager::instance(); pm && !usedCharacters_.empty())
        pm->survivorUsedSet(usedCharacters_);
    // With the game manager, its shortcuts from +0xD50 (0x101B3430)
    if (GameManager* gm = GameManager::instance()) gm->shortcutsRestore(shortcuts_);
}

void SaveManager::missionsRestore() {
    // 0x102E8A60 calls 0x101BE270 at the mission manager's init. The loading state requests
    // WOR_Reinit after 0x101BE4F0, so applying the record here would be erased by its reset.
    if (hasProfile_)
        if (MissionManager* mm = MissionManager::instance()) mm->saveRestore(missions_);
}

void SaveManager::playerApply() {
    if (!hasProfile_) return;
    if (PlayerManager* pm = PlayerManager::instance())
        if (PlayableActor* actor = pm->actor()) {
            // 0x101BE380: the health (+0xB84) only without a new character (+0xB00); the kills,
            // the float play time (double +0x448) and the score (+0x458) always, so a reborn
            // survivor starts from the rebirth state's zeros rather than the dead one's.
            if (!newCharacter_ && hasHealth_) actor->healthSet(health_, false, false);
            const reflx::View state = viewOf(profile_).structField("player").structField("state");
            if (zd_Player* slot = pm->player(0)) {
                // 0x1019A460 (+0xC08): the items seen and the weapons' perks from the player's
                // weaponProgression, before the inventory's load (0x1024A7A0) sees its items
                const reflx::View progression = viewOf(profile_).structField("player").structField("weaponProgression");
                std::vector<zd_Player::zd_WeaponState> states;
                for (size_t i = 0, n = progression.arraySize("weapons"); i < n; i++) {
                    const reflx::View w = progression.element("weapons", i);
                    zd_Player::zd_WeaponState st;
                    st.type = w.i32Field("weaponType").value_or(-1);
                    st.known = w.boolField("known").value_or(false);
                    for (size_t j = 0, m = w.arraySize("perks"); j < m; j++) {
                        const reflx::View e = w.element("perks", j);
                        st.perks.push_back({e.i32Field("perkType").value_or(0), e.boolField("active").value_or(false)});
                    }
                    states.push_back(std::move(st));
                }
                slot->weaponProgressionRestore(states);
                slot->kills = state.u32Field("kills").value_or(0);
                // 0x1019AA30 (+0xBB0): the six categories' kills 0, then the saved ones (six at most)
                slot->weaponXp.fill(0);
                const reflx::View xp = state.structField("xp");
                for (size_t i = 0, n = xp.arraySize("weaponsXP"); i < n && i < 6; i++)
                    slot->weaponXp[i] = i32(xp.keyElement("weaponsXP", i).value_or(0));
                // +0x454: the profile's stats.deaths (+0xBC4)
                slot->deaths = viewOf(profile_).structField("player").structField("stats").u32Field("deaths").value_or(0);
                slot->playTime = state.f32Field("playTime").value_or(0);
                slot->score = state.structField("score").u32Field("currentScore").value_or(0);
                // 0x1019A420: the pad's level as saved, stored directly (not 0x1019A820, so the
                // quest items' pad keeps its own count)
                slot->drcLevel = drcLevel_;
            }
            // With the DRC manager, after the quest items' (0x102111E0): the macro map's state from
            // +0xCC8 (0x102AAE70 -> 0x101BE220 -> 0x10214A30)
            if (DRCManager* drc = DRCManager::instance())
                if (APPMacroMap* map = drc->macroMap()) map->stateRestore(macromap_);
        }
}

void SaveManager::questCapture() {
    // 0x101C00E0 -> 0x10211320: the first 15 regular entries, three document entries,
    // then the backpack, without the UI's empty slots.
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* app = drc ? drc->questItems() : nullptr;
    if (!app || !app->isReady()) return;
    quest_.items.clear();
    quest_.missionItems.clear();
    for (i32 i = 0; i < app->savedItemsCount(); i++) {
        const auto& e = app->entry(i);
        if (e.type != -1) quest_.items.push_back({e.type, e.count});
    }
    for (i32 i = 0; i < app->savedDocumentsCount(); i++) {
        const auto& e = app->entry(15 + i);
        if (e.type != -1) quest_.missionItems.push_back({e.type, e.count});
    }
    const auto& backpack = app->entry(APPQuestItems::kBackpack);
    quest_.backpack = {backpack.type, backpack.count};
}

bool SaveManager::missionItemsLose(core::Vec3 position, bool keep) {
    // 0x101BD2C0
    const Universe* u = Universe::instance();
    const i32 map = u ? const_cast<Universe*>(u)->gameFlow().mapId() : 0;
    if (!map || quest_.missionItems.empty() || quest_.missionItems.front().type == -1) return false;
    if (keep) {
        QuestItemLost r;
        r.id = quest_.lostItems.empty() ? 0 : quest_.lostItems.back().id + 1;
        r.world = map;
        r.position = position;
        r.items = quest_.missionItems;  // 0x10199CB0
        char text[96];
        std::snprintf(text, sizeof text, "save: %zu mission items lost, record %u at %.3f %.3f %.3f in map %d",
                      r.items.size(), r.id, r.position.x, r.position.y, r.position.z, map);
        note(text);
        quest_.lostItems.push_back(std::move(r));
    } else {
        note("save: mission items lost");
    }
    quest_.missionItems.clear();
    return true;
}

std::vector<SaveManager::QuestItemLost> SaveManager::lostItemsOfMap(i32 map) const {
    // 0x101BB610: the out list emptied first; every record of the map, in order
    std::vector<QuestItemLost> out;
    if (!map) return out;
    for (const QuestItemLost& r : quest_.lostItems)
        if (r.world == map) out.push_back(r);
    return out;
}

bool SaveManager::lostItemsFound(u32 id) {
    // 0x101BCB10
    for (auto it = quest_.lostItems.begin(); it != quest_.lostItems.end(); ++it) {
        if (it->id != id) continue;
        char text[96];
        std::snprintf(text, sizeof text, "save: lost record %u found, %zu mission items back", id, it->items.size());
        note(text);
        quest_.missionItems.insert(quest_.missionItems.end(), it->items.begin(), it->items.end());
        quest_.lostItems.erase(it);
        return true;
    }
    return false;
}

void SaveManager::requestProfileSave() {
    if (hasProfile_) ++requests_[4];  // 0x101BE7D0, +0xEC8
}

void SaveManager::resumeSet(u32 wog, i32 mapId) {
    // 0x101BFC20: the bed picks the state to continue from; the snapshot itself does not.
    resumeWog_ = wog;
    resumeMapId_ = mapId;
    treeUpdate();
}

void SaveManager::lastZombieRecord(i32 map, core::Vec3 position, bool infected) {
    // 0x101BFE90: the dead survivor's DNA, position and carried items are copied before the
    // snapshot and before 0x101BB790 replaces the player state. The live backpack is authoritative.
    if (!hasProfile_ || !map) return;
    LastZombie record;
    record.map = map;
    record.position = position;
    record.infected = infected;  // +0xCB8
    const PlayerManager* pm = PlayerManager::instance();
    if (const zd_Player* player = pm ? pm->player(0) : nullptr) record.backpackLevel = player->drcLevel;
    const reflx::View state = viewOf(profile_).structField("player").structField("state");
    record.score = state.structField("score").u32Field("currentScore").value_or(0);
    if (const Node* dna = state.structField("character").rawNode()) record.dna = *dna;
    const DRCManager* drc = DRCManager::instance();
    if (const AppInventory* inv = drc ? drc->inventory() : nullptr) {
        // 0x101BFE90 calls 0x101F9BF0(record.inventory, 1): its true flag
        // skips the initial Browning, bat and both torch states. The save's
        // ordinary inventory snapshot calls the same function without this filter.
        auto retained = [](i32 type) { return type != 1 && type != 6 && type != 0x1F6 && type != 0x1F7; };
        for (i32 i = 0; i < inv->slotCount(); i++) {
            const auto& item = inv->slot(i);
            if (item.type >= 0 && item.count != 0 && retained(item.type))
                record.inventory.push_back({item.type, item.count});
        }
        for (i32 i = 0; i < inv->holsterCount(); i++) {
            const auto& item = inv->holster(i);
            if (item.type >= 0 && item.count != 0 && retained(item.type))
                record.inventory.push_back({item.type, item.count});
        }
    }
    lastZombie_ = std::move(record);
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& zombie = objectField(player, "lastZombie", "rabbids_save::PlayerZombie");
    setBool(zombie, "fakePlayerZombie", false);
    setBool(zombie, "m_IsInfected", infected);
    setI32(zombie, "backpackLevel", lastZombie_.backpackLevel);
    setU32(zombie, "ScoreWhenDead", lastZombie_.score);
    setVec3(zombie, "position", position);
    setI32(objectField(zombie, "world", "data::EnumRef"), "m_value", map);
    if (lastZombie_.dna.hash) {
        Node& character = field(zombie, "CharacterDNA", 0x20);
        character.children = {lastZombie_.dna};
    }
    Node& content = objectField(zombie, "inventory", "rabbids_save::InventoryContent");
    Node& items = array(content, "items");
    for (const ZombieItem& item : lastZombie_.inventory) {
        Node n = makeNode("rabbids_save::InventoryItem", 0x20, 4);
        setI32(n, "type", item.type);
        setI32(n, "count", item.count);
        items.children.push_back(std::move(n));
    }
    setI32(objectField(player, "zombifiedMapId", "data::EnumRef"), "m_value", map);
    note(infected ? "death: the previous survivor's zombie recorded (infected)"
                  : "death: the previous survivor's zombie recorded (not infected: a body)");
}

void SaveManager::lastZombieFamilySet(i32 family, u32 enumKey) {
    // 0x101BE8A0 -> 0x102FE270: copy both words of the record's
    // m_SpawnData.m_Family (+0xC58), leaving every other DNA choice intact.
    Node& spawn = objectField(lastZombie_.dna, "m_SpawnData", "rabbids::Entity_ChoosenSpawnData_Extended");
    Node& ref = objectField(spawn, "m_Family", "data::EnumRef");
    setI32(ref, "m_value", family);
    put32(field(ref, "m_enumKey", 0x27), enumKey);
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& record = objectField(player, "lastZombie", "rabbids_save::PlayerZombie");
    field(record, "CharacterDNA", 0x20).children = {lastZombie_.dna};
}

const SaveManager::LastZombie* SaveManager::lastZombieForMap(i32 map) const {
    // 0x101BCD00: a record is offered only in the map where the survivor died.
    return map && lastZombie_.map == map ? &lastZombie_ : nullptr;
}

void SaveManager::rebirth(bool useRebirthState) {
    // 0x101BB790: one replacement per survivor. Preserve the dead survivor's score and time,
    // then replace only the player state; missions, worlds and the zombie record survive.
    if (!hasProfile_ || newCharacter_) return;
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& old = objectField(player, "state", "rabbids_save::PlayerState");
    const reflx::View before = viewOf(old);
    lastDeathScore_ = before.structField("score").u32Field("currentScore").value_or(0);
    const f32 playTime = before.f32Field("playTime").value_or(0);
    const i32 current = before.structField("character").u32Field("name").value_or(0);
    Node& stats = objectField(player, "stats", "rabbids_save::PlayerStats");
    const reflx::View previous = viewOf(stats);
    setU32(stats, "deaths", previous.u32Field("deaths").value_or(0) + 1);
    setU32(stats, "highScore", std::max(previous.u32Field("highScore").value_or(0), lastDeathScore_));
    setF32(stats, "combinedPlayTime", previous.f32Field("combinedPlayTime").value_or(0) + playTime);
    const Node* replacement = useRebirthState ? &rebirthState_
                                              : viewOf(defaultProfile_).structField("player").structField("state").rawNode();
    if (!replacement || !replacement->hash) return;
    field(player, "state", 0x20).children = {*replacement};
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    zd_RebirthTorchesFill(state);  // 0x101BDDF0
    setBool(state, "newCharacter", true);
    if (PlayerManager* pm = PlayerManager::instance()) {
        const PlayerManager::Survivor selected = pm->survivorNext(current, usedCharacters_);
        Node& dna = objectField(state, "character", "rabbids_save::PlayerDna");
        setU32(dna, "name", selected.index);
        Node& spawn = objectField(dna, "m_SpawnData", "rabbids::Entity_ChoosenSpawnData_Extended");
        static constexpr const char* fields[] = {"m_Family", "m_Template", "m_ShapeIdx", "m_HeadId", "m_SkinSet",
                                                 "m_SkinColor", "m_UpBodyMat", "m_UpBodyColor", "m_LowBodyMat",
                                                 "m_LowBodyColor", "m_BankSoundIndex"};
        for (size_t i = 0; i < std::size(fields); i++) {
            if (i == 2 || i == 10)
                setI32(spawn, fields[i], selected.spawn[i]);
            else
                setI32(objectField(spawn, fields[i], "data::EnumRef"), "m_value", selected.spawn[i]);
        }
        setBool(objectField(dna, "idInfos", "rabbids::CharacterIdInfos"), "m_IsWoman", selected.woman);
        Node& characters = field(objectField(profile_, "playerManager", "rabbids_save::PlayerManagerSave"),
                                 "characters", 2, 0x14);
        characters.flags |= 0x10;
        characters.children.clear();
        bytesSet(characters, usedCharacters_);
    }
    treeRead();
    note("rebirth: player state replaced from the universe's template");
}

reflx::View SaveManager::spawnData() const {
    if (!hasProfile_) return {};
    return viewOf(profile_).structField("player").structField("state").structField("character").structField("m_SpawnData");
}

reflx::View SaveManager::characterDna() const {
    if (!hasProfile_) return {};
    return viewOf(profile_).structField("player").structField("state")
        .structField("character");
}

u32 SaveManager::deathBestScore() const {
    // 0x1019EB40 / 0x1019E870: the campaign's profile high score or the
    // global Survival score, before the recap's max with this life.
    return survivorMode_ ? viewOf(global_).u32Field("survivorHighScore").value_or(0)
                         : viewOf(profile_).structField("player").structField("stats")
                               .u32Field("highScore").value_or(0);
}

u32 SaveManager::profileHighScore() const {
    if (!hasProfile_) return 0;
    return viewOf(profile_).structField("player").structField("stats").u32Field("highScore").value_or(0);
}

u32 SaveManager::survivorIndex() const {
    // The active PlayerDna's name, read by 0x102D8FB0 when the next name is selected.
    if (!hasProfile_) return 0;
    return viewOf(profile_).structField("player").structField("state")
        .structField("character").u32Field("name").value_or(0);
}

void SaveManager::newCharacterClear() {
    // 0x101BFCC0: +0xB00 = 0 (its DNA's name, id infos and spawn data are the rebirth's here, T88)
    if (!hasProfile_) return;
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    setBool(state, "newCharacter", false);
    newCharacter_ = false;
    note("rebirth: the new character's flag cleared at the player manager's start");
}

void SaveManager::newCharacterIdentitySet(i32 firstName, i32 lastName, i32 job, i32 age, bool woman) {
    // 0x101BFCC0
    if (!hasProfile_ || !newCharacter_) return;
    Node& state = objectField(objectField(profile_, "player", "rabbids_save::Player"),
                              "state", "rabbids_save::PlayerState");
    Node& dna = objectField(state, "character", "rabbids_save::PlayerDna");
    // (profileName, which 0x101BFCC0 empties, is absent from the rebirth state that replaced
    // the player state: [I] the string isn't written here)
    Node& ids = objectField(dna, "idInfos", "rabbids::CharacterIdInfos");
    setU32(ids, "m_FirstName", u32(firstName));
    setU32(ids, "m_LastName", u32(lastName));
    setU32(ids, "m_Job", u32(job));
    setI32(ids, "m_Age", age);
    setBool(ids, "m_IsWoman", woman);
}

void SaveManager::newCharacterLookSet(const Shape_Manager::SpawnData& look) {
    // 0x102D9470 -> 0x1027B930 -> 0x101BFCC0 copies the preview's resolved
    // Entity_ChoosenSpawnData back into the current DNA, including its chosen
    // skin and outfit materials. Copying only the accessory left later
    // survivors' first-person arms with the pre-preview skin colour.
    if (!hasProfile_ || !newCharacter_) return;
    Node& state = objectField(objectField(profile_, "player", "rabbids_save::Player"),
                              "state", "rabbids_save::PlayerState");
    Node& dna = objectField(state, "character", "rabbids_save::PlayerDna");
    Node& spawn = objectField(dna, "m_SpawnData", "rabbids::Entity_ChoosenSpawnData_Extended");
    setI32(spawn, "m_ShapeIdx", look.shape);
    for (const auto& [name, value] : std::initializer_list<std::pair<const char*, i32>>{
             {"m_HeadId", look.head}, {"m_SkinSet", look.skinSet}, {"m_SkinColor", look.skinColor},
             {"m_UpBodyMat", look.upBodyMat}, {"m_UpBodyColor", look.upBodyColor},
             {"m_LowBodyMat", look.lowBodyMat}, {"m_LowBodyColor", look.lowBodyColor}})
        setI32(objectField(spawn, name, "data::EnumRef"), "m_value", value);
    setI32(spawn, "m_AccessoryIdx", look.accessory);
    setBool(spawn, "m_bHasHat", look.hasHat);
}

void SaveManager::gameOver() {
    // 0x101BFB60(1): mark the profile finished, count the death, zero this survivor's score.
    if (!hasProfile_) return;
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    lastDeathScore_ = viewOf(state).structField("score").u32Field("currentScore").value_or(0);
    Node& stats = objectField(player, "stats", "rabbids_save::PlayerStats");
    setU32(stats, "deaths", viewOf(stats).u32Field("deaths").value_or(0) + 1);
    setBool(profile_, "gameover", true);
    setU32(objectField(state, "score", "rabbids_save::PlayerScore"), "currentScore", 0);
    note("death: profile marked game over");
}

void SaveManager::deathRecap() {
    // 0x101A3D30, sent after the death screen's three seconds. FIRe's movie is not mirrored [I];
    // keep the exact survivor and best-score numbers for the flow log and Survival high score.
    const reflx::View stats = viewOf(profile_).structField("player").structField("stats");
    u32 best = stats.u32Field("highScore").value_or(0);
    if (survivorMode_) {
        best = viewOf(global_).u32Field("survivorHighScore").value_or(0);
        if (lastDeathScore_ > best) {
            best = lastDeathScore_;
            setU32(global_, "survivorHighScore", best);
            changed();  // 0x101BCDE0
        }
    }
    zd_FlowEvent event{zd_FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "death: recap score %u best %u deaths %u", lastDeathScore_, best,
                  stats.u32Field("deaths").value_or(0));
    zd_FlowLogAdd(event);
}

i32 SaveManager::currentMap() const {
    const Universe* u = Universe::instance();
    const i32 active = u ? const_cast<Universe*>(u)->gameFlow().mapId() : 0;
    // The menu loads the slot before the state/world initialises and MapOverwriter publishes its
    // map id. A saved object's init already needs the resume map's records at that point.
    return active ? active : resumeMapId_;
}

SaveManager::World* SaveManager::currentWorld() {
    const i32 map = currentMap();
    return map ? &worlds_[map] : nullptr;
}

const SaveManager::World* SaveManager::currentWorld() const {
    const i32 map = currentMap();
    const auto it = worlds_.find(map);
    return it != worlds_.end() ? &it->second : nullptr;
}

void SaveManager::sequencerWrite(u32 key, const SequencerRecord& record) {
    if (World* w = currentWorld()) w->sequencers[key] = record;
}

std::optional<SaveManager::SequencerRecord> SaveManager::sequencerRead(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->sequencers.find(key); it != w->sequencers.end()) return it->second;
    return std::nullopt;
}

void SaveManager::doorWrite(u32 key, const DoorRecord& record) {
    if (World* w = currentWorld()) w->doors[key] = record;
}

std::optional<SaveManager::DoorRecord> SaveManager::doorRead(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->doors.find(key); it != w->doors.end()) return it->second;
    return std::nullopt;
}

void SaveManager::spawnerWrite(u32 key, bool dontRespawn) {
    if (World* w = currentWorld()) w->spawners[key] = dontRespawn;
}

void SaveManager::activatorWrite(u32 key, bool done) {
    if (World* w = currentWorld()) w->activators[key] = done;
}

bool SaveManager::activatorDone(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->activators.find(key); it != w->activators.end()) return it->second;
    return false;
}

bool SaveManager::spawnerDontRespawn(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->spawners.find(key); it != w->spawners.end()) return it->second;
    return false;
}

void SaveManager::ladderWrite(u32 key, bool unfold) {
    if (World* w = currentWorld()) w->ladders[key] = unfold;
}

bool SaveManager::ladderUnfolded(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->ladders.find(key); it != w->ladders.end()) return it->second;
    return false;
}

void SaveManager::pickupWrite(u32 key, bool taken) {
    if (World* w = currentWorld()) w->pickups[key] = taken;
}

bool SaveManager::pickupTaken(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->pickups.find(key); it != w->pickups.end()) return it->second;
    return false;
}

void SaveManager::lootWrite(u32 key, const std::vector<LootItem>& items) {
    if (World* w = currentWorld()) w->loots[key] = items;
}

const std::vector<SaveManager::LootItem>* SaveManager::lootRead(u32 key) const {
    // 0x101BE180 looks in the current map's world only (0x101BCC80: none made)
    if (const World* w = currentWorld())
        if (auto it = w->loots.find(key); it != w->loots.end()) return &it->second;
    return nullptr;
}

void SaveManager::dialogWrite(u32 key, u32 index) {
    if (World* w = currentWorld()) w->dialogs[key] = index;
}

const std::vector<SaveManager::LootItem>* SaveManager::lootReadMap(i32 map, u32 key) const {
    // 0x101C0E70: the first world of that map id (+0xD44, 0xD8 each) with a record of the key
    if (const auto w = worlds_.find(map); w != worlds_.end())
        if (const auto it = w->second.loots.find(key); it != w->second.loots.end()) return &it->second;
    return nullptr;
}

void SaveManager::hubWrite(u32 key, bool scanned) {
    // 0x101C0220: 0x101B7550 finds or adds the current world's record (none without a map)
    if (const i32 map = currentMap()) hubs_[map][key] = scanned;
}

bool SaveManager::hubScanned(u32 key) const {
    // 0x101BE770: the current world's record (0x101BCC80), false without one
    const auto w = hubs_.find(currentMap());
    if (w == hubs_.end()) return false;
    const auto it = w->second.find(key);
    return it != w->second.end() && it->second;
}

void SaveManager::notebookCapture(const APPNotebook* app) {
    // 0x101BFC80: with the notebook, its lists' acquired pages into +0xE04 (0x1021A540)
    if (!app) return;
    const auto lists = app->capture();
    for (size_t l = 0; l < lists.size(); l++) notebook_[l] = lists[l];
}

void SaveManager::notebookRestore(APPNotebook* app) const {
    // 0x101BE2F0: with the notebook, its pages of +0xE04's acquired (0x1021A420)
    if (!app) return;
    std::array<std::vector<std::pair<i32, u32>>, APPNotebook::kLists> lists;
    for (size_t l = 0; l < lists.size(); l++) lists[l] = notebook_[l];
    app->restore(lists);
}

void SaveManager::gameManualCapture(const APPGameManual* app) {
    // 0x101BFB40: with the manual, its lists' acquired pages into +0xDB4 (0x102345B0)
    if (!app) return;
    const auto lists = app->capture();
    for (size_t l = 0; l < lists.size(); l++) gameManual_[l] = lists[l];
}

void SaveManager::gameManualRestore(APPGameManual* app) const {
    // 0x101BE080: with the manual, its pages of +0xDB4's acquired (0x102344D0)
    if (!app) return;
    APPGameManual::Saved lists;
    for (size_t l = 0; l < lists.size(); l++) lists[l] = gameManual_[l];
    app->restore(lists);
}

void SaveManager::ressourcesCapture() {
    // 0x101C0100: with the resources manager, its lists into +0xD90 (0x102C5C90: emptied first)
    const RessourcesManager* m = RessourcesManager::instance();
    if (!m) return;
    ressources_.clear();
    for (const RessourcesManager::Item& r : m->capture()) ressources_.push_back({r.qty, r.type, r.mapId, r.area});
}

void SaveManager::ressourcesRestore() {
    // 0x101BE570: with the resources manager, its lists from +0xD90 (0x102C4F70)
    RessourcesManager* m = RessourcesManager::instance();
    if (!m) return;
    std::vector<RessourcesManager::Item> saved;
    for (const Ressource& r : ressources_) saved.push_back({r.qty, r.type, r.mapId, r.area});
    m->restore(saved);
}

void SaveManager::scannedHubsCapture() {
    // 0x101C0130: with the resources manager, its scanned areas into +0xDA4 (0x102C5C10)
    if (const RessourcesManager* m = RessourcesManager::instance()) scannedHubs_ = m->scannedCapture();
}

void SaveManager::scannedHubsRestore() {
    // 0x101BE5A0: with the resources manager, the areas of +0xDA4 scanned (0x102C4EF0)
    if (RessourcesManager* m = RessourcesManager::instance()) m->scannedRestore(scannedHubs_);
}

std::optional<u32> SaveManager::dialogRead(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->dialogs.find(key); it != w->dialogs.end()) return it->second;
    return std::nullopt;
}

void SaveManager::treeUpdate() {
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    if (hasHealth_) setF32(state, "health", health_);
    if (resumeWog_) put32(field(state, "loadedWog", 0x28), resumeWog_);
    if (resumeMapId_) setI32(objectField(state, "loadedMapId", "data::EnumRef"), "m_value", resumeMapId_);
    Node& layout = objectField(state, "inventoryLayout", "rabbids_save::InventoryLayout");
    setI32(layout, "nb_slot", inventory_.nbSlot);
    setI32(layout, "nb_holster", inventory_.nbHolster);
    setU32(layout, "hotkeyAssignments", inventory_.hotkeys);
    Node templateItem = makeNode("rabbids_save::InventoryItem", 0x20, 4);
    if (Node* old = find(layout, "items"); old && !old->children.empty()) templateItem = old->children.front();
    Node& items = array(layout, "items");
    for (const auto& item : inventory_.items) {
        Node n = templateItem;
        setI32(n, "type", item.type);
        setI32(n, "count", item.count);
        setI32(n, "countMax", item.countMax);
        items.children.push_back(std::move(n));
    }
    setI32(objectField(state, "inventoryState", "rabbids_save::PlayerInventoryState"), "currentItem",
           inventory_.currentItem);
    if (const PlayerManager* pm = PlayerManager::instance()) usedCharacters_ = pm->survivorUsed();
    if (!usedCharacters_.empty()) {
        Node& characters = field(objectField(profile_, "playerManager", "rabbids_save::PlayerManagerSave"),
                                 "characters", 2, 0x14);
        characters.flags |= 0x10;
        characters.children.clear();
        bytesSet(characters, usedCharacters_);
    }
    // 0x101B6F20: QuestItemsState's items, missionItems (QuestItem arrays), lostItems (QuestItemLost)
    // and backPackItem
    Node& quest = objectField(player, "questItemsState", "rabbids_save::QuestItemsState");
    auto putQuestArray = [&](const char* name, const std::vector<QuestItem>& values) {
        Node& a = array(quest, name);
        for (const QuestItem& item : values) {
            Node n = makeNode("rabbids_save::QuestItem", 0x20, 4);
            setI32(n, "type", item.type);
            setI32(n, "count", item.count);
            a.children.push_back(std::move(n));
        }
    };
    putQuestArray("items", quest_.items);
    putQuestArray("missionItems", quest_.missionItems);
    // rabbids_save::QuestItemLost (0x101B6E10): items (QuestItems), world (data::EnumRef), position
    // (a vec3), id (a u32)
    Node& lost = array(quest, "lostItems");
    for (const QuestItemLost& r : quest_.lostItems) {
        Node n = makeNode("rabbids_save::QuestItemLost", 0x20, 4);
        Node& items = array(n, "items");
        for (const QuestItem& item : r.items) {
            Node e = makeNode("rabbids_save::QuestItem", 0x20, 4);
            setI32(e, "type", item.type);
            setI32(e, "count", item.count);
            items.children.push_back(std::move(e));
        }
        setI32(objectField(n, "world", "data::EnumRef"), "m_value", r.world);
        setVec3(n, "position", r.position);
        setU32(n, "id", r.id);
        lost.children.push_back(std::move(n));
    }
    Node& backpack = objectField(quest, "backPackItem", "rabbids_save::QuestItem");
    setI32(backpack, "type", quest_.backpack.type);
    setI32(backpack, "count", quest_.backpack.count);
    setI32(player, "DRC_Level", drcLevel_);  // 0x101C4160's field at +0x23C (type 5)
    // Profile +0x2BC (0x101C6930): rabbids_save::GameManual's five lists of rabbids_save::PageGameManual
    // (0x101C6E50: m_PageId, a data::EnumRef, +0; m_Pageacquired, a bool, +8)
    static constexpr const char* kGameManualLists[5] = {"m_controlList", "m_survivalRulesList", "m_prepperPadList",
                                                        "m_backpackList", "m_safehouseList"};
    Node& gameManual = objectField(profile_, "gamemanual", "rabbids_save::GameManual");
    for (size_t l = 0; l < 5; l++) {
        Node& list = array(gameManual, kGameManualLists[l]);
        for (const auto& page : gameManual_[l]) {
            Node n = makeNode("rabbids_save::PageGameManual", 0x20, 4);
            Node& id = objectField(n, "m_PageId", "data::EnumRef");
            setI32(id, "m_value", page.first);
            setU32(id, "m_enumKey", page.second);
            setBool(n, "m_Pageacquired", true);
            list.children.push_back(std::move(n));
        }
    }
    // Profile +0x30C (0x101C6C00): rabbids_save::Notebook's six lists of rabbids_save::PageNotebook
    // (0x101C6F00: m_PageId, a data::EnumRef, +0; m_Pageacquired, a bool, +8)
    static constexpr const char* kNotebookLists[6] = {"m_letterDeeList",     "m_newspapersList",    "m_queenLettersList",
                                                      "m_prophecyNotesList", "m_survivorNotesList", "m_variousItemsList"};
    Node& notebook = objectField(profile_, "notebook", "rabbids_save::Notebook");
    for (size_t l = 0; l < 6; l++) {
        Node& list = array(notebook, kNotebookLists[l]);
        for (const auto& page : notebook_[l]) {
            Node n = makeNode("rabbids_save::PageNotebook", 0x20, 4);
            Node& id = objectField(n, "m_PageId", "data::EnumRef");
            setI32(id, "m_value", page.first);
            setU32(id, "m_enumKey", page.second);
            setBool(n, "m_Pageacquired", true);
            list.children.push_back(std::move(n));
        }
    }
    // rabbids_save::MacromapState (0x101B6AF0): the macro map's record (+0xCC8), every field a u32
    Node& macromap = objectField(player, "macromapState", "rabbids_save::MacromapState");
    u32sSet(macromap, "visibleLevelParts", macromap_.visibleLevelParts);
    u32sSet(macromap, "visibleShelter", macromap_.visibleShelter);
    u32sSet(macromap, "visibleSewer", macromap_.visibleSewer);
    u32sSet(macromap, "visibleLinks", macromap_.visibleLinks);
    u32sSet(macromap, "visibleNames", macromap_.visibleNames);
    u32sSet(macromap, "visiblePins", macromap_.visiblePins);
    setU32(macromap, "zombiePlayerLevel", u32(macromap_.zombiePlayerLevel));
    setU32(macromap, "objectiveLevel", u32(macromap_.objectiveLevel));
    setU32(macromap, "missionItemsLevel", u32(macromap_.missionItemsLevel));
    setU32(macromap, "currentShelter", u32(macromap_.currentShelter));
    setU32(macromap, "currentLevel", u32(macromap_.currentLevel));
    // rabbids_save::Shortcuts (0x101C7980): unlockedShortcuts, the ids of +0xD50
    Node& unlocked = field(objectField(profile_, "shortcuts", "rabbids_save::Shortcuts"), "unlockedShortcuts", 5, 0x14);
    unlocked.flags |= 0x10;
    unlocked.arrayHeader[8] = 1;
    i32sSet(unlocked, shortcuts_);
    // Profile +0x298 (0x101C7840): rabbids_save::RessourceDistribution's ressourceDistribution, each a
    // rabbids_save::Ressource (0x101C7730: qty +0, ressourceType +4, mapId +8, areaId +0xC, u32s);
    // its deeLettersUnlocked (+0x10, a bool) as read
    Node& distribution = objectField(profile_, "ressourceDistribution", "rabbids_save::RessourceDistribution");
    Node& ressources = array(distribution, "ressourceDistribution");
    for (const Ressource& r : ressources_) {
        Node n = makeNode("rabbids_save::Ressource", 0x20, 4);
        setU32(n, "qty", u32(r.qty));
        setU32(n, "ressourceType", u32(r.type));
        setU32(n, "mapId", u32(r.mapId));
        setU32(n, "areaId", u32(r.area));
        ressources.children.push_back(std::move(n));
    }
    // Profile +0x2AC (0x101C78F0): rabbids_save::ScannedHUB's scannedHub, packed i32s (0x101C5D10)
    Node& hubs = field(objectField(profile_, "HUBStatus", "rabbids_save::ScannedHUB"), "scannedHub", 5, 0x14);
    hubs.flags |= 0x10;
    hubs.arrayHeader[8] = 1;
    hubs.children.clear();
    hubs.elementSize = 4;
    hubs.elements.clear();
    hubs.value.clear();
    for (size_t i = 0; i < scannedHubs_.size(); i++) {
        hubs.elements.push_back(i * 4);
        for (u32 b = 0; b < 4; b++) hubs.value.push_back(u8(u32(scannedHubs_[i]) >> (8 * b)));
    }
    Node& worlds = array(profile_, "worlds");
    for (const auto& [mapId, record] : worlds_) {
        Node n = worldNodes_.contains(mapId) ? worldNodes_.at(mapId)
                                             : makeNode("rabbids_save::World", 0x20, 4);
        setI32(objectField(n, "mapId", "data::EnumRef"), "m_value", mapId);
        Node& sequences = array(n, "sequencerLDComplete");
        for (const auto& [key, value] : record.sequencers) sequences.children.push_back(sequenceNode(key, value));
        Node& doors = array(n, "doors");
        for (const auto& [key, value] : record.doors) doors.children.push_back(doorNode(key, value));
        Node& spawners = array(n, "spawnerTemplates");
        for (const auto& [key, value] : record.spawners)
            spawners.children.push_back(flagNode("rabbids_save::SpawnerTemplate", key, "dontRespawn", value));
        // 0x101CA380: rabbids_save::ActivatorEvent is {aiRef, done}; the
        // list lives at rabbids_save::World+0x48 (0x101CAD00).
        Node& activators = array(n, "activatorEvents");
        for (const auto& [key, done] : record.activators)
            activators.children.push_back(flagNode("rabbids_save::ActivatorEvent", key, "done", done));
        Node& ladders = array(n, "ladders");
        for (const auto& [key, value] : record.ladders)
            ladders.children.push_back(flagNode("rabbids_save::Ladder", key, "unfold", value));
        Node& pickups = array(n, "pickableObjects");
        for (const auto& [key, value] : record.pickups)
            pickups.children.push_back(flagNode("rabbids_save::PickableObject", key, "taken", value));
        // rabbids_save::LootInventory (0x101CA8B0: aiRef +0, inventory +4) and
        // rabbids_save::DialogByMission (0x101CA4E0: aiRef +0, index +4, a u32)
        Node& loots = array(n, "lootInventories");
        for (const auto& [key, items] : record.loots) {
            Node r = makeNode("rabbids_save::LootInventory", 0x20, 4);
            setU32(objectField(r, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
            Node& list = array(objectField(r, "inventory", "rabbids_save::InventoryContent"), "items");
            for (const LootItem& item : items) {
                Node e = makeNode("rabbids_save::InventoryItem", 0x20, 4);
                setI32(e, "type", item.type);
                setI32(e, "count", item.count);
                list.children.push_back(std::move(e));
            }
            loots.children.push_back(std::move(r));
        }
        Node& dialogs = array(n, "dialogsByMission");
        for (const auto& [key, index] : record.dialogs) {
            Node r = makeNode("rabbids_save::DialogByMission", 0x20, 4);
            setU32(objectField(r, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
            setU32(r, "index", index);
            dialogs.children.push_back(std::move(r));
        }
        worlds.children.push_back(std::move(n));
    }
    Node& missions = array(objectField(profile_, "missionProgression", "rabbids_save::MissionProgression"), "missions");
    for (const auto& m : missions_) {
        Node n = makeNode("rabbids_save::Mission", 0x20, 4);
        setI32(objectField(n, "missionId", "data::EnumRef"), "m_value", m.id);
        setBool(n, "active", m.active);
        setBool(n, "validated", m.validated);
        Node& objectives = array(n, "objectives");
        for (const auto& o : m.objectives) {
            Node child = makeNode("rabbids_save::Objective", 0x20, 4);
            setI32(objectField(child, "objectiveId", "data::EnumRef"), "m_value", o.id);
            setBool(child, "active", o.active);
            setBool(child, "validated", o.validated);
            objectives.children.push_back(std::move(child));
        }
        missions.children.push_back(std::move(n));
    }
}

void SaveManager::treeRead() {
    const reflx::View p = viewOf(profile_);
    casual_ = p.boolField("easyMode").value_or(false);
    survivorMode_ = p.boolField("survivorMode").value_or(false);
    const reflx::View state = p.structField("player").structField("state");
    newCharacter_ = state.boolField("newCharacter").value_or(false);
    const reflx::View spawn = state.structField("character").structField("m_SpawnData");
    family_ = spawn.structField("m_Family").i32Field("m_value").value_or(0);
    kind_ = spawn.structField("m_Template").i32Field("m_value").value_or(0);
    shape_ = spawn.i32Field("m_ShapeIdx").value_or(-1);
    voice_ = spawn.i32Field("m_BankSoundIndex").value_or(-1);
    if (auto value = state.f32Field("health")) { health_ = *value; hasHealth_ = true; }
    else hasHealth_ = false;
    resumeWog_ = state.keyField("loadedWog").value_or(0);
    resumeMapId_ = state.structField("loadedMapId").i32Field("m_value").value_or(0);
    const reflx::View layout = state.structField("inventoryLayout");
    inventory_.nbSlot = layout.i32Field("nb_slot").value_or(0);
    inventory_.nbHolster = layout.i32Field("nb_holster").value_or(0);
    inventory_.hotkeys = layout.u32Field("hotkeyAssignments").value_or(0xFFFFFFFF);
    inventory_.items.clear();
    for (size_t i = 0, n = layout.arraySize("items"); i < n; i++) {
        const reflx::View it = layout.element("items", i);
        inventory_.items.push_back({it.i32Field("type").value_or(-1), it.i32Field("count").value_or(0),
                                    it.i32Field("countMax").value_or(0)});
    }
    inventory_.currentItem = state.structField("inventoryState").i32Field("currentItem").value_or(-1);
    usedCharacters_.clear();
    const reflx::View savedCharacters = p.structField("playerManager");
    for (size_t i = 0, n = savedCharacters.arraySize("characters"); i < n; i++)
        usedCharacters_.push_back(savedCharacters.byteElement("characters", i).value_or(0));
    lastZombie_ = {};
    const reflx::View zombie = p.structField("player").structField("lastZombie");
    lastZombie_.map = zombie.structField("world").i32Field("m_value").value_or(0);
    lastZombie_.position = zombie.vec3Field("position").value_or(core::Vec3{});
    lastZombie_.fake = zombie.boolField("fakePlayerZombie").value_or(false);
    lastZombie_.infected = zombie.boolField("m_IsInfected").value_or(false);
    lastZombie_.backpackLevel = zombie.i32Field("backpackLevel").value_or(0);
    lastZombie_.score = zombie.u32Field("ScoreWhenDead").value_or(0);
    if (const Node* dna = zombie.structField("CharacterDNA").rawNode()) lastZombie_.dna = *dna;
    const reflx::View zombieItems = zombie.structField("inventory");
    for (size_t i = 0, n = zombieItems.arraySize("items"); i < n; i++) {
        const reflx::View item = zombieItems.element("items", i);
        lastZombie_.inventory.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
    }
    drcLevel_ = p.structField("player").i32Field("DRC_Level").value_or(0);
    static constexpr const char* kGameManualLists[5] = {"m_controlList", "m_survivalRulesList", "m_prepperPadList",
                                                        "m_backpackList", "m_safehouseList"};
    const reflx::View gameManual = p.structField("gamemanual");
    for (size_t l = 0; l < 5; l++) {
        gameManual_[l].clear();
        for (size_t i = 0, n = gameManual.arraySize(kGameManualLists[l]); i < n; i++) {
            const reflx::View id = gameManual.element(kGameManualLists[l], i).structField("m_PageId");
            gameManual_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)});
        }
    }
    static constexpr const char* kNotebookLists[6] = {"m_letterDeeList",     "m_newspapersList",    "m_queenLettersList",
                                                      "m_prophecyNotesList", "m_survivorNotesList", "m_variousItemsList"};
    const reflx::View notebook = p.structField("notebook");
    for (size_t l = 0; l < 6; l++) {
        notebook_[l].clear();
        for (size_t i = 0, n = notebook.arraySize(kNotebookLists[l]); i < n; i++) {
            const reflx::View id = notebook.element(kNotebookLists[l], i).structField("m_PageId");
            notebook_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)});
        }
    }
    const reflx::View macromap = p.structField("player").structField("macromapState");
    auto readU32s = [&macromap](const char* name, std::vector<u32>& out) {
        out.clear();
        for (size_t i = 0, n = macromap.arraySize(name); i < n; i++) out.push_back(macromap.keyElement(name, i).value_or(0));
    };
    readU32s("visibleLevelParts", macromap_.visibleLevelParts);
    readU32s("visibleShelter", macromap_.visibleShelter);
    readU32s("visibleSewer", macromap_.visibleSewer);
    readU32s("visibleLinks", macromap_.visibleLinks);
    readU32s("visibleNames", macromap_.visibleNames);
    readU32s("visiblePins", macromap_.visiblePins);
    macromap_.zombiePlayerLevel = i32(macromap.u32Field("zombiePlayerLevel").value_or(0));
    macromap_.objectiveLevel = i32(macromap.u32Field("objectiveLevel").value_or(0));
    macromap_.missionItemsLevel = i32(macromap.u32Field("missionItemsLevel").value_or(0));
    macromap_.currentShelter = i32(macromap.u32Field("currentShelter").value_or(0));
    macromap_.currentLevel = i32(macromap.u32Field("currentLevel").value_or(0));
    shortcuts_.clear();
    const reflx::View shortcuts = p.structField("shortcuts");
    for (size_t i = 0, n = shortcuts.arraySize("unlockedShortcuts"); i < n; i++)
        shortcuts_.push_back(i32(shortcuts.keyElement("unlockedShortcuts", i).value_or(0)));
    ressources_.clear();
    const reflx::View distribution = p.structField("ressourceDistribution");
    for (size_t i = 0, n = distribution.arraySize("ressourceDistribution"); i < n; i++) {
        const reflx::View r = distribution.element("ressourceDistribution", i);
        ressources_.push_back({i32(r.u32Field("qty").value_or(0)), i32(r.u32Field("ressourceType").value_or(0)),
                               i32(r.u32Field("mapId").value_or(0)), i32(r.u32Field("areaId").value_or(0))});
    }
    scannedHubs_.clear();
    const reflx::View hubStatus = p.structField("HUBStatus");
    for (size_t i = 0, n = hubStatus.arraySize("scannedHub"); i < n; i++)
        scannedHubs_.push_back(i32(hubStatus.keyElement("scannedHub", i).value_or(0)));
    const reflx::View quest = p.structField("player").structField("questItemsState");
    auto readQuestArray = [&](const char* name, std::vector<QuestItem>& out) {
        out.clear();
        for (size_t i = 0, n = quest.arraySize(name); i < n; i++) {
            const reflx::View q = quest.element(name, i);
            out.push_back({q.i32Field("type").value_or(-1), q.i32Field("count").value_or(0)});
        }
    };
    readQuestArray("items", quest_.items);
    readQuestArray("missionItems", quest_.missionItems);
    quest_.lostItems.clear();
    for (size_t i = 0, n = quest.arraySize("lostItems"); i < n; i++) {
        const reflx::View l = quest.element("lostItems", i);
        QuestItemLost r;
        for (size_t k = 0, kn = l.arraySize("items"); k < kn; k++) {
            const reflx::View q = l.element("items", k);
            r.items.push_back({q.i32Field("type").value_or(-1), q.i32Field("count").value_or(0)});
        }
        r.world = l.structField("world").i32Field("m_value").value_or(0);
        r.position = l.vec3Field("position").value_or(core::Vec3{});
        r.id = l.u32Field("id").value_or(0);
        quest_.lostItems.push_back(std::move(r));
    }
    const reflx::View backpack = quest.structField("backPackItem");
    quest_.backpack = {backpack.i32Field("type").value_or(-1), backpack.i32Field("count").value_or(0)};
    worlds_.clear();
    worldNodes_.clear();
    for (size_t i = 0, count = p.arraySize("worlds"); i < count; i++) {
        const reflx::View world = p.element("worlds", i);
        const i32 map = world.structField("mapId").i32Field("m_value").value_or(0);
        if (!map) continue;
        if (const Node* raw = world.rawNode()) worldNodes_[map] = *raw;
        World& w = worlds_[map];
        for (size_t k = 0, n = world.arraySize("sequencerLDComplete"); k < n; k++) {
            const reflx::View v = world.element("sequencerLDComplete", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (!key) continue;
            SequencerRecord r;
            r.complete = v.boolField("complete").value_or(false);
            for (size_t d = 0, dn = v.arraySize("details"); d < dn; d++)
                r.details.push_back(v.byteElement("details", d).value_or(0));
            w.sequencers[key] = std::move(r);
        }
        for (size_t k = 0, n = world.arraySize("doors"); k < n; k++) {
            const reflx::View v = world.element("doors", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (key) w.doors[key] = {i32(v.u32Field("state").value_or(0)), v.u32Field("unlockedBlockers").value_or(0),
                                     v.i32Field("code").value_or(-1)};
        }
        for (size_t k = 0, n = world.arraySize("spawnerTemplates"); k < n; k++) {
            const reflx::View v = world.element("spawnerTemplates", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.spawners[key] = v.boolField("dontRespawn").value_or(false);
        }
        for (size_t k = 0, n = world.arraySize("activatorEvents"); k < n; k++) {
            const reflx::View v = world.element("activatorEvents", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.activators[key] = v.boolField("done").value_or(false);
        }
        for (size_t k = 0, n = world.arraySize("ladders"); k < n; k++) {
            const reflx::View v = world.element("ladders", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.ladders[key] = v.boolField("unfold").value_or(false);
        }
        for (size_t k = 0, n = world.arraySize("pickableObjects"); k < n; k++) {
            const reflx::View v = world.element("pickableObjects", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.pickups[key] = v.boolField("taken").value_or(false);
        }
        for (size_t k = 0, n = world.arraySize("lootInventories"); k < n; k++) {
            const reflx::View v = world.element("lootInventories", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (!key) continue;
            std::vector<LootItem>& items = w.loots[key];
            const reflx::View content = v.structField("inventory");
            for (size_t e = 0, en = content.arraySize("items"); e < en; e++) {
                const reflx::View item = content.element("items", e);
                items.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
            }
        }
        for (size_t k = 0, n = world.arraySize("dialogsByMission"); k < n; k++) {
            const reflx::View v = world.element("dialogsByMission", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.dialogs[key] = v.u32Field("index").value_or(0);
        }
    }
    missions_.clear();
    const reflx::View savedMissions = p.structField("missionProgression");
    for (size_t i = 0, n = savedMissions.arraySize("missions"); i < n; i++) {
        const reflx::View v = savedMissions.element("missions", i);
        MissionManager::SaveMission m;
        m.id = v.structField("missionId").i32Field("m_value").value_or(0);
        m.active = v.boolField("active").value_or(false);
        m.validated = v.boolField("validated").value_or(false);
        for (size_t k = 0, on = v.arraySize("objectives"); k < on; k++) {
            const reflx::View o = v.element("objectives", k);
            m.objectives.push_back({o.structField("objectiveId").i32Field("m_value").value_or(0),
                                    o.boolField("active").value_or(false),
                                    o.boolField("validated").value_or(false)});
        }
        if (m.id) missions_.push_back(std::move(m));
    }
}

bool SaveManager::writeProfileFiles() {
    if (!g_savegame_SaveInterface) return false;
    treeUpdate();
    const std::string suffix = std::to_string(slot_);
    const std::vector<u8> data = reflx::encodeNode(profile_);
    Node info = makeNode("rabbids_save::ProfileInfo", 0x20, 8);
    const reflx::View p = viewOf(profile_);
    const reflx::View player = p.structField("player");
    const reflx::View state = player.structField("state");
    const reflx::View stats = player.structField("stats");
    setU32(info, "version", p.u32Field("version").value_or(0));
    setBool(info, "gameover", p.boolField("gameover").value_or(false));
    setBool(info, "dead", hasHealth_ && health_ == 0.0f);
    setBool(info, "easyMode", casual_);
    setBool(info, "survivorMode", survivorMode_);
    // 0x101BF100: current play time plus the survivor stats' combined time, score and deaths.
    setF32(info, "playTime", state.f32Field("playTime").value_or(0) +
                                  stats.f32Field("combinedPlayTime").value_or(0));
    setU32(info, "score", state.u32Field("score").value_or(0));
    setU32(info, "deaths", stats.u32Field("deaths").value_or(0));
    // 0x103019D0 provides local time; 0x101BF100 retains year, month, day, hour, min, sec.
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    Node& date = objectField(info, "dateAndTime", "rabbids_save::DateAndTime");
    setI32(date, "year", local.tm_year + 1900);
    setI32(date, "month", local.tm_mon + 1);
    setI32(date, "day", local.tm_mday);
    setI32(date, "hour", local.tm_hour);
    setI32(date, "min", local.tm_min);
    setI32(date, "sec", local.tm_sec);
    // 0x101BF100: visitedLevelParts (+0x30), a bit per set entry of the macro map's record's
    // visibleLevelParts (SM+0xCCC, its count +0xCD0). The `head` (+0x2C, SM+0xB04) isn't supplied
    u32 visited = 0;
    for (size_t i = 0; i < macromap_.visibleLevelParts.size(); i++)
        if (macromap_.visibleLevelParts[i] != 0) visited |= 1u << (i & 31);
    setU32(info, "visitedLevelParts", visited);
    const std::vector<u8> summary = reflx::encodeNode(info);
    const bool a = g_savegame_SaveInterface->zd_Write(("ZombiU_data_" + suffix).c_str(), data.data(), u32(data.size()), 2);
    const bool b = g_savegame_SaveInterface->zd_Write(("ZombiU_info_" + suffix).c_str(), summary.data(), u32(summary.size()), 2);
    return a && b;
}

void SaveManager::update() {
    // 0x101BBC70 / 0x101C0280: idle state 9 takes the first pending counter; its operation runs
    // on the next update. The host file job is synchronous; the game still sees the busy state.
    if (state_ == 9) {
        for (size_t i = 0; i < requests_.size(); i++)
            if (requests_[i]) {
                static constexpr i32 states[] = {0x11, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10};
                state_ = states[i];
                break;
            }
        return;
    }
    const i32 active = state_;
    size_t index = 0;
    static constexpr i32 states[] = {0x11, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10};
    while (index < requests_.size() && states[index] != active) index++;
    if (index < requests_.size() && requests_[index]) --requests_[index];
    if (active == 0xD) {
        if (!writeProfileFiles()) LOG_WARN("save: profile files not written");
    } else if (active == 0xC && g_savegame_SaveInterface) {
        // 0x101BEAE0's jobs erase the slot's two files ([I] the host's erase, docs/deviations.md T129)
        const std::string suffix = std::to_string(slot_);
        g_savegame_SaveInterface->zd_Erase(("ZombiU_data_" + suffix).c_str());
        g_savegame_SaveInterface->zd_Erase(("ZombiU_info_" + suffix).c_str());
    } else if (active == 0xE) {
        // The profile's read (state 0xE, 0x101BF010), synchronous on the host
        if (!continueLoad(slot_)) LOG_WARN("save: slot %u's profile not read", slot_);
    } else if (active == 0xA && g_savegame_SaveInterface) {
        const std::vector<u8> data = reflx::encodeNode(global_);
        g_savegame_SaveInterface->zd_Write("ZombiU_global", data.data(), u32(data.size()), 8);
    }
    state_ = 9;
}

}  // namespace rabbids
