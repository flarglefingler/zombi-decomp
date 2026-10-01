#include "rabbids/game_manager.h"
#include "rabbids/hud.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"
#include "rabbids/player_manager.h"
#include "rabbids/tuning.h"

// rabbids::PlayableActor's side of the zombies' attacks: the slots a zombie takes while it
// prepares a grab or a punch (+0xE50, +0xE54), whether it may attack (0x100DCF70), and the dodge's
// window with its HUD text. docs/gameplay/zombies.md 4.4.
namespace rabbids {

namespace {
zd_OBJ* resolve(zd_OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }
}  // namespace

void PlayableActor::attackedLoad(const reflx::View& actor) {
    // +0x944 m_TimeAfterGrab_Invicibility (0x100E88A0); the init (0x100E7351) starts the time since
    // the last grab (+0xE60) at it, so the player may be attacked at once
    Tuning t(actor, kClassName);
    grabInvincibility_ = t.f("m_TimeAfterGrab_Invicibility");
    sinceGrab_ = grabInvincibility_;
}

bool PlayableActor::attackable(zd_OBJ* zombie) const {
    // 0x100DCF70
    bool ok = !held_;
    zd_OBJ* g = grabber();
    zd_OBJ* p = puncher();
    if ((g || p) && zombie) ok = ok && (g == zombie || p == zombie);
    ok = ok && grabInvincibility_ <= sinceGrab_;
    if (const HumanPuppetFPS* first = puppet_ ? puppet()->puppetOfType(0) : nullptr) ok = ok && !first->zd_PafImmune();
    return ok;
}

zd_OBJ* PlayableActor::grabber() const { return resolve(grabber_); }
zd_OBJ* PlayableActor::puncher() const { return resolve(puncher_); }

void PlayableActor::grabberSet(zd_OBJ* zombie) {
    // (0x1000B810 on +0xE50)
    grabber_ = zombie ? g_AIFunctionTable->OBJ_ObjRefGet(zombie) : nullptr;
}

void PlayableActor::puncherSet(zd_OBJ* zombie) {
    // (0x1000B810 on +0xE54)
    puncher_ = zombie ? g_AIFunctionTable->OBJ_ObjRefGet(zombie) : nullptr;
}

void PlayableActor::avoidWindowOpen() {
    // 0x100E3130: +0xE4C = 0x100 (as a word); the HUD's "Avoid" with icon 4 for the device type 1, else
    // 5 (the controller's +0x2C54)
    avoided_ = false;
    avoidWindow_ = true;
    const i32 icon = (player_ && player_->controller && player_->controller->inputType() == 1) ? 4 : 5;
    if (zd_Hud* hud = zd_GameHud()) hud->activeTextSet(true, "Avoid", icon);
}

void PlayableActor::avoidWindowClose() {
    // 0x100DF170
    avoided_ = false;
    avoidWindow_ = false;
    const i32 icon = (player_ && player_->controller && player_->controller->inputType() == 1) ? 4 : 5;
    if (zd_Hud* hud = zd_GameHud()) hud->activeTextSet(false, "Avoid", icon);
}

bool PlayableActor::avoidTake() {
    // 0x100DF320, 0x100E2460(0)
    const bool r = avoided_;
    avoided_ = false;
    return r;
}

}  // namespace rabbids
