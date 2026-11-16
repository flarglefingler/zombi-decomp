#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Triggers/trigger.h"

// rabbids::AI_Spawner_Template::ZombiTunning (registration 0x1023EBD0, 0x10C bytes): a spawner's
// zombie, its zombi_type (+0x34), which the spawn reads (0x1023CF20) and the zombie takes
// (rabbids::BunnyActor 0x100994A0, which copies it to its +0xD30). The offsets are the struct's.
// docs/gameplay/zombies.md 3.1.
namespace rabbids {

struct ZombiTunning {
    // 0x1023EA20: rabbids::AI_Spawner_Template::SpanwerScriptedPhases (0xA0 bytes).
    struct ScriptedPhase {
        u32 destination = 0;
        i32 stance = -1;
        i32 animation = -1;
        bool checkAtDestination = false;
        ai::Trigger trigger;
        bool cutAnimOnHit = false;
        bool ragdoll = false;
    };

    i32 speedCategory = 0;          // +0x00 m_SpeedCategory
    bool radarJammer = false;       // +0x04 m_RadarJammer_Enabled (an int)
    i32 jammerType = 3;             // +0x08 m_JammerType
    f32 jamRadius = 0;              // +0x0C m_JamRadius
    std::vector<u32> jammerTeleportPoints;  // +0x10 m_JammerTeleportPoints (objects' keys)
    bool jammerNeedBooh = false;    // +0x20 m_Jammer_NeedBooh
    f32 sleeperWakeDistance = 0;    // +0x24 m_sleeper_distance_reveil
    f32 roamingRadius = 0;          // +0x28 m_RoamingRadius
    i32 stance = 0;                 // +0x2C Stance
    i32 animation = -1;             // +0x30 Animation
    bool ragdoll = false;           // +0x34 m_Ragdoll
    i32 scriptedPhase = 0;          // +0x38 m_ScriptedPhase
    std::vector<ScriptedPhase> scriptedPhases;  // +0x3C m_SciptedPhasesList
    i32 scriptedPhaseMode = 0;      // +0x4C m_ScriptedPhaseMode (the zombie's +0xD7C: the phases loop)
    i32 omniscient = 0;             // +0x50 Omniscient
    u32 perceptionCapacity = 0;     // +0x54 m_PerceptionCapacity (overwritten by the ready callback)
    bool stimulusVision = true;     // +0x58 m_Stimulus_vision
    bool stimulusAudition = true;   // +0x59 m_Stimulus_Audition
    bool stimulusSmell = true;      // +0x5A m_Stimulus_Smell
    bool stimulusFlashLight = true; // +0x5B m_Stimulus_FlashLight
    bool stimulusLastKnown = true;  // +0x5C m_Stimulus_LastKnownPosition

    // (the special types: docs/gameplay/zombie_types.md; the flags are ints, tested != 0)
    bool spitter = false;           // +0x60 m_Spitter
    bool explosif = false;          // +0x64 m_Explosif
    bool tank = false;              // +0x68 m_Tank
    i32 weakPoint = 0;              // +0x6C m_WeakPoint
    bool armored = false;           // +0x70 m_Armored
    bool armoredWithHelmet = true;  // +0x74 m_Armored_WithHelmet
    bool evolved = false;           // +0x78 m_Evolved
    bool superZombie = false;       // +0x7C m_SuperZombie
    bool stuckZombie = false;       // +0x80 m_StuckZombie
    i32 stuckType = 0;              // +0x84 m_StuckZombie_Type
    bool screamer = false;          // +0x88 m_Screamer
    std::vector<u32> screamerList;  // +0x8C m_ScreamerListToSpawn (spawner objects' keys)
    u32 screamerMax = 6;            // +0x9C m_Screamer_MaxNbZombie
    bool doctor = false;            // +0xA0 m_bIsDoctor
    u32 constraint = 0;             // +0xA4 m_Constraint (an object's key)
    f32 constraintLength = 1;       // +0xAC m_ConstraintLength
    bool ignoreSecto = false;       // +0xB0 m_IgnoreSecto
    bool keepCadaver = false;       // +0xB1 m_KeepCadaver
    u32 door = 0;                   // +0xB4 m_Door
    u32 zombiActor = 0;             // +0xBC m_ZombiActor (an object's key)
    i32 zombieType = 0;             // +0xC4 m_ZombieType: 0 a family's, 1 a special
    i32 outfit = 0;                 // +0xC8 m_Template (its m_value: 0 any)
    std::vector<i32> familySet;     // +0xD0 m_FamilySet
    i32 specialType = 4;            // +0xE0 m_ZombieSpecialType
    i32 itemPolicy = 0;             // +0xE4 m_ItemPolicy
    struct Item {
        i32 type = 0;
        i32 quantity = 0;
    };

    std::vector<Item> items;        // +0xE8 m_Items (rabbids::...::ItemData: m_Type, m_Quantity)
    i32 virucidePolicy = 0;         // +0xF8 m_VirucidePolicy
    bool removeFromMusicSystem = false;  // +0xFC
    Gear::Vec3 offset;              // +0x100 m_Offset

    // Read from the spawner's zombi_type struct (its instance over the class defaults)
    static ZombiTunning read(const reflx::View& v);
};

}  // namespace rabbids
