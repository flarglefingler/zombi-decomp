#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {

constexpr i64 kParticles = 10;  // the PAR modifier's component class

// BeforeDestroy_CB (0x1011F6E0): the projector released at once
void beforeDestroy(ai::Model* model) {
    if (auto* self = dynamic_cast<SFX_ParticuleAutoDestroy*>(model)) self->projectorRelease();
}

}  // namespace

SFX_ParticuleAutoDestroy::SFX_ParticuleAutoDestroy(const reflx::View& values) {
    const Tuning tuning(values, kClassName);
    m_TimeToStart = tuning.readFloat("m_TimeToStart");
    m_LifeTime = tuning.readFloat("m_LifeTime");
    m_DecayTime = tuning.readFloat("m_DecayTime");
    m_SfxType = tuning.readInt("m_SfxType");
    const reflx::View projected = values.structField("m_ProjectedTexture");
    const Tuning p(projected, "rabbids::ProjectedTexture");
    projected_.debug = p.readBool("m_Debug");
    projected_.texture = projected.structField("m_texture").keyField("m_key").value_or(0);
    projected_.scaleMin = p.readFloat("m_scaleMin");
    projected_.scaleMax = p.readFloat("m_scaleMax");
    projected_.zDepth = p.readFloat("m_zDepth");
    projected_.offsetLocal = p.readVec3("m_offsetLocal");
    m_CanBeDestroyed = tuning.readInt("m_CanBeDestroyed") != 0;
    m_DestroyAfterLife = tuning.readBool("m_DestroyAfterLife");
}

void SFX_ParticuleAutoDestroy::init() {
    // 0x10120470
    retired_ = false;
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void SFX_ParticuleAutoDestroy::start() {
    // 0x1011FF80
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(object, kParticles);
    for (i64 i = 0; i < count; i++) systems_.push_back(ai.OBJ_MDFGet(object, kParticles, i));
    if (m_SfxType != -1) {
        // 0x10039F00 on the helper (+0x68) before its init below: the helper has no kit yet and
        // nothing plays (known-bugs.md #62)
        const i32 item = m_SfxType == 100 ? 0x1E : m_SfxType == 0x65 ? 0x1F : 0;
        sounds_.play(startSound_, item, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
    }

    if (projected_.texture) projectorMake();
    if (systems_.empty() && projector_ < 0) {
        stateSet(kEnding);
    } else {
        stateSet(kWaiting);
        timer_ = std::max(m_TimeToStart, 0.0f);
    }

    sounds_.init(object);           // 0x10039B30
    startSound_ = {{-1}, -1};       // 0x10039B10: untracked
}

void SFX_ParticuleAutoDestroy::autoDestroyUpdate(f32 dt) {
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
        timer_ = std::max(m_LifeTime, 0.0f);
    }

    if (state_ == kAlive && m_CanBeDestroyed) {
        // Its life out (or none): every listed system stopped once (with a life), then dead
        bool dead = true;
        if (!(m_LifeTime <= 0.0f)) {
            dead = false;
            if (timer_ == 0.0f) {
                canBeDestroyedSet(true, true);
                dead = true;
            }
        }

        for (size_t i = 0; i < systems_.size() && dead; i++) dead = ai.PAR_AreAllSubFXDead(systems_[i]) != 0;
        if (dead) {
            stateSet(kDecaying);
            timer_ = std::max(m_DecayTime, 0.0f);
        }
    }

    if (state_ == kDecaying) {
        // An impact's (m_DestroyAfterLife 0) decay waits, while the SFX manager (the AI manager's
        // +0x4C) has m_DecalImpact_DestroyAfterMaxDisplay set, until the manager retires it (+0x65):
        // held at its start meanwhile
        const SFXManager* sfx = !m_DestroyAfterLife ? SFXManager::instance() : nullptr;
        const bool hold = sfx && sfx->decalImpactDestroyAfterMaxDisplay();
        if (hold && !retired_) {
            timer_ = std::max(m_DecayTime, 0.0f);
        } else if (timer_ == 0.0f) {
            stateSet(kEnding);
        } else if (projector_ >= 0) {
            // the projector's alpha (Interface vt+0x28)
            const f32 alpha = timer_ / m_DecayTime;
            g_Interface->alphaSet(projector_, alpha);
            GoreEvent e;  // (tools)
            e.kind = GoreEvent::kProjectorAlpha;
            e.object = object;
            e.projector = projector_;
            e.alpha = alpha;
            goreLogAdd(e);
        }
    }

    if (state_ == kEnding) {
        if (projector_ >= 0) {
            g_Interface->release(projector_, 0);  // vt+0x10(handle, 0)
            projectorLog(0);
            projector_ = -1;
        }

        const bool destroyed = ai.OBJ_IsDuplicated(object) != 0;
        if (destroyed) ai.OBJ_DestroyRequest(object);
        stateSet(kDone);
        if (destroyed) {  // (tools: recorded after the state's change)
            GoreEvent e;
            e.kind = GoreEvent::kDestroy;
            e.object = object;
            goreLogAdd(e);
        }
    }
}

void SFX_ParticuleAutoDestroy::canBeDestroyedSet(bool canBeDestroyed, bool stop) {
    // 0x1011FDF0
    m_CanBeDestroyed = canBeDestroyed;
    if (!stop) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (MDF* par : systems_) {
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
        MDF* par = ai.OBJ_MDFGet(object, kParticles, m);
        const i64 n = ai.MDF_Geti(par, 0x32, 0);
        for (i64 i = 0; i < n; i++) {
            // (the DLL keeps the handle's low 32 bits and passes them sign-extended; here the handle)
            const i64 subFx = ai.MDF_Geti(par, 0x33, i);
            ai.PAR_SubFX_Seti(subFx, 0x3A, 0x3A, on ? 1 : 0);
        }
    }
}

void SFX_ParticuleAutoDestroy::projectorRelease() {
    // 0x1011FDC0
    if (projector_ < 0) return;
    g_Interface->release(projector_, 1);  // vt+0x10(handle, 1)
    projectorLog(1);
    projector_ = -1;
}

void SFX_ParticuleAutoDestroy::projectorMake() {
    // 0x1011FF80's projector (docs/gameplay/gore.md 6.1). The size: one draw of the generator
    // (DAT_1035C010) between m_scaleMin and m_scaleMax, the full width and height
    const f32 size = f32(i32(g_zd_Random.step())) * (projected_.scaleMax - projected_.scaleMin) * 7.629453e-06f +
                     projected_.scaleMin;
    TextureProjectorDesc d;  // 0x1011F710 (the exe's 0x523560)

    d.texture = projected_.texture;
    const Gear::Vec3 off = projected_.offsetLocal;
    const f32 len = std::sqrt(off.x * off.x + off.y * off.y + off.z * off.z);  // |m_offsetLocal|
    const Gear::Vec3 p = object->posGet();  // vt+0x18
    Gear::Vec3 origin;

    if (1e-07f < std::fabs(direction_.x) || 1e-07f < std::fabs(direction_.y) || 1e-07f < std::fabs(direction_.z)) {
        // A direction kept from before (+0xD4): the origin also raised by the length on z
        origin = {p.x - direction_.x * len, p.y - direction_.y * len, (p.z + len) - direction_.z * len};
    } else {
        // −(the object's Z axis, vt+0x34), kept (+0xD4)
        const Gear::Vec3 z = object->bankingGet();
        direction_ = {-z.x, -z.y, -z.z};
        origin = {p.x - direction_.x * len, p.y - direction_.y * len, p.z - direction_.z * len};
    }

    d.origin = origin;
    d.direction = {p.x - origin.x, p.y - origin.y, p.z - origin.z};
    d.width = size;
    d.height = size;

    // The roll: a second draw, × 2π / 131071 (4.793727e-05) − π
    d.roll = f32(i32(g_zd_Random.step())) * 4.793727e-05f - 3.1415927f;
    d.nearPlane = 0.05f;  // 0x3D4CCCCD
    d.farPlane = off.z * 2.0f + projected_.zDepth;
    projector_ = g_Interface->create(&d);  // vt+0xC
    GoreEvent e;  // (tools)
    e.kind = GoreEvent::kProjector;
    e.object = object;
    e.projector = projector_;
    e.position = d.origin;
    e.axisZ = d.direction;
    e.size = size;
    e.roll = d.roll;
    e.nearPlane = d.nearPlane;
    e.farPlane = d.farPlane;
    e.alpha = d.alpha;
    e.templateKey = d.texture;
    goreLogAdd(e);
}

void SFX_ParticuleAutoDestroy::projectorLog(i32 now) const {
    GoreEvent e;
    e.kind = GoreEvent::kProjectorRelease;
    e.object = object;
    e.projector = projector_;
    e.to = now;
    goreLogAdd(e);
}

void SFX_ParticuleAutoDestroy::stateSet(State s) {
    if (s == state_) return;
    GoreEvent e;
    e.kind = GoreEvent::kState;
    e.object = object;
    e.from = state_;
    e.to = s;
    goreLogAdd(e);
    state_ = s;
}

}  // namespace Rabbids
