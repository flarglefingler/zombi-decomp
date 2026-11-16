#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Library/tuning.h"

// rabbids::PlayableActor's stimuli for the zombies (docs/gameplay/zombies.md 5.8): its smell, its
// nemesis smell and its noise, following it, and the noise's radius each frame.
namespace rabbids {

void PlayableActor::stimuliLoad(const reflx::View& actor) {
    // The reflected fields (0x100E88A0's +0x8C8 .. +0x8D4)
    Tuning t(actor, kClassName);
    m_Stimuli_SmellDistance = t.f("m_Stimuli_SmellDistance");
    m_Stimuli_SmellNemesisDistance = t.f("m_Stimuli_SmellNemesisDistance");
    m_Stimuli_AudioDistanceOnRun = t.f("m_Stimuli_AudioDistanceOnRun");
    m_Stimuli_EnemyAttackFeedbackDistance = t.f("m_Stimuli_EnemyAttackFeedbackDistance");  // the anxious voice's
}

void PlayableActor::activated() {
    // vt+0xB8 (0x100E1020), when the actor becomes active (0x1025B980): its smell (type 1, radius
    // and path radius m_Stimuli_SmellDistance, priority 2), its nemesis smell (0x10000, priority 4)
    // and its noise (0x10, radii 0, priority 2; [I] the game flag bit 6 with mode 1 that skips it
    // is taken as clear), permanent and following it; then itself hooked as the world's event 7
    // "OnSectoReinit" (0x1000B220; its callback 0x100D91E0 -> 0x100E1660 clears the applied-sector count
    // +0xD9C so the next ViD_SectoUpdateApply re-applies: the host's sectorRefresh_ does that when the
    // sector table is replaced). First the Actor's (0x102553C0: its paf callback) and 0x10288AD0 (the
    // views' relayout, the player manager's)
    Actor::activated();
    InterestManager* im = InterestManager::instance();
    if (!im) return;
    const core::Vec3 p = object->posGet();
    im->emit(p, -1.0f, m_Stimuli_SmellDistance, m_Stimuli_SmellDistance, 2, true, object, 1, nullptr);
    im->emit(p, -1.0f, m_Stimuli_SmellNemesisDistance, m_Stimuli_SmellNemesisDistance, 4, true, object, 0x10000,
             nullptr);
    im->emit(p, -1.0f, 0.0f, 0.0f, 2, true, object, 0x10, nullptr);
}

void PlayableActor::noiseUpdate() {
    // 0x100DC590 (from vt+0x48, 0x100DB891): on the ground (vt+0xCC), running: m_Stimuli_AudioDistanceOnRun;
    // else the game material under the actor's audio stimulus by the speed (GMatManager
    // 0x102A8F70: the material is the ray down's, +0x2B8 by 0x10255B50, so only broken glass,
    // game material 20, makes a noise); the noise stimulus's radii eased to it and 0.3 of it
    // (0x10296360, a fifth of the way a frame)
    HumanPuppet* p = puppet();
    if (!p || !p->onGround()) return;
    if (p->gait() == 1)
        noise_ = m_Stimuli_AudioDistanceOnRun;
    else if (const GMatManager* gmat = GMatManager::instance())
        noise_ = gmat->audioStimulus(groundMaterial(), speed(), maxSpeed());
    else
        noise_ = 0.0f;
    if (InterestManager* im = InterestManager::instance()) im->radiiDrive(object, 0x10, noise_, noise_ * 0.3f, 5.0f);
}

OBJ* PlayableActor::flashLightObject() const { return flashLight_; }

OBJ* PlayableActor::torchHalo() const {
    // 0x1020B900: resolve the reference held at +0xF5C.
    return torchHalo_ ? g_AIFunctionTable->SCR_ObjRefResolve(torchHalo_) : nullptr;
}

OBJ* PlayableActor::torchFlare() const {
    // 0x1020B930: resolve the reference held at +0xF58.
    return torchFlare_ ? g_AIFunctionTable->SCR_ObjRefResolve(torchFlare_) : nullptr;
}

bool PlayableActor::flashLightHighLit() const {
    // 0x10180670: the high beam's spot (+0xE88) lit (MDF_Getf of its parameter 1 over 0), else the
    // torch on (+0x950)
    if (highLights_[0]) return 0.0f < g_AIFunctionTable->MDF_Getf(highLights_[0], 1, 0);
    return m_displayFlashLight;
}

}  // namespace rabbids
