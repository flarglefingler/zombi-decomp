#include "devconsole/game_commands.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "big/archive.h"
#include "obj/game_object.h"
#include "render/renderer.h"
#include "tools/player_session.h"

namespace devconsole {

namespace {

constexpr f32 kDegToRad = 0.0174532925f;

// A matrix with its feet (origin) at `feet`, its sight (Y) at the yaw, Z up: --play-start's
core::Mat4 feetMatrix(core::Vec3 feet, f32 yawDeg) {
    core::Mat4 m = core::Mat4::identity();
    const f32 c = std::cos(yawDeg * kDegToRad), s = std::sin(yawDeg * kDegToRad);
    const core::Vec3 axes[3] = {{s, -c, 0}, {c, s, 0}, {0, 0, 1}};  // right, sight, up
    for (int k = 0; k < 3; k++) {
        m.at(0, k) = axes[k].x;
        m.at(1, k) = axes[k].y;
        m.at(2, k) = axes[k].z;
    }
    m.at(0, 3) = feet.x;
    m.at(1, 3) = feet.y;
    m.at(2, 3) = feet.z;
    return m;
}

f32 yawOf(const core::Mat4& m) { return std::atan2(m.at(1, 1), m.at(0, 1)) / kDegToRad; }

std::string objectName(const big::Library& library, zd_OBJ* object) {
    std::string name = library.nameOf(obj::GameObject::from(object)->key());
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".obj") == 0) name.resize(name.size() - 4);
    return name;
}

}  // namespace

GameCommands::GameCommands(Console& console, ViewerLink& link) : console_(console), link_(link) {
    Registry& r = console_.registry();

    r.add({"getpos", "", "Where the view is, as setpos takes it: the player's feet and sight in play, the free camera flying", 0,
           [this](const Args&) {
               if (link_.playing && link_.playing() && link_.player && link_.player->spawned()) {
                   const core::Mat4& m = link_.player->puppetMatrix();
                   console_.printf(Level::Info, "setpos %.3f %.3f %.3f %.1f", m.at(0, 3), m.at(1, 3), m.at(2, 3), yawOf(m));
               } else if (link_.camera) {
                   const render::Camera& c = link_.camera();
                   console_.printf(Level::Info, "setpos %.3f %.3f %.3f %.1f %.1f", c.position.x, c.position.y, c.position.z,
                                   c.yaw / kDegToRad, c.pitch / kDegToRad);
               }
           }});
    r.add({"setpos", "<x y z> [yaw [pitch]]",
           "Moves the view: in play the player's feet there, facing the yaw (degrees from +X; its own when left out), through "
           "the viewer's teleport (the DYN stopped); flying, the free camera (the pitch too)",
           kDev | kNotKept, [this](const Args& a) {
               if (a.size() < 3) {
                   console_.print(Level::Warn, "setpos x y z [yaw [pitch]]");
                   return;
               }
               const core::Vec3 p{f32(std::atof(a[0].c_str())), f32(std::atof(a[1].c_str())), f32(std::atof(a[2].c_str()))};
               const f32 yaw = a.size() > 3 ? f32(std::atof(a[3].c_str())) : 0, pitch = a.size() > 4 ? f32(std::atof(a[4].c_str())) : 0;
               place(p, a.size() > 3 ? &yaw : nullptr, a.size() > 4 ? &pitch : nullptr);
           }});
    r.add({"give_item", "<item type> [count]",
           "Gives the player an inventory item as a script's Exec_InventoryAddItem does (docs/gameplay/inventory.md 6): "
           "the loot popup's line, the slots, a weapon taken out when nothing is equipped. Types: 1 the Browning, 6 the bat, "
           "101 handgun rounds, 202 a first-aid kit (inventory.md 2.1); the count 1 when left out",
           kDev, [this](const Args& a) {
               if (a.empty()) {
                   console_.print(Level::Warn, "give_item <item type> [count]");
                   return;
               }
               if (!needPlayer("give_item")) return;
               const int type = std::atoi(a[0].c_str()), count = a.size() > 1 ? std::atoi(a[1].c_str()) : 1;
               if (link_.player->inventoryItemGive(type, count)) console_.printf(Level::Info, "give_item: %d x %d", type, count);
               else console_.printf(Level::Warn, "give_item: %d x %d doesn't fit (or no inventory)", type, count);
           }});
    r.add({"give", "<weapon entity>[,clip,reserve]",
           "Gives the player a weapon, as --play-give does (WPN_BaseballBat_Entity, WPN_HandGunBrowningMP_Entity,12,24): its "
           "clip (full when left out) and its ammunition's reserve in the inventory (none)",
           kDev,
           [this](const Args& a) {
               if (a.empty()) {
                   console_.print(Level::Warn, "give <weapon entity>[,clip,reserve] (Tab lists them)");
                   return;
               }
               if (!needPlayer("give")) return;
               std::string spec;  // "give NAME 12 24" too
               for (size_t i = 0; i < a.size(); i++) spec += (i ? "," : "") + a[i];
               if (link_.player->weaponGive(*link_.library, spec)) console_.printf(Level::Info, "give: %s", spec.c_str());
               else console_.printf(Level::Warn, "give: %s isn't a weapon entity", spec.c_str());
           },
           [this](const std::string& prefix) {
               if (weapons_.empty() && link_.library)
                   for (const auto& archive : link_.library->archives())
                       for (const big::Entry& e : archive->entries()) {
                           const std::string l = lower(e.name);
                           if (l.rfind("wpn_", 0) == 0 && l.size() > 11 && l.compare(l.size() - 11, 11, "_entity.obj") == 0)
                               weapons_.push_back(e.name.substr(0, e.name.size() - 4));
                       }
               std::sort(weapons_.begin(), weapons_.end());
               weapons_.erase(std::unique(weapons_.begin(), weapons_.end()), weapons_.end());
               std::vector<std::string> out;
               for (const std::string& w : weapons_)
                   if (lower(w).compare(0, prefix.size(), lower(prefix)) == 0) out.push_back(w);
               return out;
           }});

    zd_ConVar noclip = bindBool("noclip",
                                &noclip_,
                                "Play mode: W/A/S/D move along the view, Space up, Left Ctrl down, Shift faster (noclip_speed), "
                                "through walls: the player is teleported there every frame (the viewer's teleport), the other "
                                "keys and the mouse still the game's");
    noclip.flags = kDev | kLiveOnly | kNotKept;
    noclip.set = [this](const std::string& v) {
        noclip_ = v == "1";
        if (noclip_ && link_.player && link_.player->spawned()) {
            const core::Mat4& m = link_.player->puppetMatrix();
            noclipFeet_ = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
        }
        if (noclip_ && console_.launch().offscreen) console_.print(Level::Warn, "noclip: the live window's");
    };
    r.add(noclip);
    r.add(bindFloat("noclip_speed", &noclipSpeed_, "noclip's speed, metres a second", 8, 0.1f, 200));
    zd_ConVar timescale = bindFloat("timescale", &timescale_,
                                    "Scales the frame time the viewer hands everything (the game, the clocks, the particles, the "
                                    "fly speed); TIME still clamps a frame at 1/6 s",
                                    1, 0.01f, 20);
    timescale.flags = kDev | kLiveOnly;
    r.add(timescale);

    r.add({"zombie_omniscient", "<name>",
           "Makes the living zombie of each spawner whose name contains the text omniscient once it has spawned, as "
           "--play-omniscient does (sends it after the player through links and doors); without a name, lists them",
           kDev | kLiveOnly, [this](const Args& a) {
               if (a.empty()) {
                   for (const std::string& n : omniscient_) console_.print(Level::Info, "  " + n);
                   console_.printf(Level::Info, "%zu names", omniscient_.size());
                   return;
               }
               if (console_.launch().offscreen) {
                   console_.print(Level::Warn, "zombie_omniscient: the live window's (offscreen: --play-omniscient)");
                   return;
               }
               omniscient_.push_back(a[0]);
               console_.printf(Level::Info, "zombie_omniscient: %s, once its zombie lives", a[0].c_str());
           }});
    r.add({"zombie_list", "[name]", "The zombie spawners (or those whose name contains the text) and their zombies", 0,
           [this](const Args& a) {
               if (!link_.player || !link_.player->sessionStarted() || !link_.library) {
                   console_.print(Level::Warn, "zombie_list: no play session yet (Enter plays)");
                   return;
               }
               size_t n = 0;
               for (const zd_ZombieState& z : link_.player->zombies()) {
                   const std::string name = objectName(*link_.library, z.spawner);
                   if (!a.empty() && lower(name).find(lower(a[0])) == std::string::npos) continue;
                   n++;
                   static const char* const status[] = {"not spawned", "alive", "dead", "gone"};
                   const char* s = z.status >= -1 && z.status <= 2 ? status[z.status + 1] : "?";
                   if (z.actor)
                       console_.printf(Level::Info, "%-40s %-11s at %.2f %.2f %.2f, health %.0f/%.0f, brain %d, behaviour 0x%X", name.c_str(),
                                       s, z.position.x, z.position.y, z.position.z, z.health, z.maxHealth, z.brainState,
                                       u32(z.behaviour));
                   else
                       console_.printf(Level::Info, "%-40s %s", name.c_str(), s);
               }
               console_.printf(Level::Info, "%zu spawners", n);
           }});
}

bool GameCommands::needPlayer(const char* command) {
    if (link_.player && link_.player->spawned() && link_.library) return true;
    console_.printf(Level::Warn, "%s: the player isn't spawned (Enter plays)", command);
    return false;
}

void GameCommands::place(core::Vec3 feet, const f32* yawDeg, const f32* pitchDeg) {
    if (link_.playing && link_.playing() && link_.player && link_.player->spawned()) {
        const f32 yaw = yawDeg ? *yawDeg : yawOf(link_.player->puppetMatrix());
        link_.player->teleport(feetMatrix(feet, yaw));
        noclipFeet_ = feet;
        return;
    }
    if (!link_.camera) return;
    render::Camera& c = link_.camera();
    c.position = feet;
    if (yawDeg) c.yaw = *yawDeg * kDegToRad;
    if (pitchDeg) c.pitch = std::clamp(*pitchDeg * kDegToRad, -1.55f, 1.55f);
}

void GameCommands::beforeFrame(f32 dt, platform::Input& in) {
    tools::PlayerSession* p = link_.player;
    if (!noclip_ || !p || !p->spawned() || !(link_.playing && link_.playing())) return;
    // noclip's keys, taken out of what the game sees
    auto take = [&in](std::initializer_list<u8> vks, char key) {
        bool down = false;
        for (u8 vk : vks) down |= in.vk[vk], in.vk[vk] = false;
        if (key) down |= in.keys[u8(key)], in.keys[u8(key)] = false;
        return down;
    };
    const f32 forward = f32(take({'W'}, 'w')) - f32(take({'S'}, 's')), right = f32(take({'D'}, 'd')) - f32(take({'A'}, 'a'));
    const f32 up = f32(take({0x20}, ' ')) - f32(take({0xA2, 0x11}, 0));
    const bool fast = take({0xA0, 0x10}, 0);
    in.shift = false;
    const core::Mat4& view = p->viewMatrix();
    const core::Vec3 look{view.at(0, 1), view.at(1, 1), view.at(2, 1)}, side{view.at(0, 0), view.at(1, 0), view.at(2, 0)};
    const core::Vec3 move = look * forward + side * right + core::Vec3{0, 0, 1} * up;
    if (core::length(move) > 0) noclipFeet_ += core::normalize(move) * (noclipSpeed_ * (fast ? 3.0f : 1.0f) * dt);
    core::Mat4 m = p->puppetMatrix();  // its sight, which the mouse still turns
    m.at(0, 3) = noclipFeet_.x;
    m.at(1, 3) = noclipFeet_.y;
    m.at(2, 3) = noclipFeet_.z;
    p->teleport(m);
}

void GameCommands::afterFrame() {
    tools::PlayerSession* p = link_.player;
    if (omniscient_.empty() || !p || !p->sessionStarted() || !link_.library) return;
    for (const zd_ZombieState& z : p->zombies()) {
        if (!z.actor || omniscientDone_.count(z.spawner)) continue;
        const std::string name = link_.library->nameOf(obj::GameObject::from(z.spawner)->key());
        for (const std::string& part : omniscient_)
            if (name.find(part) != std::string::npos && p->zombieOmniscient(z.spawner)) {
                omniscientDone_.insert(z.spawner);
                console_.printf(Level::Info, "zombie_omniscient: %s's zombie is omniscient", name.c_str());
                break;
            }
    }
}

}  // namespace devconsole
