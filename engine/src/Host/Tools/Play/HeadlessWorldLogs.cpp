// What ZOMBI --headless prints of the level's objects, one check per option, each a member of HeadlessRun that the
// frame loop calls after a frame and that keeps what it printed last, so a line comes out only when something changed:
//   --doors          the doors' state, angle, progress and locks, and the zone query of a stop (docs/gpe/doors.md)
//   --commodes       the doors' commodes: their state and where they stand (docs/gpe/commodes.md)
//   --loot           the loot containers and the inventory application's looting (docs/gameplay/loot.md)
//   --loot-callbacks the containers' callbacks' saved actions and points (docs/gameplay/zombie_actor_fields.md 6.3)
//   --gamertag       the former survivor's name tag
//   --pickups        the pickups (docs/gameplay/inventory.md 7), and the ones gone
//   --ressources     the resource manager's lists: the weapons, the maps, the scanned areas and the place
// Was: the old headlessMain's doorName, doorLine, doorsCheck, commodesCheck, lootCheck, lootCallbacksCheck,
// gamerTagCheck, pickupCheck and ressCheck (player.cpp).

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// How many locks of a door the state lists (DoorState::lockInfo holds the first four)
constexpr i32 kDoorLocksListed = 4;

// How many of a container's entries the state lists (LootState::items holds the first eight)
constexpr i32 kLootItemsListed = 8;

// How many of the inventory application's entries the loot rows list (the rows' entries hold eight)
constexpr i32 kLootEntriesListed = 8;

// The size of the text buffers of one loot line, one loot callbacks line and one pickup line
constexpr size_t kLootLineSize = 512;
constexpr size_t kLootCallbacksLineSize = 256;
constexpr size_t kPickupLineSize = 384;

// The size of the buffer the gamer tag is read into
constexpr size_t kGamerTagSize = 256;

// The columns of a game object's matrix that the logs read: the position, the sight (the Y axis) and the X axis
constexpr i32 kPositionColumn = 3;
constexpr i32 kSightColumn = 1;
constexpr i32 kRightColumn = 0;

}  // namespace

std::string HeadlessRun::doorName(OBJ* object) {
    LyN::BigFile::Library& library = *library_;

    return object ? library.nameOf(LyN::Objects::GameObject::from(object)->key()) : std::string("-");
}

void HeadlessRun::doorLine(u32 frame, const DoorState& door, const char* what) {
    const f32& dt = dt_;

    const Gear::Mat4& matrix = LyN::Objects::GameObject::from(door.object)->matrix;
    std::printf("%6u %7.3f door %s %s state %d angle %.4f progress %.4f dir %+.0f enabled %d flags %05X locks %d on %X "
                "sight %.5f,%.5f\n",
                frame, frame * dt, what, doorName(door.object).c_str(), door.state, door.angle, door.progress,
                door.direction, door.enabled ? 1 : 0, door.flags, door.locks, door.lockedMask,
                matrix.at(0, kSightColumn), matrix.at(1, kSightColumn));
}

// --doors: each door's state, angle and progress as the last frame left them; a line whenever
// they change (a door moving: every frame), the list itself on the first frame
void HeadlessRun::doorsCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    const std::vector<DoorState> now = player.doors();
    for (const DoorState& door : now) {
        // The same door in the list of the last frame (none: it is listed now for the first time)
        const DoorState* before = nullptr;
        for (const DoorState& previous : lastDoors) {
            if (previous.object == door.object) before = &previous;
        }

        if (!before) {
            const Gear::Mat4& matrix = LyN::Objects::GameObject::from(door.object)->matrix;
            std::printf(
                "%6u %7.3f door listed %s at %.3f,%.3f,%.3f sight %.4f,%.4f state %d enabled %d locks %d on %X\n",
                frame, frame * dt, doorName(door.object).c_str(), matrix.at(0, kPositionColumn),
                matrix.at(1, kPositionColumn), matrix.at(2, kPositionColumn), matrix.at(0, kSightColumn),
                matrix.at(1, kSightColumn), door.state, door.enabled ? 1 : 0, door.locks, door.lockedMask);
            if (door.keypadCode >= 0) {
                std::printf("%6u %7.3f door code %s %04d\n", frame, frame * dt, doorName(door.object).c_str(),
                            door.keypadCode);
            }
        } else if (before->state != door.state || before->angle != door.angle || before->enabled != door.enabled ||
                   before->flags != door.flags) {
            doorLine(frame, door, before->state != door.state ? "state" : "moves");
        }

        // Each lock: its type, whether it is active and on, its prompt offered and its callback enabled,
        // the callback's text and the failure text (docs/gpe/doors.md 11.1); a line when the door first
        // is listed and whenever one of these changes
        for (i32 i = 0; i < door.locks && i < kDoorLocksListed; i++) {
            const DoorState::Lock& lock = door.lockInfo[i];
            if (before) {
                const DoorState::Lock& previousLock = before->lockInfo[i];
                if (previousLock.active == lock.active && previousLock.on == lock.on &&
                    previousLock.offered == lock.offered && previousLock.enabled == lock.enabled &&
                    std::strcmp(previousLock.text, lock.text) == 0 &&
                    std::strcmp(previousLock.failText, lock.failText) == 0)
                    continue;
            }

            std::printf(
                "%6u %7.3f door lock %s %d type %d active %d on %d offered %d enabled %d text \"%s\" fail \"%s\"\n",
                frame, frame * dt, doorName(door.object).c_str(), i, lock.type, lock.active ? 1 : 0, lock.on ? 1 : 0,
                lock.offered ? 1 : 0, lock.enabled ? 1 : 0, lock.text, lock.failText);
        }

        // A stop's zone query (0x10152730): the objects in the door's zone, the stuck actors placed
        if (before && before->unstickRuns != door.unstickRuns) {
            std::printf("%6u %7.3f door zone %s holds %d placed %d\n", frame, frame * dt, doorName(door.object).c_str(),
                        door.unstickFound, door.unstickPlaced);
        }
    }

    lastDoors = now;
}

// --commodes: the doors' commodes (docs/gpe/commodes.md): listed when their door first is, then
// a line whenever one's state or its object's position or sight changes (moving: every frame)
void HeadlessRun::commodesCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const CommodeState& commode : player.commodes()) {
        Gear::Vec3 position, sight;
        if (commode.commode) {
            const Gear::Mat4& matrix = LyN::Objects::GameObject::from(commode.commode)->matrix;
            position = {matrix.at(0, kPositionColumn), matrix.at(1, kPositionColumn), matrix.at(2, kPositionColumn)};
            sight = {matrix.at(0, kSightColumn), matrix.at(1, kSightColumn), matrix.at(2, kSightColumn)};
        }

        // The same commode in the list of the last frame (none: listed), and what changed since: its state
        // (on, active, offered, enabled, in use), or else where it stands (moves)
        const CommodeSeen* before = nullptr;
        for (const CommodeSeen& previous : lastCommodes) {
            if (previous.s.door == commode.door) before = &previous;
        }

        const char* what = nullptr;
        if (!before) {
            what = "listed";
        } else if (before->s.on != commode.on || before->s.active != commode.active ||
                   before->s.offered != commode.offered || before->s.enabled != commode.enabled ||
                   before->s.inUse != commode.inUse) {
            what = "state";
        } else if (before->pos.x != position.x || before->pos.y != position.y || before->pos.z != position.z ||
                   before->sight.x != sight.x || before->sight.y != sight.y) {
            what = "moves";
        }

        if (what) {
            std::printf("%6u %7.3f commode %s %s of %s at %.4f,%.4f,%.4f sight %.4f,%.4f on %d active %d offered %d "
                        "enabled %d use %d\n",
                        frame, frame * dt, what, doorName(commode.commode).c_str(), doorName(commode.door).c_str(),
                        position.x, position.y, position.z, sight.x, sight.y, commode.on ? 1 : 0,
                        commode.active ? 1 : 0, commode.offered ? 1 : 0, commode.enabled ? 1 : 0,
                        commode.inUse ? 1 : 0);
        }
    }

    // What the frame leaves for the next one to compare with
    lastCommodes.clear();
    for (const CommodeState& commode : player.commodes()) {
        CommodeSeen seen{commode, {}, {}};
        if (commode.commode) {
            const Gear::Mat4& matrix = LyN::Objects::GameObject::from(commode.commode)->matrix;
            seen.pos = {matrix.at(0, kPositionColumn), matrix.at(1, kPositionColumn), matrix.at(2, kPositionColumn)};
            seen.sight = {matrix.at(0, kSightColumn), matrix.at(1, kSightColumn), matrix.at(2, kSightColumn)};
        }

        lastCommodes.push_back(seen);
    }
}

// --loot: the containers' and the looting's lines as last printed
void HeadlessRun::lootCheck(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    const auto rows = player.loots();
    for (const LootState& container : rows.loots) {
        const std::string name = container.object
                                     ? library.nameOf(LyN::Objects::GameObject::from(container.object)->key())
                                     : std::string("-");

        if (lootFilter != "-" && name.find(lootFilter) == std::string::npos) continue;

        Gear::Vec3 position, sight;
        if (container.object) {
            const Gear::Mat4& matrix = LyN::Objects::GameObject::from(container.object)->matrix;
            position = {matrix.at(0, kPositionColumn), matrix.at(1, kPositionColumn), matrix.at(2, kPositionColumn)};
            sight = {matrix.at(0, kSightColumn), matrix.at(1, kSightColumn), matrix.at(2, kSightColumn)};
        }

        char line[kLootLineSize];
        std::snprintf(line, sizeof line,
                      "%s at %.3f,%.3f,%.3f sight %.3f,%.3f type %d applied %d enter %d/%d exit %d/%d parts %d open %d "
                      "looted %d items",
                      name.c_str(), position.x, position.y, position.z, sight.x, sight.y, container.type,
                      container.applied ? 1 : 0, container.enterOn ? 1 : 0, container.enterUse ? 1 : 0,
                      container.exitOn ? 1 : 0, container.exitUse ? 1 : 0, container.parts, container.open ? 1 : 0,
                      container.looted ? 1 : 0);

        // Each entry as type:count, then the dialogs the container holds
        std::string text = line;
        for (i32 i = 0; i < container.count && i < kLootItemsListed; i++) {
            text += " " + std::to_string(container.items[i][0]) + ":" + std::to_string(container.items[i][1]);
        }

        if (container.dialogs) {
            text += " dialogs " + std::to_string(container.dialogIndex) + "/" + std::to_string(container.dialogs) +
                    (container.noMoreDialog ? " done" : "");
        }

        if (lastLoot[container.object] != text) std::printf("%6u %7.3f loot %s\n", frame, frame * dt, text.c_str());
        lastLoot[container.object] = text;
    }

    // The inventory application's looting: whether it loots, and its entries as type:count/third column
    std::string looting =
        "looting " + std::to_string(rows.looting ? 1 : 0) + " count " + std::to_string(rows.count) + " entries";
    for (i32 i = 0; i < kLootEntriesListed && i < rows.count; i++) {
        looting += " " + std::to_string(rows.entries[i][0]) + ":" + std::to_string(rows.entries[i][1]) + "/" +
                   std::to_string(rows.entries[i][2]);
    }

    if (looting != lastLooting) std::printf("%6u %7.3f loot inventory %s\n", frame, frame * dt, looting.c_str());
    lastLooting = looting;
}

// --loot-callbacks: each matching container's callbacks' saved actions and points, a line when they change
// (docs/gameplay/zombie_actor_fields.md 6.3: the hung body's 0x1000027 / 0x1000028, m_Offset's points)
void HeadlessRun::lootCallbacksCheck(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const LootCallbackState& callbacks : player.lootCallbacks()) {
        const std::string name = callbacks.object
                                     ? library.nameOf(LyN::Objects::GameObject::from(callbacks.object)->key())
                                     : std::string("-");

        if (lootCallbacksFilter != "-" && name.find(lootCallbacksFilter) == std::string::npos) continue;

        char line[kLootCallbacksLineSize];
        std::snprintf(line, sizeof line,
                      "%s enter saved 0x%X point %.3f,%.3f,%.3f exit saved 0x%X point %.3f,%.3f,%.3f", name.c_str(),
                      callbacks.enterSaved, double(callbacks.enterPoint.x), double(callbacks.enterPoint.y),
                      double(callbacks.enterPoint.z), callbacks.exitSaved, double(callbacks.exitPoint.x),
                      double(callbacks.exitPoint.y), double(callbacks.exitPoint.z));
        if (lastLootCallbacks[callbacks.object] != line) {
            std::printf("%6u %7.3f lootcb %s\n", frame, frame * dt, line);
        }

        lastLootCallbacks[callbacks.object] = line;
    }
}

// --gamertag: the former survivor's name tag, a line when it changes
void HeadlessRun::gamerTagCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    char text[kGamerTagSize] = {};
    if (!player.gamerTag(text, i32(sizeof(text)))) return;
    if (lastGamerTag != text) std::printf("%6u %7.3f gamertag %s\n", frame, frame * dt, text);
    lastGamerTag = text;
}

// --pickups: each pickup's line as last printed, and the ones gone
void HeadlessRun::pickupCheck(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    std::map<OBJ*, std::string> now;
    for (const PickupState& pickup : player.pickups()) {
        const std::string name =
            pickup.object ? library.nameOf(LyN::Objects::GameObject::from(pickup.object)->key()) : std::string("-");
        if (pickupFilter != "-" && name.find(pickupFilter) == std::string::npos) continue;

        Gear::Vec3 position, x;
        if (pickup.object) {
            const Gear::Mat4& matrix = LyN::Objects::GameObject::from(pickup.object)->matrix;
            position = {matrix.at(0, kPositionColumn), matrix.at(1, kPositionColumn), matrix.at(2, kPositionColumn)};
            x = {matrix.at(0, kRightColumn), matrix.at(1, kRightColumn), matrix.at(2, kRightColumn)};
        }

        char line[kPickupLineSize];
        std::snprintf(line, sizeof line,
                      "%s%s at %.3f,%.3f,%.3f x %.3f,%.3f,%.3f type %d count %d/%d picked %d applied %d", name.c_str(),
                      pickup.copy ? " (copy)" : "", position.x, position.y, position.z, x.x, x.y, x.z, pickup.type,
                      pickup.count, pickup.countMax, pickup.picked ? 1 : 0, pickup.applied ? 1 : 0);
        now[pickup.object] = line;
        if (lastPickup[pickup.object] != line) std::printf("%6u %7.3f pickup %s\n", frame, frame * dt, line);
    }

    std::vector<std::string> gone;  // (sorted: the map's order is the objects' addresses)
    for (const auto& [object, text] : lastPickup) {
        if (!text.empty() && !now.count(object)) gone.push_back(text);
    }

    std::sort(gone.begin(), gone.end());
    for (const std::string& text : gone) std::printf("%6u %7.3f pickup gone %s\n", frame, frame * dt, text.c_str());
    lastPickup = std::move(now);
}

// --ressources: the manager's lists as last printed
void HeadlessRun::ressCheck(u32 frame) {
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
        // The weapons on one line, each map's resources on a line of its own (keyed by the map's id)
        std::string weapons = "ressources weapons:";
        std::map<i32, std::string> maps;
        for (const RessourceState& entry : entries) {
            if (entry.weapon) {
                weapons += Gear::format(" %d@%d", entry.type, entry.area);
                continue;
            }

            std::string& mapLine = maps[entry.mapId];
            if (mapLine.empty()) mapLine = Gear::format("ressources map %d:", entry.mapId);
            mapLine += Gear::format(" %d:%d@%d", entry.type, entry.qty, entry.area);
        }

        now.push_back(weapons);
        for (const auto& [mapId, text] : maps) now.push_back(text);

        std::string scanned = "ressources scanned:";
        for (const i32 area : areas) scanned += Gear::format(" %d", area);
        now.push_back(scanned);
        now.push_back(Gear::format("ressources place %d", place));
    }

    if (now != lastRess) {
        for (const std::string& line : now) std::printf("%6u %7.3f %s\n", frame, frame * dt, line.c_str());
    }

    lastRess = std::move(now);
}

}  // namespace Host::Tools
