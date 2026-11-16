#include "Rabbids/Zombies/Spawning/zombi_tunning.h"

namespace rabbids {

ZombiTunning ZombiTunning::read(const reflx::View& v) {
    // registration 0x1023EBD0's fields (the class defaults' values when the instance hasn't any)
    ZombiTunning t;
    t.speedCategory = v.i32Field("m_SpeedCategory").value_or(0);
    t.radarJammer = v.i32Field("m_RadarJammer_Enabled").value_or(0) != 0;
    t.jammerType = v.i32Field("m_JammerType").value_or(3);
    t.jamRadius = v.f32Field("m_JamRadius").value_or(0.0f);
    for (size_t i = 0, n = v.arraySize("m_JammerTeleportPoints"); i < n; i++)
        if (auto k = v.keyElement("m_JammerTeleportPoints", i)) t.jammerTeleportPoints.push_back(*k);
    t.jammerNeedBooh = v.boolField("m_Jammer_NeedBooh").value_or(false);
    t.sleeperWakeDistance = v.f32Field("m_sleeper_distance_reveil").value_or(0.0f);
    t.roamingRadius = v.f32Field("m_RoamingRadius").value_or(0.0f);
    t.stance = v.i32Field("Stance").value_or(0);
    t.animation = v.i32Field("Animation").value_or(-1);
    t.ragdoll = v.boolField("m_Ragdoll").value_or(false);
    t.scriptedPhase = v.i32Field("m_ScriptedPhase").value_or(0);

    for (size_t i = 0, n = v.arraySize("m_SciptedPhasesList"); i < n; i++) {
        const reflx::View phase = v.element("m_SciptedPhasesList", i);
        ScriptedPhase p;
        p.destination = phase.keyField("m_Move_DestObj").value_or(0);
        p.stance = phase.i32Field("m_stance").value_or(-1);
        p.animation = phase.i32Field("m_Wait_Anim").value_or(-1);
        p.checkAtDestination = phase.boolField("m_Trigger_CheckAtDestination").value_or(false);
        p.trigger = ai::Trigger(phase.structField("m_Trigger_ToCheck"));
        p.cutAnimOnHit = phase.boolField("m_Phase_CutAnimOnHit").value_or(false);
        p.ragdoll = phase.boolField("m_Ragdoll").value_or(false);
        t.scriptedPhases.push_back(std::move(p));
    }

    t.scriptedPhaseMode = v.i32Field("m_ScriptedPhaseMode").value_or(0);
    t.omniscient = v.i32Field("Omniscient").value_or(0);
    t.perceptionCapacity = v.u32Field("m_PerceptionCapacity").value_or(0);
    t.stimulusVision = v.boolField("m_Stimulus_vision").value_or(true);
    t.stimulusAudition = v.boolField("m_Stimulus_Audition").value_or(true);
    t.stimulusSmell = v.boolField("m_Stimulus_Smell").value_or(true);
    t.stimulusFlashLight = v.boolField("m_Stimulus_FlashLight").value_or(true);
    t.stimulusLastKnown = v.boolField("m_Stimulus_LastKnownPosition").value_or(true);
    t.spitter = v.i32Field("m_Spitter").value_or(0) != 0;
    t.explosif = v.i32Field("m_Explosif").value_or(0) != 0;
    t.tank = v.i32Field("m_Tank").value_or(0) != 0;
    t.weakPoint = v.i32Field("m_WeakPoint").value_or(0);
    t.armored = v.i32Field("m_Armored").value_or(0) != 0;
    t.armoredWithHelmet = v.boolField("m_Armored_WithHelmet").value_or(true);
    t.evolved = v.i32Field("m_Evolved").value_or(0) != 0;
    t.superZombie = v.i32Field("m_SuperZombie").value_or(0) != 0;
    t.stuckZombie = v.i32Field("m_StuckZombie").value_or(0) != 0;
    t.stuckType = v.i32Field("m_StuckZombie_Type").value_or(0);
    t.screamer = v.i32Field("m_Screamer").value_or(0) != 0;

    for (size_t i = 0, n = v.arraySize("m_ScreamerListToSpawn"); i < n; i++)
        if (auto k = v.keyElement("m_ScreamerListToSpawn", i)) t.screamerList.push_back(*k);
    t.screamerMax = v.u32Field("m_Screamer_MaxNbZombie").value_or(6);
    t.doctor = v.boolField("m_bIsDoctor").value_or(false);
    t.constraint = v.keyField("m_Constraint").value_or(0);
    t.constraintLength = v.f32Field("m_ConstraintLength").value_or(1.0f);
    t.ignoreSecto = v.boolField("m_IgnoreSecto").value_or(false);
    t.keepCadaver = v.boolField("m_KeepCadaver").value_or(false);
    t.door = v.keyField("m_Door").value_or(0);
    t.zombiActor = v.keyField("m_ZombiActor").value_or(0);
    t.zombieType = v.i32Field("m_ZombieType").value_or(0);
    t.outfit = v.structField("m_Template").i32Field("m_value").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_FamilySet"); i < n; i++)
        if (auto f = v.keyElement("m_FamilySet", i)) t.familySet.push_back(i32(*f));
    t.specialType = v.i32Field("m_ZombieSpecialType").value_or(4);
    t.itemPolicy = v.i32Field("m_ItemPolicy").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_Items"); i < n; i++) {
        const reflx::View e = v.element("m_Items", i);
        t.items.push_back({e.i32Field("m_Type").value_or(0), e.i32Field("m_Quantity").value_or(0)});
    }

    t.virucidePolicy = v.i32Field("m_VirucidePolicy").value_or(0);
    t.removeFromMusicSystem = v.boolField("m_removeFromMusicSystem").value_or(false);
    t.offset = v.vec3Field("m_Offset").value_or(core::Vec3{});
    return t;
}

}  // namespace rabbids
