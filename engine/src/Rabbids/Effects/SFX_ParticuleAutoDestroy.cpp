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

constexpr i64 kParticleModifierClass = 10;  // the PAR modifier's component class (OBJ_MDFGet, OBJ_MdfCountGetByType)

// The PAR modifier's parameters (MDF_Geti / MDF_Seti / PAR_SubFX_Seti)
constexpr i64 kParSubSystemCountParam = 0x32;  // MDF_Geti: how many sub-systems (0x1011FDF0, 0x1011FE80)
constexpr i64 kParSubSystemParam = 0x33;       // MDF_Geti: a sub-system's handle (0x1011FE80)
constexpr i64 kParSubSystemStopParam = 0x3D;   // MDF_Seti: a sub-system stopped (0x1011FDF0)
constexpr i64 kSubFxEmittingParam = 0x3A;      // PAR_SubFX_Seti: the sub-system emits or not (0x1011FE80)

// The start's sound (0x1011FF80): m_SfxType 100 plays item 0x1E, 101 item 0x1F, any other but -1 item 0
constexpr i32 kSfxTypeFirst = 100;
constexpr i32 kSfxTypeSecond = 101;
constexpr i32 kSfxFirstItem = 0x1E;
constexpr i32 kSfxSecondItem = 0x1F;
constexpr u32 kSoundFlagsAll = 0xFFFFFFFFu;  // the sound helper's play flags: every bit (the DLL's -1)

// The projector's draws (0x1011F710, docs/gameplay/gore.md 6.1): the generator's 17-bit draw as a fraction
// (1 / 131071), the roll's span (2 pi / 131071), pi, and the near plane
constexpr f32 kRandomToFraction = 7.629453e-06f;
constexpr f32 kRandomToRoll = 4.793727e-05f;
constexpr f32 kPiRadians = 3.1415927f;
constexpr f32 kProjectorNearPlane = 0.05f;  // 0x3D4CCCCD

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
    const Tuning projectedTuning(projected, "rabbids::ProjectedTexture");
    projected_.debug = projectedTuning.readBool("m_Debug");
    projected_.texture = projected.structField("m_texture").keyField("m_key").value_or(0);
    projected_.scaleMin = projectedTuning.readFloat("m_scaleMin");
    projected_.scaleMax = projectedTuning.readFloat("m_scaleMax");
    projected_.zDepth = projectedTuning.readFloat("m_zDepth");
    projected_.offsetLocal = projectedTuning.readVec3("m_offsetLocal");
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
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    const i64 count = functions.OBJ_MdfCountGetByType(object, kParticleModifierClass);
    for (i64 i = 0; i < count; i++) systems_.push_back(functions.OBJ_MDFGet(object, kParticleModifierClass, i));
    if (m_SfxType != -1) {
        // 0x10039F00 on the helper (+0x68) before its init below: the helper has no kit yet and
        // nothing plays (known-bugs.md #62)
        i32 item = 0;
        if (m_SfxType == kSfxTypeFirst) {
            item = kSfxFirstItem;
        } else if (m_SfxType == kSfxTypeSecond) {
            item = kSfxSecondItem;
        }

        sounds_.play(startSound_, item, object, 0, false, kSoundFlagsAll, -1, -1, 0);
    }

    if (projected_.texture) projectorMake();
    if (systems_.empty() && projector_ < 0) {
        stateSet(kEnding);
    } else {
        stateSet(kWaiting);
        timer_ = std::max(m_TimeToStart, 0.0f);
    }

    sounds_.init(object);      // 0x10039B30
    startSound_ = {{-1}, -1};  // 0x10039B10: untracked
}

void SFX_ParticuleAutoDestroy::autoDestroyUpdate(f32 dt) {
    // 0x1011FB40
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (state_ == kStopped) {
        // (OBJ_IsDuplicated's answer isn't used)
        functions.OBJ_ControlApplySet(object, 0);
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

        for (size_t i = 0; i < systems_.size() && dead; i++) dead = functions.PAR_AreAllSubFXDead(systems_[i]) != 0;
        if (dead) {
            stateSet(kDecaying);
            timer_ = std::max(m_DecayTime, 0.0f);
        }
    }

    if (state_ == kDecaying) {
        // An impact's (m_DestroyAfterLife 0) decay waits, while the SFX manager (the AI manager's
        // +0x4C) has m_DecalImpact_DestroyAfterMaxDisplay set, until the manager retires it (+0x65):
        // held at its start meanwhile
        const SFXManager* sfxManager = !m_DestroyAfterLife ? SFXManager::instance() : nullptr;
        const bool hold = sfxManager && sfxManager->decalImpactDestroyAfterMaxDisplay();
        if (hold && !retired_) {
            timer_ = std::max(m_DecayTime, 0.0f);
        } else if (timer_ == 0.0f) {
            stateSet(kEnding);
        } else if (projector_ >= 0) {
            // the projector's alpha (Interface vt+0x28)
            const f32 alpha = timer_ / m_DecayTime;
            g_Interface->alphaSet(projector_, alpha);
            GoreEvent goreEvent;  // (tools)
            goreEvent.kind = GoreEvent::kProjectorAlpha;
            goreEvent.object = object;
            goreEvent.projector = projector_;
            goreEvent.alpha = alpha;
            goreLogAdd(goreEvent);
        }
    }

    if (state_ == kEnding) {
        if (projector_ >= 0) {
            g_Interface->release(projector_, 0);  // vt+0x10(handle, 0)
            projectorLog(0);
            projector_ = -1;
        }

        const bool destroyed = functions.OBJ_IsDuplicated(object) != 0;
        if (destroyed) functions.OBJ_DestroyRequest(object);
        stateSet(kDone);
        if (destroyed) {  // (tools: recorded after the state's change)
            GoreEvent goreEvent;
            goreEvent.kind = GoreEvent::kDestroy;
            goreEvent.object = object;
            goreLogAdd(goreEvent);
        }
    }
}

void SFX_ParticuleAutoDestroy::canBeDestroyedSet(bool canBeDestroyed, bool stop) {
    // 0x1011FDF0
    m_CanBeDestroyed = canBeDestroyed;
    if (!stop) return;
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    for (MDF* particleSystem : systems_) {
        const i64 subSystemCount = functions.MDF_Geti(particleSystem, kParSubSystemCountParam, 0);
        for (i64 i = 0; i < subSystemCount; i++) functions.MDF_Seti(particleSystem, kParSubSystemStopParam, i, 0);
    }
}

void SFX_ParticuleAutoDestroy::subFxActiveSet(bool on) {
    // 0x1011FE80
    if (subFxActive_ == on) return;
    subFxActive_ = on;
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    const i64 count = functions.OBJ_MdfCountGetByType(object, kParticleModifierClass);
    for (i64 systemIndex = 0; systemIndex < count; systemIndex++) {
        MDF* particleSystem = functions.OBJ_MDFGet(object, kParticleModifierClass, systemIndex);
        const i64 subSystemCount = functions.MDF_Geti(particleSystem, kParSubSystemCountParam, 0);
        for (i64 i = 0; i < subSystemCount; i++) {
            // (the DLL keeps the handle's low 32 bits and passes them sign-extended; here the handle)
            const i64 subFx = functions.MDF_Geti(particleSystem, kParSubSystemParam, i);

            // (the DLL passes the emitting parameter as the index too)
            functions.PAR_SubFX_Seti(subFx, kSubFxEmittingParam, kSubFxEmittingParam, on ? 1 : 0);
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
    const f32 size = f32(i32(g_zd_Random.step())) * (projected_.scaleMax - projected_.scaleMin) * kRandomToFraction +
                     projected_.scaleMin;
    TextureProjectorDesc desc;  // 0x1011F710 (the exe's 0x523560)

    desc.texture = projected_.texture;
    const Gear::Vec3 offsetLocal = projected_.offsetLocal;
    const f32 offsetLength = std::sqrt(offsetLocal.x * offsetLocal.x + offsetLocal.y * offsetLocal.y +
                                       offsetLocal.z * offsetLocal.z);  // |m_offsetLocal|
    const Gear::Vec3 position = object->posGet();                       // vt+0x18
    Gear::Vec3 origin;

    if (1e-07f < std::fabs(direction_.x) || 1e-07f < std::fabs(direction_.y) || 1e-07f < std::fabs(direction_.z)) {
        // A direction kept from before (+0xD4): the origin also raised by the length on z
        origin = {position.x - direction_.x * offsetLength, position.y - direction_.y * offsetLength,
                  (position.z + offsetLength) - direction_.z * offsetLength};
    } else {
        // −(the object's Z axis, vt+0x34), kept (+0xD4)
        const Gear::Vec3 zAxis = object->bankingGet();
        direction_ = {-zAxis.x, -zAxis.y, -zAxis.z};
        origin = {position.x - direction_.x * offsetLength, position.y - direction_.y * offsetLength,
                  position.z - direction_.z * offsetLength};
    }

    desc.origin = origin;
    desc.direction = {position.x - origin.x, position.y - origin.y, position.z - origin.z};
    desc.width = size;
    desc.height = size;

    // The roll: a second draw, × 2π / 131071 (4.793727e-05) − π
    desc.roll = f32(i32(g_zd_Random.step())) * kRandomToRoll - kPiRadians;
    desc.nearPlane = kProjectorNearPlane;
    desc.farPlane = offsetLocal.z * 2.0f + projected_.zDepth;
    projector_ = g_Interface->create(&desc);  // vt+0xC
    GoreEvent goreEvent;                      // (tools)
    goreEvent.kind = GoreEvent::kProjector;
    goreEvent.object = object;
    goreEvent.projector = projector_;
    goreEvent.position = desc.origin;
    goreEvent.axisZ = desc.direction;
    goreEvent.size = size;
    goreEvent.roll = desc.roll;
    goreEvent.nearPlane = desc.nearPlane;
    goreEvent.farPlane = desc.farPlane;
    goreEvent.alpha = desc.alpha;
    goreEvent.templateKey = desc.texture;
    goreLogAdd(goreEvent);
}

void SFX_ParticuleAutoDestroy::projectorLog(i32 now) const {
    GoreEvent goreEvent;
    goreEvent.kind = GoreEvent::kProjectorRelease;
    goreEvent.object = object;
    goreEvent.projector = projector_;
    goreEvent.to = now;
    goreLogAdd(goreEvent);
}

void SFX_ParticuleAutoDestroy::stateSet(State newState) {
    if (newState == state_) return;
    GoreEvent goreEvent;
    goreEvent.kind = GoreEvent::kState;
    goreEvent.object = object;
    goreEvent.from = state_;
    goreEvent.to = newState;
    goreLogAdd(goreEvent);
    state_ = newState;
}

}  // namespace Rabbids
