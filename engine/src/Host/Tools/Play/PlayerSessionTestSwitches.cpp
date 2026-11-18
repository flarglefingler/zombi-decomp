#include "Tools/Play/PlayerSession.h"
#include "Tools/Play/PlayerSessionFiles.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <unordered_map>
#include "Camera/View.h"
#include "CollisionObject/COB.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Perf.h"
#include "MotionLibrary/RigidBody.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/PhysicsWorld.h"
#include "AiNative/Instance.h"
#include "Dynamics/DynamicsModifier.h"
#include "FIRe/Manager.h"
#include "Input/Input.h"
#include "FIRe/FIRePlayer.h"
#include "Math/matrix.h"
#include "NavigationModifier/NavModifier.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectNatives.h"
#include "Objects/Object.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SoundNatives.h"
#include "Sound/SoundWorld.h"
#include "Time/Time.h"
#include "World/WorldNatives.h"
#include "Strings/StringSystem.h"
#include "World/WorldGroup.h"
#include "World/World.h"
#include "Zones/ZoneModifier.h"
#include "Zones/Zone.h"
#include "Rabbids/Reflection/Reflection.h"
#include <chrono>
#include <thread>

// The session's test switches: the hooks the headless tool calls to place, apply or set something before or during a run
// (docs/deviations.md 7), and the event player.

namespace Host::Tools {

int PlayerSession::spawnerPlace(const LyN::BigFile::Library& library, const std::string& name, Gear::Vec3 pos,
                                f32 yawDeg) {
    int moved = 0;
    const f32 yaw = yawDeg * 0.017453292f;
    const Gear::Vec3 sight{std::cos(yaw), std::sin(yaw), 0.0f}, banking{0.0f, 0.0f, 1.0f};

    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        z.spawner->posSet(&pos);
        z.spawner->sightBankingSet(&sight, &banking);

        // and its initial transform (+0x90), as if the level had placed it there: the session's
        // first world reinit puts every object back at it (0x632250 -> 0x62F470)
        LyN::Objects::GameObject::from(z.spawner)->initMatrix = LyN::Objects::GameObject::from(z.spawner)->matrix;
        moved++;
    }

    return moved;
}

int PlayerSession::spawnerApply(const LyN::BigFile::Library& library, const std::string& name) {
    int applied = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner) continue;
        LyN::Objects::GameObject* o = LyN::Objects::GameObject::from(z.spawner);
        if (library.nameOf(o->key()).find(name) == std::string::npos) continue;

        // Startup fixture, like spawnerPlace's initial matrix: a level-authored active
        // spawner must remain active through 0x632250's file-control restoration.
        o->control |= 4u | LyN::Objects::kControlRenderInit;
        o->controlApplySet(true);
        o->controlRenderSet(true);
        applied++;
    }

    return applied;
}

bool PlayerSession::customBitsSet(const LyN::BigFile::Library& library, const std::string& name, u32 set, u32 clear) {
    const u32 key = library.keyByName(name + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    if (!o) return false;
    o->customBits = (o->customBits | set) & ~clear;

    return true;
}

bool PlayerSession::mdfActive(const LyN::BigFile::Library& library, const std::string& object, i32 type, i32 rank,
                              bool on) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    LyN::Objects::Modifier* m = o && rank >= 0 ? o->modifier(u32(type), size_t(rank)) : nullptr;

    if (!m) return false;
    LyN::Objects::MDF_ControlApplySet(m->handle(), on ? 1 : 0);  // 0x752A30, including vt+0x9C
    return true;
}

std::string PlayerSession::zonePairs(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    std::string text;

    for (size_t rank = 0; o; rank++) {
        auto* zone = dynamic_cast<LyN::Zones::Modifier*>(o->modifier(LyN::Zones::kComponent, rank));
        if (!zone) break;
        OBJ* found[32];
        const size_t n = LyN::Zones::World::overlapObjects(*zone, found, 32);
        char line[480];
        Gear::Vec3 at{};

        if (zone->entity() && zone->entity()->inWorld()) at = zone->entity()->body(0).position();
        const LyN::Zones::Zone& z = zone->zone();
        const Gear::Mat4& m = o->matrix;
        std::snprintf(
            line, sizeof line,
            "%s[%zu] key %08X active %d layer %u shape %u center %.4f,%.4f,%.4f radius %.4f min %.4f,%.4f,%.4f max "
            "%.4f,%.4f,%.4f axes %.4f,%.4f,%.4f %.4f,%.4f,%.4f %.4f,%.4f,%.4f at %.4f,%.4f,%.4f",
            object.c_str(), rank, o->key(), zone->active() ? 1 : 0, z.layer, z.shape, z.center.x, z.center.y,
            z.center.z, z.radius, z.min.x, z.min.y, z.min.z, z.max.x, z.max.y, z.max.z, m.at(0, 0), m.at(1, 0),
            m.at(2, 0), m.at(0, 1), m.at(1, 1), m.at(2, 1), m.at(0, 2), m.at(1, 2), m.at(2, 2), m.at(0, 3), m.at(1, 3),
            m.at(2, 3));
        text += line;
        std::snprintf(line, sizeof line, " body %.4f,%.4f,%.4f pairs %zu:", at.x, at.y, at.z, n);
        text += line;
        for (size_t i = 0; i < n; i++) {
            std::snprintf(line, sizeof line, " %08X", static_cast<LyN::Objects::GameObject*>(found[i])->key());
            text += line;
        }

        text += "\n";
    }

    return text;
}

bool PlayerSession::lightMultiplierSet(const LyN::BigFile::Library& library, const std::string& object,
                                       f32 multiplier) {
    const bool hex = object.rfind("0x", 0) == 0;
    const u32 key = hex ? u32(std::strtoul(object.c_str(), nullptr, 16)) : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    LyN::Objects::Modifier* m = o ? o->modifier(9, 0) : nullptr;  // the light's component class, rank 0

    if (!m) return false;
    m->setf(1, multiplier);
    return true;
}

bool PlayerSession::objectApply(const LyN::BigFile::Library& library, const std::string& object, bool on,
                                bool initial) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    if (!found) return false;

    // --play-obj-apply is a startup fixture. Timed --obj-apply remains a runtime call.
    if (initial) found->control = on ? found->control | 4u : found->control & ~4u;
    LyN::Objects::OBJ_ControlApplySet(found, on);
    return true;
}

i32 PlayerSession::scriptMethodCall(const LyN::BigFile::Library& library, const std::string& object,
                                    const std::string& className, i32 rank, const std::string& method, u32 argument,
                                    u32 argument1, const std::string& stockObject) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    if (!found) return -4;
    LyN::Objects::GameObject* named = nullptr;
    if (!stockObject.empty()) {
        const u32 k = stockObject.rfind("0x", 0) == 0 ? u32(std::strtoul(stockObject.c_str(), nullptr, 16))
                                                      : library.keyByName(stockObject + ".obj");
        named = k ? objects_.levelObject(k, false) : nullptr;
        if (!named) return -4;
    }

    return tools_->scriptMethodCall(found, className.c_str(), rank, method.c_str(), argument, argument1, named);
}

i32 PlayerSession::sequencerTriggersRun(const LyN::BigFile::Library& library, const std::string& object, i32 sequence,
                                        bool execution) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    return found ? tools_->sequencerTriggersRun(found, sequence, execution) : -2;
}

int PlayerSession::spawnerEvolved(const LyN::BigFile::Library& library, const std::string& name) {
    int changed = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        if (tools_->zombieSpawnerEvolvedSet(z.spawner)) changed++;
    }

    return changed;
}

int PlayerSession::spawnerRoamingRadius(const LyN::BigFile::Library& library, const std::string& name, f32 radius) {
    int changed = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        if (tools_->zombieSpawnerRoamingRadiusSet(z.spawner, radius)) changed++;
    }

    return changed;
}

int PlayerSession::spawnerItem(const LyN::BigFile::Library& library, const std::string& name, i32 type, i32 count) {
    int changed = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        if (tools_->zombieSpawnerItemAdd(z.spawner, type, count)) changed++;
    }

    return changed;
}

bool PlayerSession::weaponGive(const LyN::BigFile::Library& library, const std::string& spec) {
    const size_t comma = spec.find(',');
    const std::string name = spec.substr(0, comma);
    int clip = -1, reserve = 0;

    if (comma != std::string::npos) std::sscanf(spec.c_str() + comma + 1, "%d,%d", &clip, &reserve);
    const u32 key = library.keyByName(name + ".obj");
    return key && tools_->playerWeaponGive(key, clip, reserve);
}

bool PlayerSession::inventoryProfile(const LyN::BigFile::Library& library, const std::string& name) {
    // A direct-start test override, applied to the universe's SaveManager before restore.
    (void)library;
    if (name != "rebirth" && name != "new") return false;
    return tools_->profileSelect(name == "rebirth");
}

void PlayerSession::openingDone() {
    constexpr i32 kSafeHouseMap = 1;       // the M01/M02 Safe House states' map id
    constexpr u32 kCineRebirthSequence = 16;
    const LyN::BigFile::Library& library = objects_.library();

    tools_->testSequenceDone(kSafeHouseMap, requireKey(library, "LD_MissionObj_SEQ_M01.obj"), kCineRebirthSequence);
    tools_->testActivatorDone(kSafeHouseMap, requireKey(library, "CineEVT_RTC_SafeHouse_M01_BOB.obj"));
    if (generatorDone_) tools_->testActivatorDone(kSafeHouseMap, requireKey(library, "CineEVT_M01_GenOn.obj"));
    for (const auto& [map, name, sequence] : sequencersDone_)
        tools_->testSequenceDone(map, requireKey(library, name.c_str()), sequence);
}

bool PlayerSession::eventPlay(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    if (!o) return false;
    auto* event = dynamic_cast<LyN::Events::EventModifier*>(o->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) return false;
    o->controlApplySet(true);
    event->playAll();

    return true;
}

bool PlayerSession::eventActivate(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    if (!o || !o->modifier(LyN::Objects::kComponentEvents, 0)) return false;
    o->controlApplySet(true);

    return true;
}

}  // namespace Host::Tools
