#pragma once

#include "abi/ai_model.h"
#include "rabbids/gpe/interactive_callback.h"
#include "rabbids/sound/sound_kit_player.h"

namespace rabbids {

// rabbids::C4_Wall, 0xD59B5579 (0x10184830): its interaction plants the charge;
// the countdown destroys the blocker and writes rabbids_save::C4Wall.
class C4_Wall final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::C4_Wall";
    static constexpr u32 kHash = 0xD59B5579;

    explicit C4_Wall(const reflx::View& values);
    static void methodsRegister();
    void zd_Init() override;                  // 0x10184350
    void zd_Update(f32 dt) override;          // 0x10184500
    bool exploded() const { return exploded_; }
    bool available() const { return available_; }
    bool promptEnabled() const { return callback_.enabled(); }
    f32 countdown() const { return countdown_; }
    zd_OBJ* chargeObject() const { return charge(); }  // 0x10184340

private:
    static void beforeDestroy(ai::Model* model);
    bool beginCheck(zd_Player* player);       // 0x101841E0
    void activate();                          // 0x10184240
    void stateApply(bool exploded);           // 0x10183C90
    void chargeLight(bool on);
    zd_OBJ* charge() const;

    InteractiveCallback callback_;            // +0x30 m_interactiveCallback
    f32 timeBeforeExplosion_ = 0;              // +0x2A0
    u32 explosionTemplate_ = 0;                // +0x2A4
    u32 chargeTemplate_ = 0;                   // +0x2AC
    f32 beepTime_ = 0;                        // +0x2B4
    f32 countdown_ = -1;                      // +0x2B8
    class ScannerPickable* scanner_ = nullptr; // +0x2BC
    class AppInventory* inventory_ = nullptr;  // +0x2C0
    bool exploded_ = false, finalBeep_ = false, available_ = false;
    zd_SoundKitPlayer sounds_;                 // +0x2C8
    StringStruct failureText_;                 // +0x30C
    zd_OBJRef* charge_ = nullptr;              // +0x320
};

}  // namespace rabbids
