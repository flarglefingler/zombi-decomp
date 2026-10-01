#pragma once

#include <memory>
#include <string>

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::GameManager (hash 0xE7087972, size 0x550, registration 0x1028A1F0, vtable 0x103484A0;
// Mng_Game.obj in the kit world _kit_interne): the game's manager, the AIManager's +0x44. Here
// only what the HUD needs: it owns the HUD (+0x508, rabbids/hud.h), which the interactions show
// their prompts on and the game flow updates. docs/formats/fire.md 7.
namespace rabbids {

class zd_Hud;

class GameManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GameManager";

    // [I] Its reflected fields (17,600 bytes of Mng_Game.reflx: the game's tuning) aren't read:
    // nothing here uses them.
    explicit GameManager(const reflx::View& values);
    ~GameManager() override;

    // vt+0x0C (0x10289E20): the attach: the HUD made once (0x1012C9F0(0, 4): player 0's, on FIRe's
    // player 4) and the AIManager's +0x44. [I] As the other managers', the instance's init does it
    // here (docs/deviations.md T24).
    void zd_Init() override;

    // vt+0x4C (0x102898D0 -> 0x10289910), the AIManager's update: nothing until its +0x518 is set
    // [I: what sets it isn't traced; nothing here does], which it returns on at once
    void update(f32 dt);

    // +0x508
    zd_Hud* hud() const { return hud_.get(); }

    // What the objects registered with the manager allow (its +0x518, set by 0x10289660, and the
    // list +0x520 / +0x524, 0x102896C0 / 0x102897D0, both from 0x1014DA20's class): true unless
    // the +0x518 one (with its +0xF5) or one of the list has the byte set. [I] That class isn't
    // mirrored: nothing registers, so each is true.
    // 0x10288C10: the HUD's gauges (byte +0x2D)
    bool zd_HudGaugesShown() const { return true; }
    // 0x10288BC0: the crosshairs (byte +0x2E)
    bool zd_CrosshairShown() const { return true; }
    // 0x10288D60: the move stick read for the crosshair (byte +0x28, the +0x518 one's without +0xF5)
    bool zd_StickRead() const { return true; }

    // DAT_1038D7B4 +0x44: the AIManager's game manager, null without either
    static GameManager* instance();

private:
    std::unique_ptr<zd_Hud> hud_;  // +0x508
};

// 0x100241F0: the game manager's HUD (DAT_1038D7B4 +0x44 -> +0x508), null without the managers
zd_Hud* zd_GameHud();

// What a template's prompt (its vt+0x58) does with the HUD, the shared part of 0x101799D0,
// 0x1016AB40 and 0x1017B6E0: the icon of its action (vt+0x98(0)) for the user's device type (its
// controller's +0x2C54) with press mode 0, −1 without a HUD (0x1012F200), then the text into the
// HUD's active text (0x1012E530) [I: the DLL's call has a null HUD then, here nothing]
class InteractiveTemplate;
void zd_PromptToHud(const InteractiveTemplate& t, bool show, const std::string& text);

}  // namespace rabbids
