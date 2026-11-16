#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Reflection/Tuning.h"

// rabbids::PlayableActor's side of the zombies' attacks: the slots a zombie takes while it
// prepares a grab or a punch (+0xE50, +0xE54), whether it may attack (0x100DCF70), the dodge's
// window with its HUD text, and the grab's level (m_grabBiteParams). docs/gameplay/zombies.md 4.4.
namespace Rabbids {

namespace {
OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }
}  // namespace

void PlayableActor::attackedLoad(const reflx::View& actor) {
    // +0x944 m_TimeAfterGrab_Invicibility (0x100E88A0); the init (0x100E7351) starts the time since
    // the last grab (+0xE60) at it, so the player may be attacked at once
    Tuning t(actor, kClassName);
    m_TimeAfterGrab_Invicibility = t.f("m_TimeAfterGrab_Invicibility");
    sinceGrab_ = m_TimeAfterGrab_Invicibility;

    // m_grabBiteParams (+0x934)
    const size_t n = actor.arraySize("m_grabBiteParams");
    for (size_t i = 0; i < n; ++i) {
        Tuning e(actor.element("m_grabBiteParams", i), "rabbids::PlayableActor::GrabBiteParams");
        grabBiteParams_.push_back({e.f("m_timeToReturnToPreviousLevel"), e.b("m_displayBloodScreen")});
    }
}

void PlayableActor::grabLetGo() {
    // 0x100F9B20's part: +0xE4E = 1; the grabber's reference released (+0xE50); +0xE5C = min(+0xE5C
    // + 1, the count − 1) (unsigned: with no params, + 1); +0xE60 = 0
    grabber_ = nullptr;
    const u32 last = u32(grabBiteParams_.size()) - 1u;
    const u32 up = grabLevel_ + 1u;
    grabLevel_ = up < last ? up : last;
    sinceGrab_ = 0.0f;
}

void PlayableActor::grabLevelUpdate() {
    // 0x100DB340 (0x100DBDC4..0x100DBE81)
    const u32 count = u32(grabBiteParams_.size());
    if (grabLevel_ != 0 && attackable(nullptr)) {  // 0x100DCF70(0)
        const f32 t = grabLevel_ < count ? grabBiteParams_[grabLevel_].returnTime : 0.0f;
        if (t < sinceGrab_) {
            grabLevel_ = grabLevel_ - 1u;
            if (grabLevel_ >= count || !grabBiteParams_[grabLevel_].bloodScreen) hitScreenTimer_ = 0.0f;  // +0xD74
        }
    }

    if (grabLevel_ < count && grabBiteParams_[grabLevel_].bloodScreen && hitScreenTimer_ < 10.0f)
        hitScreenTimer_ = 10.0f;
}

bool PlayableActor::attackable(OBJ* zombie) const {
    // 0x100DCF70 (the immunity, 0x10273FC0, the actor's puppet's kind 0: vt+0x94(0), either person's)
    bool ok = !held_;
    OBJ* g = grabber();
    OBJ* p = puncher();

    if ((g || p) && zombie) ok = ok && (g == zombie || p == zombie);
    ok = ok && m_TimeAfterGrab_Invicibility <= sinceGrab_;
    if (const Puppet* first = puppet_ ? puppet()->puppetOfKind(0) : nullptr) ok = ok && !first->pafImmune();
    return ok;
}

OBJ* PlayableActor::grabber() const { return resolve(grabber_); }
OBJ* PlayableActor::puncher() const { return resolve(puncher_); }

void PlayableActor::grabberSet(OBJ* zombie) {
    // (0x1000B810 on +0xE50)
    grabber_ = zombie ? g_AIFunctionTable->OBJ_ObjRefGet(zombie) : nullptr;
}

void PlayableActor::puncherSet(OBJ* zombie) {
    // (0x1000B810 on +0xE54)
    puncher_ = zombie ? g_AIFunctionTable->OBJ_ObjRefGet(zombie) : nullptr;
}

void PlayableActor::avoidWindowOpen() {
    // 0x100E3130: +0xE4C = 0x100 (as a word); the HUD's "Avoid" with icon 4 for the device type 1, else
    // 5 (the controller's +0x2C54)
    avoided_ = false;
    avoidWindow_ = true;
    const i32 icon = (player_ && player_->controller && player_->controller->inputType() == 1) ? 4 : 5;
    if (Hud* hud = gameHud()) hud->activeTextSet(true, "Avoid", icon);
}

void PlayableActor::avoidWindowClose() {
    // 0x100DF170
    avoided_ = false;
    avoidWindow_ = false;
    const i32 icon = (player_ && player_->controller && player_->controller->inputType() == 1) ? 4 : 5;
    if (Hud* hud = gameHud()) hud->activeTextSet(false, "Avoid", icon);
}

bool PlayableActor::avoidTake() {
    // 0x100DF320, 0x100E2460(0)
    const bool r = avoided_;
    avoided_ = false;
    return r;
}

}  // namespace Rabbids
