#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/save_manager/save_record_nodes.h"

#include <algorithm>
#include <cstring>
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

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
        const auto modes = g_lynutils_DisplayInterface->zd_DisplayModesGet();
        if (!modes.empty()) {
            optionIntSet("resolutionW", i32(modes.front().first));
            optionIntSet("resolutionH", i32(modes.front().second));
        }
    }

    optionIntSet("soundOutput", 0);
    optionIntSet("volume", 100);
    optionBoolSet("fullscreen", true);
    optionBoolSet("PS4PrepperOnController", true);
    const bool sameLanguage = !g_TeXTs_DialogSDK_Interface || g_TeXTs_DialogSDK_Interface->zd_AudioLanguageGet() ==
                                                                  g_TeXTs_DialogSDK_Interface->zd_TextLanguageGet();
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
        g_lynutils_DisplayInterface->zd_PresentationSet(u32(running_.width), u32(running_.height), running_.fullscreen,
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
        g_TeXTs_DialogSDK_Interface->zd_LanguagesSet(optionInt("languageAudio", 0), optionInt("languageText", 0));
    soundOutputApply();

    // 0x101A0D00: game-flow update sends volume / 100 to the output voice.
    if (g_slib_ai) g_slib_ai->zd_OutputVolumeSet(std::clamp(optionInt("volume", 100), 0, 100) * 0.01f);
    if (g_lynutils_DisplayInterface) {
        const f32 min = g_lynutils_DisplayInterface->zd_GammaMinGet();
        const f32 max = g_lynutils_DisplayInterface->zd_GammaMaxGet();
        g_lynutils_DisplayInterface->zd_GammaSet(min +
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
    if (output >= 0 && output <= 2 && g_slib_ai) g_slib_ai->zd_OutputMuteSet(output == 2);
    if (index == soundSnapshotIndex_) return;

    const auto& ai = *g_AIFunctionTable;
    if (soundSnapshotInstance_ != -1 && ai.SND_InstanceIsPlaying(soundSnapshotInstance_)) {
        ai.SND_InstanceStop(soundSnapshotInstance_);
        soundSnapshotInstance_ = -1;
    }

    soundSnapshotIndex_ = index;
    if (index == -1) return;

    zd_OBJ* owner = g_ai_EngineInterface->zd_ObjectGet(0xC2D04172);
    if (owner) {
        if (zd_MDF* kit = ai.OBJ_MDFGet(owner, 0x16, 0)) soundSnapshotInstance_ = ai.SND_InstanceRqPlay(kit, index);
    }
}

}  // namespace rabbids
