#pragma once

#include <array>

#include "abi/ai_model.h"
#include "rabbids/reflx/reflection.h"
#include "rabbids/sound/sound_kit_player.h"

namespace rabbids {

// Mng_Outgame.obj, class hash E50318E2, registration 0x102EECA0.
// The reflected event objects drive the outgame cameras; its own sound kit
// supplies the menu input cues (0x100099F0).
class OutgameManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::OutgameManager";
    explicit OutgameManager(const reflx::View& values);
    ~OutgameManager() override;

    static OutgameManager* instance();
    void zd_Reset() override;   // 0x102EEAC0
    void zd_Init() override;    // 0x102EEC20
    void zd_Update(f32) override; // 0x102EEB80

    bool transition(i32 which); // 0x102EE8D0
    void sound(i32 item);       // 0x100099F0 -> 0x1003A180

private:
    void eventStart(u32 key);   // 0x102EE840
    void eventStop();           // 0x102EEA30

    std::array<u32, 8> transitions_{};
    std::array<u32, 5> fixedCameras_{};
    u32 fonts_ = 0;
    zd_OBJ* currentObject_ = nullptr;
    zd_MDF* currentEvent_ = nullptr;
    bool transitionPending_ = false;
    bool fixedPending_ = true;
    i32 fixedIndex_ = 0;
    zd_SoundKitPlayer sounds_;
};

}  // namespace rabbids
