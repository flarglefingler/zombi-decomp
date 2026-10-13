#include "rabbids/managers/outgame_manager.h"

#include "rabbids/interfaces.h"

#include <cstdio>
#include <cstdlib>

namespace rabbids {
namespace {
OutgameManager* g_instance = nullptr;  // DAT_10396B5C
constexpr i64 kEvents = 0xD;
}

OutgameManager* OutgameManager::instance() { return g_instance; }

OutgameManager::OutgameManager(const reflx::View& values) {
    // 0x102EE250, reflected values from Mng_Outgame.reflx over
    // rabbids_OutgameManager.rflxi. Empty references remain empty.
    g_instance = this;
    fonts_ = values.keyField("m_Fonts").value_or(0);
    constexpr const char* names[] = {"m_transition_1_2", "m_transition_1_3", "m_transition_1_4",
                                     "m_transition_1_5", "m_transition_2_1", "m_transition_3_1",
                                     "m_transition_4_1", "m_transition_5_1"};
    for (size_t i = 0; i < transitions_.size(); ++i)
        transitions_[i] = values.keyField(names[i]).value_or(0);
    for (size_t i = 0; i < fixedCameras_.size(); ++i)
        fixedCameras_[i] = values.keyElement("m_camfixe", i).value_or(0);
    if (std::getenv("ZD_FRONT_TRACE")) {
        for (size_t i = 0; i < fixedCameras_.size(); ++i)
            std::fprintf(stderr, "outgame fixed%zu %08X\n", i, fixedCameras_[i]);
        for (size_t i = 0; i < transitions_.size(); ++i)
            std::fprintf(stderr, "outgame transition%zu %08X\n", i, transitions_[i]);
    }
}

OutgameManager::~OutgameManager() {
    // The world tears down its scene EVE objects in object order; their
    // destructors stop their own tracks. A manager may outlive one of those
    // objects during a whole-world unload.
    currentEvent_ = nullptr;
    currentObject_ = nullptr;
    if (g_instance == this) g_instance = nullptr;
}

void OutgameManager::zd_Reset() {
    if (std::getenv("ZD_FRONT_TRACE")) std::fprintf(stderr, "outgame reset\n");
    // 0x102EEAC0: stop the current EVE, reinitialise the sound helper and
    // request the first fixed camera on the next update.
    sounds_.init(object);
    if (currentEvent_) g_AIFunctionTable->EVE_StopAll(currentEvent_);
    currentEvent_ = nullptr;
    currentObject_ = nullptr;
    transitionPending_ = false;
    fixedPending_ = true;
    fixedIndex_ = 0;
    if (zd_MDF* m = g_AIFunctionTable->WOR_MDFGetByID(0x28, 0x76))
        g_AIFunctionTable->MDF_ControlApplySet(m, 0);
}

void OutgameManager::zd_Init() {
    // 0x102EEC20: m_Fonts reference -> first visual -> its material ->
    // STR_MaterialSet. The engine reads that material's shipped FOD pages.
    if (!fonts_ || !g_ai_EngineInterface || !g_AIFunctionTable) return;
    zd_OBJ* fonts = g_ai_EngineInterface->zd_LevelObjectGet(fonts_);
    zd_MDF* visual = fonts ? g_AIFunctionTable->OBJ_MDFGet(fonts, 3, 0) : nullptr;
    if (std::getenv("ZD_FRONT_TRACE"))
        std::fprintf(stderr, "outgame fonts %08X object %p visual %p\n", fonts_, (void*)fonts, (void*)visual);
    if (zd_MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr)
        g_AIFunctionTable->STR_MaterialSet(material);
}

void OutgameManager::eventStop() {
    // 0x102EEA30
    if (currentEvent_) {
        g_AIFunctionTable->EVE_ReinitAll(currentEvent_);
        g_AIFunctionTable->EVE_StopAll(currentEvent_);
        currentEvent_ = nullptr;
    }
    if (currentObject_) {
        currentObject_->zd_ControlApplySet(false);
        currentObject_ = nullptr;
    }
    transitionPending_ = false;
}

void OutgameManager::eventStart(u32 key) {
    eventStop();
    if (!key || !g_ai_EngineInterface) return;
    // The reflected object reference points into the loaded menu cine world.
    // LevelObjectGet takes it in if that scene object has not been taken yet.
    zd_OBJ* target = g_ai_EngineInterface->zd_LevelObjectGet(key);
    if (!target) return;
    currentObject_ = target;
    currentObject_->zd_ControlApplySet(true);
    currentEvent_ = g_AIFunctionTable->OBJ_MDFGet(target, kEvents, 0);
    if (std::getenv("ZD_FRONT_TRACE"))
        std::fprintf(stderr, "outgame event %08X object %p event %p\n", key, (void*)target, (void*)currentEvent_);
    if (currentEvent_) g_AIFunctionTable->EVE_PlayAll(currentEvent_);
}

bool OutgameManager::transition(i32 which) {
    // 0x102EE8D0: transitions 0..3 move to fixed cameras 1..4;
    // transitions 4..7 return to the initial camera.
    if (which < 0 || which >= i32(transitions_.size())) return false;
    const u32 key = transitions_[size_t(which)];
    if (!key) { fixedPending_ = true; return false; }
    eventStart(key);
    fixedIndex_ = which < 4 ? which + 1 : 0;
    transitionPending_ = currentEvent_ != nullptr;
    fixedPending_ = true;
    return transitionPending_;
}

void OutgameManager::zd_Update(f32) {
    if (std::getenv("ZD_FRONT_TRACE") && fixedPending_)
        std::fprintf(stderr, "outgame fixed pending %d key %08X\n", fixedIndex_, fixedCameras_[size_t(fixedIndex_)]);
    // 0x102EEB80: while the transition's first track runs, keep it. After
    // it ends, stop/reinit and launch the destination's fixed camera EVE.
    if (transitionPending_) {
        if (currentEvent_ && g_AIFunctionTable->EVE_IsTrackRunning(currentEvent_, 0)) return;
        eventStop();
    }
    if (fixedPending_) {
        fixedPending_ = false;
        eventStart(fixedCameras_[size_t(fixedIndex_)]);
    }
}

void OutgameManager::sound(i32 item) {
    sounds_.playItem(item, false, nullptr, 0, false, i64(0xFFFFFFFFu));
}

}  // namespace rabbids
