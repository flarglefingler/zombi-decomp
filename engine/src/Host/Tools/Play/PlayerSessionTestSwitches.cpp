// The session's test switches: the hooks that the headless tool (ZOMBI --headless) and the play tool call to place,
// apply or set something before or during a run, and the event player. They are test fixtures, not the game's own
// behaviour (docs/deviations.md 7).
//   spawnerPlace, spawnerApply, spawnerEvolved, spawnerRoamingRadius, spawnerItem: act on the zombie spawners whose
//     object name contains a text (--zplace, --zapply, --zevolve, --zroam, --zitem)
//   customBitsSet, mdfActive, lightMultiplierSet, objectApply: set a level object's bits, modifier or light
//   zonePairs: lists a level object's zones and the objects overlapping them
//   scriptMethodCall, sequencerTriggersRun: call a script method or a sequencer's triggers by hand
//   weaponGive, inventoryProfile, openingDone: the direct-start fixtures (the inventory, the M01 records)
//   eventPlay, eventActivate: start a placed event object's tracks
// Specified by docs/deviations.md 7 and docs/engine.md (Direct starts).
//
// Was: part of the old player_session.cpp (the test switches).

#include "Tools/Play/PlayerSession.h"
#include "Tools/Play/PlayerSessionFiles.h"

#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>

#include "AiNative/AiNativeModifier.h"
#include "Camera/View.h"
#include "CollisionObject/COB.h"
#include "Dynamics/DynamicsModifier.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/Manager.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Perf.h"
#include "Input/Input.h"
#include "Math/Matrices.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/PhysicsWorld.h"
#include "MotionLibrary/RigidBody.h"
#include "NavigationModifier/NavModifier.h"
#include "Objects/GameObject.h"
#include "Objects/Object.h"
#include "Objects/ObjectNatives.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SoundNatives.h"
#include "Sound/SoundWorld.h"
#include "Strings/StringSystem.h"
#include "Time/Time.h"
#include "World/World.h"
#include "World/WorldGroup.h"
#include "World/WorldNatives.h"
#include "Zones/Zone.h"
#include "Zones/ZoneModifier.h"

namespace Host::Tools {

namespace {

constexpr f32 kDegreesToRadians = 0.017453292f;  // pi / 180: the yaw of --zplace is given in degrees

// What a test switch's object name may start with: a hex key ("0x1234ABCD": several objects share a name)
constexpr const char* kHexKeyPrefix = "0x";
constexpr int kHexBase = 16;

constexpr const char* kObjectFileSuffix = ".obj";  // a level object's file name is its name + this

// The control bits of a spawner a test fixture turns on: the game's 0x632250 restoration keeps them
constexpr u32 kControlApplyInit = LyN::Objects::kControlApplyInit;

// The component class of a light (its rank 0 modifier) and the property --play-light sets on it
constexpr u32 kLightComponentClass = LyN::Objects::kComponentLight;
constexpr u64 kLightMultiplierProperty = 1;  // MDF_Setf 1 (0x7E8750): the light's multiplier

// What zonePairs asks and prints
constexpr size_t kMaxZonePairs = 32;   // zde::World::overlapObjects's output size
constexpr size_t kZoneLineSize = 480;  // the text buffer of one printed line

// scriptMethodCall's and sequencerTriggersRun's results for a missing object (the others come from the engine)
constexpr i32 kScriptNoObject = -4;
constexpr i32 kSequencerNoObject = -2;

// The direct-start fixture of openingDone (docs/engine.md, Direct starts)
constexpr i32 kSafeHouseMap = 1;          // the M01/M02 Safe House states' map id
constexpr u32 kCineRebirthSequence = 16;  // LD_MissionObj_SEQ_M01's sequence 16, 'cine rebirth'

// A level object's key from the text a test switch gives: a hex key or the object's name. Forced inline so that every
// switch keeps the code it had when each spelled this out (scriptMethodCall's second key is spelled out for the same
// reason: a second inlined copy there changed the compiler's layout).
[[gnu::always_inline]] inline u32 objectKeyOf(const LyN::BigFile::Library& library, const std::string& object) {
    return object.rfind(kHexKeyPrefix, 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, kHexBase))
                                               : library.keyByName(object + kObjectFileSuffix);
}

}  // namespace

int PlayerSession::spawnerPlace(const LyN::BigFile::Library& library, const std::string& name, Gear::Vec3 pos,
                                f32 yawDeg) {
    int moved = 0;
    const f32 yaw = yawDeg * kDegreesToRadians;
    const Gear::Vec3 sight{std::cos(yaw), std::sin(yaw), 0.0f};
    const Gear::Vec3 banking{0.0f, 0.0f, 1.0f};

    for (const ZombieState& zombie : zombies()) {
        // only the spawners whose object's name contains `name`
        if (!zombie.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(zombie.spawner)->key()).find(name) == std::string::npos) {
            continue;
        }


        zombie.spawner->posSet(&pos);
        zombie.spawner->sightBankingSet(&sight, &banking);

        // and its initial transform (+0x90), as if the level had placed it there: the session's
        // first world reinit puts every object back at it (0x632250 -> 0x62F470)
        LyN::Objects::GameObject* spawnerObject = LyN::Objects::GameObject::from(zombie.spawner);
        spawnerObject->initMatrix = spawnerObject->matrix;
        moved++;
    }

    return moved;
}

int PlayerSession::spawnerApply(const LyN::BigFile::Library& library, const std::string& name) {
    int applied = 0;

    for (const ZombieState& zombie : zombies()) {
        if (!zombie.spawner) continue;

        LyN::Objects::GameObject* spawnerObject = LyN::Objects::GameObject::from(zombie.spawner);
        if (library.nameOf(spawnerObject->key()).find(name) == std::string::npos) continue;

        // Startup fixture, like spawnerPlace's initial matrix: a level-authored active
        // spawner must remain active through 0x632250's file-control restoration.
        spawnerObject->control |= kControlApplyInit | LyN::Objects::kControlRenderInit;
        spawnerObject->controlApplySet(true);
        spawnerObject->controlRenderSet(true);
        applied++;
    }

    return applied;
}

bool PlayerSession::customBitsSet(const LyN::BigFile::Library& library, const std::string& name, u32 set, u32 clear) {
    const u32 key = library.keyByName(name + kObjectFileSuffix);
    LyN::Objects::GameObject* levelObject = key ? objects_.levelObject(key, false) : nullptr;
    if (!levelObject) return false;

    levelObject->customBits = (levelObject->customBits | set) & ~clear;

    return true;
}

bool PlayerSession::mdfActive(const LyN::BigFile::Library& library, const std::string& object, i32 type, i32 rank,
                              bool on) {
    const u32 key = objectKeyOf(library, object);
    LyN::Objects::GameObject* levelObject = key ? objects_.levelObject(key, false) : nullptr;
    LyN::Objects::Modifier* modifier =
        levelObject && rank >= 0 ? levelObject->modifier(u32(type), size_t(rank)) : nullptr;

    if (!modifier) return false;

    LyN::Objects::MDF_ControlApplySet(modifier->handle(), on ? 1 : 0);  // 0x752A30, including vt+0x9C

    return true;
}

std::string PlayerSession::zonePairs(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = objectKeyOf(library, object);
    LyN::Objects::GameObject* levelObject = key ? objects_.levelObject(key, false) : nullptr;
    std::string text;

    for (size_t rank = 0; levelObject; rank++) {
        auto* zoneModifier = dynamic_cast<LyN::Zones::Modifier*>(levelObject->modifier(LyN::Zones::kComponent, rank));
        if (!zoneModifier) break;

        OBJ* overlapping[kMaxZonePairs];
        const size_t overlapCount = LyN::Zones::World::overlapObjects(*zoneModifier, overlapping, kMaxZonePairs);
        char line[kZoneLineSize];
        Gear::Vec3 bodyPosition{};

        if (zoneModifier->entity() && zoneModifier->entity()->inWorld())
            bodyPosition = zoneModifier->entity()->body(0).position();

        const LyN::Zones::Zone& zone = zoneModifier->zone();
        const Gear::Mat4& matrix = levelObject->matrix;

        std::snprintf(
            line, sizeof line,
            "%s[%zu] key %08X active %d layer %u shape %u center %.4f,%.4f,%.4f radius %.4f min %.4f,%.4f,%.4f max "
            "%.4f,%.4f,%.4f axes %.4f,%.4f,%.4f %.4f,%.4f,%.4f %.4f,%.4f,%.4f at %.4f,%.4f,%.4f",
            object.c_str(), rank, levelObject->key(), zoneModifier->active() ? 1 : 0, zone.layer, zone.shape,
            zone.center.x, zone.center.y, zone.center.z, zone.radius, zone.min.x, zone.min.y, zone.min.z, zone.max.x,
            zone.max.y, zone.max.z, matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0), matrix.at(0, 1), matrix.at(1, 1),
            matrix.at(2, 1), matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2), matrix.at(0, 3), matrix.at(1, 3),
            matrix.at(2, 3));
        text += line;

        std::snprintf(line, sizeof line, " body %.4f,%.4f,%.4f pairs %zu:", bodyPosition.x, bodyPosition.y,
                      bodyPosition.z, overlapCount);
        text += line;

        for (size_t i = 0; i < overlapCount; i++) {
            std::snprintf(line, sizeof line, " %08X", static_cast<LyN::Objects::GameObject*>(overlapping[i])->key());
            text += line;
        }

        text += "\n";
    }

    return text;
}

bool PlayerSession::lightMultiplierSet(const LyN::BigFile::Library& library, const std::string& object,
                                       f32 multiplier) {
    const u32 key = objectKeyOf(library, object);
    LyN::Objects::GameObject* levelObject = key ? objects_.levelObject(key, false) : nullptr;
    LyN::Objects::Modifier* light = levelObject ? levelObject->modifier(kLightComponentClass, 0) : nullptr;

    if (!light) return false;

    light->setf(kLightMultiplierProperty, multiplier);

    return true;
}

bool PlayerSession::objectApply(const LyN::BigFile::Library& library, const std::string& object, bool on,
                                bool initial) {
    const u32 key = objectKeyOf(library, object);
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    if (!found) return false;

    // --play-obj-apply is a startup fixture. Timed --obj-apply remains a runtime call.
    if (initial) found->control = on ? found->control | kControlApplyInit : found->control & ~kControlApplyInit;
    LyN::Objects::OBJ_ControlApplySet(found, on);

    return true;
}

i32 PlayerSession::scriptMethodCall(const LyN::BigFile::Library& library, const std::string& object,
                                    const std::string& className, i32 rank, const std::string& method, u32 argument,
                                    u32 argument1, const std::string& stockObject) {
    const u32 key = objectKeyOf(library, object);
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    if (!found) return kScriptNoObject;

    LyN::Objects::GameObject* named = nullptr;
    if (!stockObject.empty()) {
        const u32 stockKey = stockObject.rfind(kHexKeyPrefix, 0) == 0
                                 ? u32(std::strtoul(stockObject.c_str(), nullptr, kHexBase))
                                 : library.keyByName(stockObject + kObjectFileSuffix);

        named = stockKey ? objects_.levelObject(stockKey, false) : nullptr;
        if (!named) return kScriptNoObject;
    }

    return tools_->scriptMethodCall(found, className.c_str(), rank, method.c_str(), argument, argument1, named);
}

i32 PlayerSession::sequencerTriggersRun(const LyN::BigFile::Library& library, const std::string& object, i32 sequence,
                                        bool execution) {
    const u32 key = objectKeyOf(library, object);
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    return found ? tools_->sequencerTriggersRun(found, sequence, execution) : kSequencerNoObject;
}

int PlayerSession::spawnerEvolved(const LyN::BigFile::Library& library, const std::string& name) {
    int changed = 0;

    for (const ZombieState& zombie : zombies()) {
        // only the spawners whose object's name contains `name`
        if (!zombie.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(zombie.spawner)->key()).find(name) == std::string::npos) {
            continue;
        }

        if (tools_->zombieSpawnerEvolvedSet(zombie.spawner)) changed++;
    }

    return changed;
}

int PlayerSession::spawnerRoamingRadius(const LyN::BigFile::Library& library, const std::string& name, f32 radius) {
    int changed = 0;

    for (const ZombieState& zombie : zombies()) {
        // only the spawners whose object's name contains `name`
        if (!zombie.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(zombie.spawner)->key()).find(name) == std::string::npos) {
            continue;
        }

        if (tools_->zombieSpawnerRoamingRadiusSet(zombie.spawner, radius)) changed++;
    }

    return changed;
}

int PlayerSession::spawnerItem(const LyN::BigFile::Library& library, const std::string& name, i32 type, i32 count) {
    int changed = 0;

    for (const ZombieState& zombie : zombies()) {
        // only the spawners whose object's name contains `name`
        if (!zombie.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(zombie.spawner)->key()).find(name) == std::string::npos) {
            continue;
        }

        if (tools_->zombieSpawnerItemAdd(zombie.spawner, type, count)) changed++;
    }

    return changed;
}

bool PlayerSession::weaponGive(const LyN::BigFile::Library& library, const std::string& spec) {
    const size_t comma = spec.find(',');
    const std::string name = spec.substr(0, comma);
    int clip = -1;
    int reserve = 0;

    if (comma != std::string::npos) std::sscanf(spec.c_str() + comma + 1, "%d,%d", &clip, &reserve);

    const u32 key = library.keyByName(name + kObjectFileSuffix);

    return key && tools_->playerWeaponGive(key, clip, reserve);
}

bool PlayerSession::inventoryProfile(const LyN::BigFile::Library& library, const std::string& name) {
    // A direct-start test override, applied to the universe's SaveManager before restore.
    (void)library;
    if (name != "rebirth" && name != "new") return false;

    return tools_->profileSelect(name == "rebirth");
}

void PlayerSession::openingDone() {
    const LyN::BigFile::Library& library = objects_.library();

    tools_->testSequenceDone(kSafeHouseMap, requireKey(library, "LD_MissionObj_SEQ_M01.obj"), kCineRebirthSequence);
    tools_->testActivatorDone(kSafeHouseMap, requireKey(library, "CineEVT_RTC_SafeHouse_M01_BOB.obj"));

    if (generatorDone_) tools_->testActivatorDone(kSafeHouseMap, requireKey(library, "CineEVT_M01_GenOn.obj"));

    for (const auto& [map, name, sequence] : sequencersDone_)
        tools_->testSequenceDone(map, requireKey(library, name.c_str()), sequence);
}

bool PlayerSession::eventPlay(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = library.keyByName(object + kObjectFileSuffix);
    LyN::Objects::GameObject* levelObject = key ? objects_.levelObject(key, false) : nullptr;
    if (!levelObject) return false;

    auto* event = dynamic_cast<LyN::Events::EventModifier*>(levelObject->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) return false;

    levelObject->controlApplySet(true);
    event->playAll();

    return true;
}

bool PlayerSession::eventActivate(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = library.keyByName(object + kObjectFileSuffix);
    LyN::Objects::GameObject* levelObject = key ? objects_.levelObject(key, false) : nullptr;
    if (!levelObject || !levelObject->modifier(LyN::Objects::kComponentEvents, 0)) return false;

    levelObject->controlApplySet(true);

    return true;
}

}  // namespace Host::Tools
