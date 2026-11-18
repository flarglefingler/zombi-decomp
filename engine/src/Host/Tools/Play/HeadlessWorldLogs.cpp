// What --doors, --commodes, --loot, --loot-callbacks, --gamertag, --pickups and --ressources print of the level's objects.
// Was: the old headlessMain's doorName, doorLine, doorsCheck, commodesCheck, lootCheck, lootCallbacksCheck, gamerTagCheck,
// pickupCheck and ressCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

std::string HeadlessRun::doorName(OBJ* o) {
    LyN::BigFile::Library& lib = *library_;

    return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-");
}

void HeadlessRun::doorLine(u32 f, const DoorState& d, const char* what) {
    const f32& dt = dt_;

    const Gear::Mat4& m = LyN::Objects::GameObject::from(d.object)->matrix;
    std::printf("%6u %7.3f door %s %s state %d angle %.4f progress %.4f dir %+.0f enabled %d flags %05X locks %d on %X "
                "sight %.5f,%.5f\n",
                f, f * dt, what, doorName(d.object).c_str(), d.state, d.angle, d.progress, d.direction,
                d.enabled ? 1 : 0, d.flags, d.locks, d.lockedMask, m.at(0, 1), m.at(1, 1));
}

// --doors: each door's state, angle and progress as the last frame left them; a line whenever
// they change (a door moving: every frame), the list itself on the first frame
void HeadlessRun::doorsCheck(u32 f) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    const std::vector<DoorState> now = player.doors();
    for (const DoorState& d : now) {
        const DoorState* before = nullptr;
        for (const DoorState& b : lastDoors)
            if (b.object == d.object) before = &b;
        if (!before) {
            const Gear::Mat4& m = LyN::Objects::GameObject::from(d.object)->matrix;
            std::printf(
                "%6u %7.3f door listed %s at %.3f,%.3f,%.3f sight %.4f,%.4f state %d enabled %d locks %d on %X\n", f,
                f * dt, doorName(d.object).c_str(), m.at(0, 3), m.at(1, 3), m.at(2, 3), m.at(0, 1), m.at(1, 1), d.state,
                d.enabled ? 1 : 0, d.locks, d.lockedMask);
            if (d.keypadCode >= 0)
                std::printf("%6u %7.3f door code %s %04d\n", f, f * dt, doorName(d.object).c_str(), d.keypadCode);
        } else if (before->state != d.state || before->angle != d.angle || before->enabled != d.enabled ||
                   before->flags != d.flags) {
            doorLine(f, d, before->state != d.state ? "state" : "moves");
        }

        // Each lock: its type, whether it is active and on, its prompt offered and its callback enabled,
        // the callback's text and the failure text (docs/gpe/doors.md 11.1); a line when the door first
        // is listed and whenever one of these changes
        for (i32 i = 0; i < d.locks && i < 4; i++) {
            const DoorState::Lock& l = d.lockInfo[i];
            if (before) {
                const DoorState::Lock& b = before->lockInfo[i];
                if (b.active == l.active && b.on == l.on && b.offered == l.offered && b.enabled == l.enabled &&
                    std::strcmp(b.text, l.text) == 0 && std::strcmp(b.failText, l.failText) == 0)
                    continue;
            }

            std::printf(
                "%6u %7.3f door lock %s %d type %d active %d on %d offered %d enabled %d text \"%s\" fail \"%s\"\n", f,
                f * dt, doorName(d.object).c_str(), i, l.type, l.active ? 1 : 0, l.on ? 1 : 0, l.offered ? 1 : 0,
                l.enabled ? 1 : 0, l.text, l.failText);
        }

        // A stop's zone query (0x10152730): the objects in the door's zone, the stuck actors placed
        if (before && before->unstickRuns != d.unstickRuns)
            std::printf("%6u %7.3f door zone %s holds %d placed %d\n", f, f * dt, doorName(d.object).c_str(),
                        d.unstickFound, d.unstickPlaced);
    }

    lastDoors = now;
}

// --commodes: the doors' commodes (docs/gpe/commodes.md): listed when their door first is, then
// a line whenever one's state or its object's position or sight changes (moving: every frame)
void HeadlessRun::commodesCheck(u32 f) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const CommodeState& c : player.commodes()) {
        Gear::Vec3 pos, sight;
        if (c.commode) {
            const Gear::Mat4& m = LyN::Objects::GameObject::from(c.commode)->matrix;
            pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
            sight = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
        }

        const CommodeSeen* before = nullptr;
        for (const CommodeSeen& b : lastCommodes)
            if (b.s.door == c.door) before = &b;
        const char* what = !before ? "listed"
                           : (before->s.on != c.on || before->s.active != c.active || before->s.offered != c.offered ||
                              before->s.enabled != c.enabled || before->s.inUse != c.inUse)
                               ? "state"
                           : (before->pos.x != pos.x || before->pos.y != pos.y || before->pos.z != pos.z ||
                              before->sight.x != sight.x || before->sight.y != sight.y)
                               ? "moves"
                               : nullptr;

        if (what)
            std::printf(
                "%6u %7.3f commode %s %s of %s at %.4f,%.4f,%.4f sight %.4f,%.4f on %d active %d offered %d enabled %d "
                "use %d\n",
                f, f * dt, what, doorName(c.commode).c_str(), doorName(c.door).c_str(), pos.x, pos.y, pos.z, sight.x,
                sight.y, c.on ? 1 : 0, c.active ? 1 : 0, c.offered ? 1 : 0, c.enabled ? 1 : 0, c.inUse ? 1 : 0);
    }

    lastCommodes.clear();
    for (const CommodeState& c : player.commodes()) {
        CommodeSeen seen{c, {}, {}};
        if (c.commode) {
            const Gear::Mat4& m = LyN::Objects::GameObject::from(c.commode)->matrix;
            seen.pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
            seen.sight = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
        }

        lastCommodes.push_back(seen);
    }
}

// --loot: the containers' and the looting's lines as last printed
void HeadlessRun::lootCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    const auto rows = player.loots();
    for (const LootState& c : rows.loots) {
        const std::string name =
            c.object ? lib.nameOf(LyN::Objects::GameObject::from(c.object)->key()) : std::string("-");
        if (lootFilter != "-" && name.find(lootFilter) == std::string::npos) continue;
        Gear::Vec3 pos, sight;
        if (c.object) {
            const Gear::Mat4& m = LyN::Objects::GameObject::from(c.object)->matrix;
            pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
            sight = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
        }

        char line[512];
        std::snprintf(
            line, sizeof line,
            "%s at %.3f,%.3f,%.3f sight %.3f,%.3f type %d applied %d enter %d/%d exit %d/%d parts %d open %d looted %d items",
            name.c_str(), pos.x, pos.y, pos.z, sight.x, sight.y, c.type, c.applied ? 1 : 0, c.enterOn ? 1 : 0,
            c.enterUse ? 1 : 0, c.exitOn ? 1 : 0, c.exitUse ? 1 : 0, c.parts, c.open ? 1 : 0, c.looted ? 1 : 0);
        std::string text = line;
        for (i32 i = 0; i < c.count && i < 8; i++)
            text += " " + std::to_string(c.items[i][0]) + ":" + std::to_string(c.items[i][1]);
        if (c.dialogs)
            text += " dialogs " + std::to_string(c.dialogIndex) + "/" + std::to_string(c.dialogs) +
                    (c.noMoreDialog ? " done" : "");
        if (lastLoot[c.object] != text) std::printf("%6u %7.3f loot %s\n", f, f * dt, text.c_str());
        lastLoot[c.object] = text;
    }

    std::string looting =
        "looting " + std::to_string(rows.looting ? 1 : 0) + " count " + std::to_string(rows.count) + " entries";
    for (i32 i = 0; i < 8 && i < rows.count; i++)
        looting += " " + std::to_string(rows.entries[i][0]) + ":" + std::to_string(rows.entries[i][1]) + "/" +
                   std::to_string(rows.entries[i][2]);
    if (looting != lastLooting) std::printf("%6u %7.3f loot inventory %s\n", f, f * dt, looting.c_str());
    lastLooting = looting;
}

// --loot-callbacks: each matching container's callbacks' saved actions and points, a line when they change
// (docs/gameplay/zombie_actor_fields.md 6.3: the hung body's 0x1000027 / 0x1000028, m_Offset's points)
void HeadlessRun::lootCallbacksCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const LootCallbackState& c : player.lootCallbacks()) {
        const std::string name =
            c.object ? lib.nameOf(LyN::Objects::GameObject::from(c.object)->key()) : std::string("-");
        if (lootCallbacksFilter != "-" && name.find(lootCallbacksFilter) == std::string::npos) continue;
        char line[256];
        std::snprintf(line, sizeof line,
                      "%s enter saved 0x%X point %.3f,%.3f,%.3f exit saved 0x%X point %.3f,%.3f,%.3f", name.c_str(),
                      c.enterSaved, double(c.enterPoint.x), double(c.enterPoint.y), double(c.enterPoint.z), c.exitSaved,
                      double(c.exitPoint.x), double(c.exitPoint.y), double(c.exitPoint.z));
        if (lastLootCallbacks[c.object] != line) std::printf("%6u %7.3f lootcb %s\n", f, f * dt, line);
        lastLootCallbacks[c.object] = line;
    }
}

// --gamertag: the former survivor's name tag, a line when it changes
void HeadlessRun::gamerTagCheck(u32 f) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    char text[256] = {};
    if (!player.gamerTag(text, i32(sizeof(text)))) return;
    if (lastGamerTag != text) std::printf("%6u %7.3f gamertag %s\n", f, f * dt, text);
    lastGamerTag = text;
}

// --pickups: each pickup's line as last printed, and the ones gone
void HeadlessRun::pickupCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    std::map<OBJ*, std::string> now;
    for (const PickupState& p : player.pickups()) {
        const std::string name =
            p.object ? lib.nameOf(LyN::Objects::GameObject::from(p.object)->key()) : std::string("-");
        if (pickupFilter != "-" && name.find(pickupFilter) == std::string::npos) continue;
        Gear::Vec3 pos, x;
        if (p.object) {
            const Gear::Mat4& m = LyN::Objects::GameObject::from(p.object)->matrix;
            pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
            x = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
        }

        char line[384];
        std::snprintf(line, sizeof line,
                      "%s%s at %.3f,%.3f,%.3f x %.3f,%.3f,%.3f type %d count %d/%d picked %d applied %d", name.c_str(),
                      p.copy ? " (copy)" : "", pos.x, pos.y, pos.z, x.x, x.y, x.z, p.type, p.count, p.countMax,
                      p.picked ? 1 : 0, p.applied ? 1 : 0);
        now[p.object] = line;
        if (lastPickup[p.object] != line) std::printf("%6u %7.3f pickup %s\n", f, f * dt, line);
    }

    std::vector<std::string> gone;  // (sorted: the map's order is the objects' addresses)
    for (const auto& [o, text] : lastPickup)
        if (!text.empty() && !now.count(o)) gone.push_back(text);
    std::sort(gone.begin(), gone.end());
    for (const std::string& text : gone) std::printf("%6u %7.3f pickup gone %s\n", f, f * dt, text.c_str());
    lastPickup = std::move(now);
}

// --ressources: the manager's lists as last printed
void HeadlessRun::ressCheck(u32 f) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    std::vector<RessourceState> entries;
    std::vector<i32> areas;
    std::vector<std::string> now;
    bool dealt = false;
    i32 place = -1;

    if (player.ressources(entries, areas, dealt, place) && !dealt) {
        // (the update deals again each frame until it can: not printed)
        now.push_back("ressources not dealt");
    } else if (dealt) {
        std::string weapons = "ressources weapons:";
        std::map<i32, std::string> maps;
        for (const RessourceState& r : entries) {
            if (r.weapon) {
                weapons += Gear::format(" %d@%d", r.type, r.area);
                continue;
            }

            std::string& m = maps[r.mapId];
            if (m.empty()) m = Gear::format("ressources map %d:", r.mapId);
            m += Gear::format(" %d:%d@%d", r.type, r.qty, r.area);
        }

        now.push_back(weapons);
        for (const auto& [id, text] : maps) now.push_back(text);
        std::string scanned = "ressources scanned:";
        for (const i32 a : areas) scanned += Gear::format(" %d", a);
        now.push_back(scanned);
        now.push_back(Gear::format("ressources place %d", place));
    }

    if (now != lastRess)
        for (const std::string& line : now) std::printf("%6u %7.3f %s\n", f, f * dt, line.c_str());
    lastRess = std::move(now);
}

}  // namespace Host::Tools
