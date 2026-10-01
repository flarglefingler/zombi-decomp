#include "rabbids/sfx_particule_auto_destroy.h"

#include <algorithm>

#include "rabbids/gore_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {

constexpr i64 kParticles = 10;  // the PAR modifier's component class
constexpr i64 kAi = 0x45;

// BeforeDestroy_CB (0x1011F6E0): the projector released at once
void beforeDestroy(ai::Model* model) {
    if (auto* self = dynamic_cast<SFX_ParticuleAutoDestroy*>(model)) self->projectorRelease();
}

}  // namespace

SFX_ParticuleAutoDestroy::SFX_ParticuleAutoDestroy(const reflx::View& values) {
    const Tuning t(values, kClassName);
    timeToStart_ = t.f("m_TimeToStart");
    lifeTime_ = t.f("m_LifeTime");
    decayTime_ = t.f("m_DecayTime");
    sfxType_ = t.i("m_SfxType");
    const reflx::View projected = values.structField("m_ProjectedTexture");
    const Tuning p(projected, "rabbids::ProjectedTexture");
    projected_.debug = p.b("m_Debug");
    projected_.texture = projected.structField("m_texture").keyField("m_key").value_or(0);
    projected_.scaleMin = p.f("m_scaleMin");
    projected_.scaleMax = p.f("m_scaleMax");
    projected_.zDepth = p.f("m_zDepth");
    projected_.offsetLocal = p.v("m_offsetLocal");
    canBeDestroyed_ = t.i("m_CanBeDestroyed") != 0;
    destroyAfterLife_ = t.b("m_DestroyAfterLife");
}

void SFX_ParticuleAutoDestroy::zd_Init() {
    // 0x10120470
    retired_ = false;
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void SFX_ParticuleAutoDestroy::zd_Start() {
    // 0x1011FF80
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(object, kParticles);
    for (i64 i = 0; i < count; i++) systems_.push_back(ai.OBJ_MDFGet(object, kParticles, i));
    if (sfxType_ != -1) {
        // 0x10039F00 on the helper (+0x68) before its init below: the helper has no kit yet and
        // nothing plays (known-bugs.md #62)
        const i32 item = sfxType_ == 100 ? 0x1E : sfxType_ == 0x65 ? 0x1F : 0;
        sounds_.play(startSound_, item, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
    }
    // (m_ProjectedTexture's texture set: the projector, docs/gameplay/gore.md 6.1; package 2)
    if (systems_.empty() && projector_ < 0) {
        stateSet(kEnding);
    } else {
        stateSet(kWaiting);
        timer_ = std::max(timeToStart_, 0.0f);
    }
    sounds_.init(object);           // 0x10039B30
    startSound_ = {{-1}, -1};       // 0x10039B10: untracked
}

void SFX_ParticuleAutoDestroy::update(f32 dt) {
    // 0x1011FB40
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (state_ == kStopped) {
        // (OBJ_IsDuplicated's answer isn't used)
        ai.OBJ_ControlApplySet(object, 0);
        return;
    }
    timer_ = std::max(timer_ - dt, 0.0f);
    if (state_ == kWaiting && timer_ == 0.0f) {
        stateSet(kAlive);
        timer_ = std::max(lifeTime_, 0.0f);
    }
    if (state_ == kAlive && canBeDestroyed_) {
        // Its life out (or none): every listed system stopped once (with a life), then dead
        bool dead = true;
        if (!(lifeTime_ <= 0.0f)) {
            dead = false;
            if (timer_ == 0.0f) {
                canBeDestroyedSet(true, true);
                dead = true;
            }
        }
        for (size_t i = 0; i < systems_.size() && dead; i++) dead = ai.PAR_AreAllSubFXDead(systems_[i]) != 0;
        if (dead) {
            stateSet(kDecaying);
            timer_ = std::max(decayTime_, 0.0f);
        }
    }
    if (state_ == kDecaying) {
        // (An impact's decay, m_DestroyAfterLife 0, waits for the SFX manager's retirement while its
        // m_DecalImpact_DestroyAfterMaxDisplay is set: docs/gameplay/gore.md 6.2, with the manager)
        if (timer_ == 0.0f) {
            stateSet(kEnding);
        } else if (projector_ >= 0) {
            // (the projector's alpha, Interface vt+0x28(handle, timer / decay): with the projector)
        }
    }
    if (state_ == kEnding) {
        if (projector_ >= 0) {
            // (Interface vt+0x10(handle, 0), package 2)
            projector_ = -1;
        }
        const bool destroyed = ai.OBJ_IsDuplicated(object) != 0;
        if (destroyed) ai.OBJ_DestroyRequest(object);
        stateSet(kDone);
        if (destroyed) {  // (tools: recorded after the state's change)
            zd_GoreEvent e;
            e.kind = zd_GoreEvent::kDestroy;
            e.object = object;
            zd_GoreLogAdd(e);
        }
    }
}

void SFX_ParticuleAutoDestroy::canBeDestroyedSet(bool canBeDestroyed, bool stop) {
    // 0x1011FDF0
    canBeDestroyed_ = canBeDestroyed;
    if (!stop) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (zd_MDF* par : systems_) {
        const i64 n = ai.MDF_Geti(par, 0x32, 0);
        for (i64 i = 0; i < n; i++) ai.MDF_Seti(par, 0x3D, i, 0);
    }
}

void SFX_ParticuleAutoDestroy::subFxActiveSet(bool on) {
    // 0x1011FE80
    if (subFxActive_ == on) return;
    subFxActive_ = on;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(object, kParticles);
    for (i64 m = 0; m < count; m++) {
        zd_MDF* par = ai.OBJ_MDFGet(object, kParticles, m);
        const i64 n = ai.MDF_Geti(par, 0x32, 0);
        for (i64 i = 0; i < n; i++) {
            // (the DLL keeps the handle's low 32 bits and passes them sign-extended; here the handle)
            const i64 subFx = ai.MDF_Geti(par, 0x33, i);
            ai.PAR_SubFX_Seti(subFx, 0x3A, 0x3A, on ? 1 : 0);
        }
    }
}

void SFX_ParticuleAutoDestroy::projectorRelease() {
    // 0x1011FDC0 (Interface vt+0x10(handle, 1), package 2)
    if (projector_ >= 0) projector_ = -1;
}

void SFX_ParticuleAutoDestroy::stateSet(State s) {
    if (s == state_) return;
    zd_GoreEvent e;
    e.kind = zd_GoreEvent::kState;
    e.object = object;
    e.from = state_;
    e.to = s;
    zd_GoreLogAdd(e);
    state_ = s;
}

}  // namespace rabbids
