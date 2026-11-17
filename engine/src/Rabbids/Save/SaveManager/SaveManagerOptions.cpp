#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/APPGameManual.h"
#include "Rabbids/UserInterface/GamePad/APPNotebook.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Gear/Logging/Trace.h"

// SaveManagerOptions (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   save_manager_options.cpp       (no class of its own)
//   save_manager_world.cpp         (no class of its own)

namespace Rabbids {

using namespace save_detail;

void SaveManager::globalDefaults() {
    // 0x101BCE20 -> 0x1018E490(-1) / 0x1018E740: reset all six categories.
    for (const char* name : {"isInvertedYaxis", "isLeftHanded", "noVibration", "noAimingAssist", "invertMouse",
                             "noCrosshair", "antialiasing", "VSync", "HasEnteredMenuOnce"})
        optionBoolSet(name, false);
    optionIntSet("PCControllerIconsHelp", 0);
    optionIntSet("padSensitivity", 50);
    optionIntSet("mouseSensitivity", 50);
    optionIntSet("FOV", 60);
    optionIntSet("brightness", 60);
    optionIntSet("resolutionW", 1280);
    optionIntSet("resolutionH", 720);
    if (g_lynutils_DisplayInterface) {
        const auto modes = g_lynutils_DisplayInterface->displayModesGet();
        if (!modes.empty()) {
            optionIntSet("resolutionW", i32(modes.front().first));
            optionIntSet("resolutionH", i32(modes.front().second));
        }
    }

    optionIntSet("soundOutput", 0);
    optionIntSet("volume", 100);
    optionBoolSet("fullscreen", true);
    optionBoolSet("PS4PrepperOnController", true);
    const bool sameLanguage = !g_TeXTs_DialogSDK_Interface || g_TeXTs_DialogSDK_Interface->audioLanguageGet() ==
                                                                  g_TeXTs_DialogSDK_Interface->textLanguageGet();
    optionBoolSet("noSubtitles", sameLanguage);
    optionIntSet("languageAudio", -1);
    optionIntSet("languageText", -1);
    optionsCapture();
}

void SaveManager::optionsCapture() {
    // 0x1018E740: the launch block accompanies the reflected options. Its first
    // two words are the signature 0x5F434D44 and version 2, followed by six values.
    Node& options = objectField(global_, "options", "rabbids_save::Options");
    const auto source = viewOf(options);
    const u32 words[] = {0x5F434D44,
                         2,
                         u32(optionBool("fullscreen", true)),
                         u32(optionInt("resolutionW", 1280)),
                         u32(optionInt("resolutionH", 720)),
                         source.u32Field("languageText").value_or(0),
                         source.u32Field("languageAudio").value_or(0),
                         u32(optionBool("VSync", false))};
    std::vector<u8> bytes(sizeof(words));

    for (size_t i = 0; i < std::size(words); ++i)
        for (u32 byte = 0; byte < 4; ++byte) bytes[i * 4 + byte] = u8(words[i] >> (byte * 8));
    Node& commandLine = field(options, "commandLineSave", 2, 0x10);
    bytesSet(commandLine, bytes);
    if (const PlayerManager* manager = PlayerManager::instance()) keyBindingsSet(manager->keyBindingsSave());
}

void SaveManager::globalApply() {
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
    if (g_lynutils_DisplayInterface)
        g_lynutils_DisplayInterface->presentationSet(u32(running_.width), u32(running_.height), running_.fullscreen,
                                                     running_.vsync);
}

std::vector<i32> SaveManager::optionsSnapshot() const {
    // 0x1018E1A0's fields (the live block's +0..+5, +0x38, +0x3C, +0x40, +0x4C, +0x50, +0x18, +0x1C,
    // +0xC, +0x1D, +0x24, +0x20, +0x10, +0x2C, +7, +0x28, +0x34, +0x30, +8, +0x51), by their save names
    // (0x1018E740's copy, 0x101B52D0's registration)
    std::vector<i32> v;
    for (const char* name :
         {"isInvertedYaxis", "isLeftHanded", "noVibration", "noAimingAssist", "noCrosshair", "noSubtitles"})
        v.push_back(optionBool(name, false));
    for (const char* name : {"padSensitivity", "brightness", "soundOutput"}) v.push_back(optionInt(name, 0));
    for (const char* name : {"uplayalreadyasked", "uplayaccepted"}) v.push_back(optionBool(name, false));
    v.push_back(optionInt("FOV", 0));
    for (const char* name : {"antialiasing", "invertMouse", "VSync"}) v.push_back(optionBool(name, false));
    for (const char* name : {"resolutionH", "resolutionW", "mouseSensitivity", "volume"})
        v.push_back(optionInt(name, 0));
    for (const char* name : {"PS4PrepperOnController", "fullscreen"}) v.push_back(optionBool(name, false));
    for (const char* name : {"languageAudio", "languageText", "PCControllerIconsHelp"}) v.push_back(optionInt(name, 0));
    v.push_back(optionBool("HasEnteredMenuOnce", false));

    return v;
}

u32 SaveManager::survivorHighScore() const { return viewOf(global_).u32Field("survivorHighScore").value_or(0); }

void SaveManager::progressionMaskSet(u32 mode, u32 mask) {
    if (mode < 3) {
        progressionMasks_[mode] = mask;
        static constexpr const char* names[] = {"progressionMaskChicken", "progressionMaskNormal",
                                                "progressionMaskSurvival"};
        setU32(global_, names[mode], mask);
    }
}

void SaveManager::changed() {
    optionsCapture();
    ++requests_[1];
}

bool SaveManager::optionBool(const char* name, bool fallback) const {
    return viewOf(global_).structField("options").boolField(name).value_or(fallback);
}

i32 SaveManager::optionInt(const char* name, i32 fallback) const {
    const auto options = viewOf(global_).structField("options");
    const i32 value = options.i32Field(name).value_or(fallback);

    // 0x1018E2C0: the saved default language -1 becomes English (0) in the live block.
    if (value == -1 && (std::strcmp(name, "languageAudio") == 0 || std::strcmp(name, "languageText") == 0)) return 0;
    return value;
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
    if (options.arraySize("keyBindings") < 0x84) return {};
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

    // 0x101B4D30: a fixed array of 165 u32, not a vector of 132 i32.
    // 0x10001E60 changes only the 132 active PC slots; retain the other entries.
    constexpr size_t savedSlots = 165;
    Node& a = field(options, "keyBindings", 6, 0x10);
    a.type = 6;
    a.flags = 0x10;
    a.children.clear();
    a.arrayHeader[8] = 1;
    a.elementSize = 4;
    a.elements.resize(savedSlots);
    a.value.resize(savedSlots * 4);
    for (size_t i = 0; i < savedSlots; ++i) a.elements[i] = i * 4;
    for (size_t i = 0; i < slots.size(); ++i) {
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
        if (const auto slots = keyBindings(); !slots.empty())
            pm->keyBindingsLoad(slots);
        else if (const auto defaults = pm->keyBindingsSave(); defaults.size() == 0x84)
            keyBindingsSet(defaults);
    }

    if (Universe* universe = Universe::instance()) universe->subtitlesOffSet(optionBool("noSubtitles", true));
    if (g_TeXTs_DialogSDK_Interface)
        g_TeXTs_DialogSDK_Interface->languagesSet(optionInt("languageAudio", 0), optionInt("languageText", 0));
    soundOutputApply();

    // 0x101A0D00: game-flow update sends volume / 100 to the output voice.
    if (g_slib_ai) g_slib_ai->outputVolumeSet(std::clamp(optionInt("volume", 100), 0, 100) * 0.01f);
    if (g_lynutils_DisplayInterface) {
        const f32 min = g_lynutils_DisplayInterface->gammaMinGet();
        const f32 max = g_lynutils_DisplayInterface->gammaMaxGet();
        g_lynutils_DisplayInterface->gammaSet(min +
                                              (max - min) * std::clamp(optionInt("brightness", 60), 0, 100) * 0.01f);
    }
}

void SaveManager::soundOutputApply() {
    // 0x1018E2C0 restores through 0x1018E9A0. The shipped bank contains
    // DRC (item 0) and TV (item 1) scene mixes, not test-wave playback.
    const i32 output = optionInt("soundOutput", 0);
    i32 index = -1;
    if (output == 0) index = 1;
    if (output == 2) index = 0;
    if (output >= 0 && output <= 2 && g_slib_ai) g_slib_ai->outputMuteSet(output == 2);
    if (index == soundSnapshotIndex_) return;

    const auto& ai = *g_AIFunctionTable;
    if (soundSnapshotInstance_ != -1 && ai.SND_InstanceIsPlaying(soundSnapshotInstance_)) {
        ai.SND_InstanceStop(soundSnapshotInstance_);
        soundSnapshotInstance_ = -1;
    }

    soundSnapshotIndex_ = index;
    if (index == -1) return;

    OBJ* owner = g_ai_EngineInterface->objectGet(0xC2D04172);
    if (owner) {
        if (MDF* kit = ai.OBJ_MDFGet(owner, 0x16, 0)) soundSnapshotInstance_ = ai.SND_InstanceRqPlay(kit, index);
    }
}

using namespace save_detail;

namespace {
// Tools: ZD_DOOR_SAVE_TRACE prints each door record written (0x101BFB20) and read (0x101BDFA0) with the map
// it goes to or comes from (GF+0xA8), so a door that comes up in another state than the player left it can
// be traced to a record missing in a map or written under another one (docs/gpe/doors.md 11.4)
bool doorSaveTrace() { return Gear::traceOn(Gear::Channel::DoorSave); }
}  // namespace

SaveManager::World* SaveManager::currentWorld() {
    const i32 map = currentMap();
    return map ? &recordForWrite(worlds_, map) : nullptr;
}

const SaveManager::World* SaveManager::currentWorld() const {
    const i32 map = currentMap();
    return recordFind(worlds_, map);
}

void SaveManager::sequencerWrite(u32 key, const SequencerRecord& record) {
    if (World* w = currentWorld()) recordForWrite(w->sequencers, key) = record;
}

std::optional<SaveManager::SequencerRecord> SaveManager::sequencerRead(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->sequencers, key)) return *value;
    return std::nullopt;
}

void SaveManager::doorWrite(u32 key, const DoorRecord& record) {
    if (doorSaveTrace())
        Gear::trace(Gear::Channel::DoorSave, "door save write %08X map %d state %d released %#x code %d%s\n", key,
                    currentMap(), record.state, record.unlockedBlockers, record.digicodeUnlockNumber,
                    currentMap() ? "" : " (no map: not written)");
    if (World* w = currentWorld()) recordForWrite(w->doors, key) = record;
}

std::optional<SaveManager::DoorRecord> SaveManager::doorRead(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->doors, key)) {
            if (doorSaveTrace())
                Gear::trace(Gear::Channel::DoorSave, "door save read %08X map %d state %d released %#x code %d\n", key,
                            currentMap(), value->state, value->unlockedBlockers, value->digicodeUnlockNumber);
            return *value;
        }
    if (doorSaveTrace()) {
        // A miss: where else the key has a record, and whether the map is the game flow's or the resume map's fallback
        // (currentMap(): GF+0xA8 is 0 until a level change or a MapOverwriter publishes it)
        std::string elsewhere;
        for (const auto& [map, world] : worlds_)
            if (recordFind(world.doors, key)) elsewhere += " map " + std::to_string(map);
        const Universe* u = Universe::instance();
        const bool fallback = !(u && const_cast<Universe*>(u)->gameFlow().mapId());
        Gear::trace(Gear::Channel::DoorSave, "door save read %08X map %d: no record%s%s%s\n", key, currentMap(),
                    fallback ? " (the game flow's map is 0: the resume map's)" : "",
                    elsewhere.empty() ? "" : "; a record in", elsewhere.c_str());
    }

    return std::nullopt;
}

void SaveManager::spawnerWrite(u32 key, bool dontRespawn) {
    if (World* w = currentWorld()) recordForWrite(w->spawners, key) = dontRespawn;
}

void SaveManager::activatorWrite(u32 key, bool done) {
    if (World* w = currentWorld()) recordForWrite(w->activators, key) = done;
}

bool SaveManager::activatorDone(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->activators, key)) return *value;
    return false;
}

bool SaveManager::spawnerDontRespawn(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->spawners, key)) return *value;
    return false;
}

void SaveManager::ladderWrite(u32 key, bool unfold) {
    if (World* w = currentWorld()) recordForWrite(w->ladders, key) = unfold;
}

bool SaveManager::ladderUnfolded(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->ladders, key)) return *value;
    return false;
}

void SaveManager::pickupWrite(u32 key, bool taken) {
    if (World* w = currentWorld()) recordForWrite(w->pickups, key) = taken;
}

bool SaveManager::pickupTaken(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->pickups, key)) return *value;
    return false;
}

void SaveManager::lootWrite(u32 key, const std::vector<LootItem>& items) {
    if (World* w = currentWorld()) recordForWrite(w->loots, key) = items;
}

const std::vector<SaveManager::LootItem>* SaveManager::lootRead(u32 key) const {
    // 0x101BE180 looks in the current map's world only (0x101BCC80: none made)
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->loots, key)) return value;
    return nullptr;
}

void SaveManager::dialogWrite(u32 key, u32 index) {
    if (World* w = currentWorld()) recordForWrite(w->dialogs, key) = index;
}

const std::vector<SaveManager::LootItem>* SaveManager::lootReadMap(i32 map, u32 key) const {
    // 0x101C0E70: the first world of that map id (+0xD44, 0xD8 each) with a record of the key
    if (const World* world = recordFind(worlds_, map)) return recordFind(world->loots, key);
    return nullptr;
}

void SaveManager::hubWrite(u32 key, bool scanned) {
    // 0x101C0220 -> 0x101B7550: find or append in the current world's +0x98 list.
    if (World* world = currentWorld()) recordForWrite(world->hubs, key) = scanned;
}

bool SaveManager::hubScanned(u32 key) const {
    // 0x101BE770: false without a record in the current map.
    if (const World* world = currentWorld())
        if (const auto* value = recordFind(world->hubs, key)) return *value;
    return false;
}

void SaveManager::c4Write(u32 key, bool exploded) {
    if (World* w = currentWorld()) recordForWrite(w->c4Walls, key) = exploded;
}

bool SaveManager::c4Exploded(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->c4Walls, key)) return *value;
    return false;
}

void SaveManager::mountedWeaponWrite(u32 key, i32 ammunition) {
    // 0x101BFC60 -> 0x101B73F0: World+0x88, append on first use.
    if (World* world = currentWorld()) recordForWrite(world->mountedWeapons, key) = ammunition;
}

void SaveManager::mountedWeaponRead(u32 key, i32& ammunition) const {
    // 0x101BE290: a missing map or weapon record leaves the caller's start ammo intact.
    if (const World* world = currentWorld()) {
        if (const auto* value = recordFind(world->mountedWeapons, key)) ammunition = *value;
    }
}

void SaveManager::scannerWrite(u32 key, u32 state) {
    // 0x101C0160 -> 0x101B73F0(+0xB8), 0x101E07C0 supplies the compact state.
    if (World* world = currentWorld()) recordForWrite(world->scanners, key) = state;
}

std::optional<u32> SaveManager::scannerRead(u32 key) const {
    // 0x101BE5D0: absence differs from a saved state of zero.
    if (const World* world = currentWorld())
        if (const auto* value = recordFind(world->scanners, key)) return *value;
    return std::nullopt;
}

void SaveManager::hordeWrite(u32 key, u32 waves) {
    // 0x101BFB90 -> 0x101B73F0(+0xA8).
    if (World* world = currentWorld()) recordForWrite(world->hordes, key) = waves;
}

bool SaveManager::hordeRead(u32 key) const {
    // 0x101BE0D0 returns setne AL; 0x10171940 zero-extends AL. The original loses the mask.
    if (const World* world = currentWorld())
        if (const auto* value = recordFind(world->hordes, key)) return *value != 0;
    return false;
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
        if (const auto* value = recordFind(w->dialogs, key)) return *value;
    return std::nullopt;
}

}  // namespace Rabbids
