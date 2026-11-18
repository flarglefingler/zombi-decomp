#include "Tools/Play/HeadlessOptions.h"

#include "Gear/Logging/DebugSwitches.h"
#include <algorithm>
#include <unordered_map>
#include <bit>
#include <functional>
#include <fstream>
#include <map>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include "Actions/ActionModifier.h"
#include "Actions/Tree/NodeAction.h"
#include "Actions/Tree/NodeBlend.h"
#include "Actions/Tree/Tree.h"
#include "CollisionObject/COB.h"
#include "Camera/View.h"
#include "Bink/BinkStream.h"
#include "Tools/Play/Checks.h"
#include "Tools/Play/MotionListing.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "Particles/ParticleModifier.h"
#include "Gear/Math/CrtRand.h"
#include "Gear/Logging/Log.h"
#include "K3D/GpuSprite/ShapeSpriteGen.h"
#include "K3D/Scene.h"
#include "K3D/Visual/VisualModifier.h"
#include "Math/matrix.h"
#include "Skeleton/SkeletonModifier.h"
#include "Tables/TableModifier.h"
#include "Dynamics/Dyn.h"
#include "Dynamics/DynamicsModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Strings/StringSystem.h"
#include "Sound/SoundWorld.h"
#include "SaveGame/SaveImplementation.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Tools/Play/InputScript.h"
#include "Tools/Play/PlayerSession.h"
#include "Tools/Play/NavigationListing.h"
#include "Tools/Play/PlayerTool.h"
#include "Gear/Perf.h"
#include "World/WorldGroup.h"

namespace Host::Tools {

int HeadlessOptions::parse(int argc, char** argv, const LyN::BigFile::Library& lib) {
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--wog") {
            const std::string name = value();
            const u32 key = lib.keyByName(name + ".wog");
            if (!key) {
                std::fprintf(stderr, "no level state %s\n", name.c_str());
                return 2;
            }

            const auto w = LyN::World::worldsToLoad(lib, key);
            worlds.insert(worlds.end(), w.begin(), w.end());
            if (!bootState) bootState = key;
        } else if (a == "--flow") {
            flowLog = true;
        } else if (a == "--survivor-look") {
            survivorLook = true;
        } else if (a == "--survivor-visuals") {
            survivorVisuals = true;
        } else if (a == "--arms") {
            armsLog = true;
        } else if (a == "--seq") {
            seqLog = true;
        } else if (a == "--missions") {
            missionLog = true;
        } else if (a == "--dialogs") {
            dialogLog = true;
        } else if (a == "--scanner") {
            scannerLog = true;
        } else if (a == "--scanner-channels") {
            scannerLog = true;

            scannerChannels = true;
        } else if (a == "--minimap") {
            minimapLog = true;
        } else if (a == "--music") {
            musicLog = true;
        } else if (a == "--drops") {
            dropLog = true;
        } else if (a == "--ressources") {
            ressLog = true;
        } else if (a == "--videos") {
            videoLog = true;
        } else if (a == "--view") {
            viewLog = true;
        } else if (a == "--water") {
            waterLog = true;
        } else if (a == "--weather") {
            weatherLog = true;
        } else if (a == "--script-methods") {
            scriptMethods = true;
        } else if (a == "--script-classes") {
            scriptClasses = true;
        } else if (a == "--shakes") {
            shakeLog = true;
        } else if (a == "--sound-watch") {
            soundWatch = value();

            withSound = true;
        } else if (a == "--sound-spans") {
            std::string list = value();
            for (size_t from = 0; from <= list.size();) {
                const size_t comma = std::min(list.find(',', from), list.size());
                if (comma > from) soundSpans.push_back({list.substr(from, comma - from), 0});
                from = comma + 1;
            }

            withSound = true;
        } else if (a == "--particles") {
            particleFilter = value();
        } else if (a == "--splashes") {
            splashLog = true;
        } else if (a == "--weather-set") {
            WeatherSet w;
            if (std::sscanf(value().c_str(), "%d,%f", &w.target, &w.start) != 2 || w.target < 0 || w.target > 2) {
                std::fprintf(stderr, "--weather-set needs STATE,T (STATE 0 dry, 1 light, 2 heavy)\n");
                return 2;
            }

            weatherSets.push_back(w);
        } else if (a == "--subtitles") {
            subtitles = true;
        } else if (a == "--mission") {
            static const char* const kActions[] = {"activate", "validate", "silence", "osilence", "reset"};
            char action[16] = {};
            MissionAct m;

            m.action = -1;
            if (std::sscanf(value().c_str(), "%15[a-z],%d,%d,%f", action, &m.mission, &m.objective, &m.start) == 4)
                for (i32 k = 0; k < 5; k++)
                    if (std::string(action) == kActions[k]) m.action = k;
            if (m.action < 0) {
                std::fprintf(
                    stderr,
                    "--mission needs ACTION,M,O,T (activate, validate, silence, osilence or reset; e.g. validate,1,1,2)\n");
                return 2;
            }

            missionActs.push_back(m);
        } else if (a == "--custom-bits") {
            const std::string v = value();
            const size_t comma = v.find(',');
            CustomBitsSet c;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%i,%i,%f", reinterpret_cast<i32*>(&c.set),
                            reinterpret_cast<i32*>(&c.clear), &c.start) != 3) {
                std::fprintf(stderr, "--custom-bits needs NAME,set,clear,T (e.g. GPE_Generator,1,0,2)\n");
                return 2;
            }

            c.name = v.substr(0, comma);
            customBits.push_back(c);
        } else if (a == "--mdf-active") {
            const std::string v = value();
            const size_t comma = v.find(',');
            MdfActive m;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%i,%i,%i,%f", &m.type, &m.rank, &m.on, &m.start) != 4) {
                std::fprintf(stderr, "--mdf-active needs OBJECT,CLASS,RANK,ON,T (e.g. 0xADD19835,0x45,1,1,2)\n");
                return 2;
            }

            m.object = v.substr(0, comma);
            mdfActives.push_back(m);
        } else if (a == "--zone-pairs") {
            const std::string v = value();
            for (size_t from = 0, to; from <= v.size(); from = to + 1) {
                to = v.find(',', from);
                if (to == std::string::npos) to = v.size();
                zonePairObjects.push_back(v.substr(from, to - from));
            }
        } else if (a == "--eval-triggers") {
            const std::string v = value();
            const size_t comma = v.find(',');
            EvalTriggers item;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%f,%f,%d,%d", &item.start, &item.period, &item.execution,
                            &item.sequence) < 2 ||
                item.period <= 0.0f) {
                std::fprintf(stderr, "--eval-triggers needs OBJECT,T,PERIOD[,EXEC[,SEQUENCE]]\n");
                return 2;
            }

            item.object = v.substr(0, comma);
            evalTriggers.push_back(std::move(item));
        } else if (a == "--obj-apply") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ObjectApply item;

            if (comma == std::string::npos || std::sscanf(v.c_str() + comma + 1, "%d,%f", &item.on, &item.start) != 2) {
                std::fprintf(stderr, "--obj-apply needs OBJECT,ON,T\n");
                return 2;
            }

            item.object = v.substr(0, comma);
            objectApplies.push_back(std::move(item));
        } else if (a == "--area-change") {
            const std::string spec = value();
            const size_t comma = spec.find(',');
            AreaChange change;

            if (comma == std::string::npos ||
                std::sscanf(spec.c_str() + comma + 1, "%i,%f", &change.map, &change.time) != 2) {
                std::fprintf(stderr, "--area-change needs WOG,MAP_ID,T\n");
                return 2;
            }

            change.state = lib.keyByName(spec.substr(0, comma) + ".wog");
            if (!change.state) {
                std::fprintf(stderr, "--area-change: unknown level state\n");
                return 2;
            }

            areaChanges.push_back(change);
        } else if (a == "--teleport") {
            Teleport t;
            if (std::sscanf(value().c_str(), "%f,%f,%f,%f,%f", &t.start, &t.x, &t.y, &t.z, &t.yaw) != 5) {
                std::fprintf(stderr, "--teleport needs T,x,y,z,yawDeg (e.g. 2,46.32,-18.7,1.73,180)\n");
                return 2;
            }

            teleports.push_back(t);
        } else if (a == "--input") {
            script = value();
        } else if (a == "--fps") {
            fps = f32(std::atof(value().c_str()));
        } else if (a == "--dt-jitter") {
            unsigned seed = 0, first = 0, last = ~0u;
            float lo = 0, hi = 0;
            if (std::sscanf(value().c_str(), "%u,%f,%f,%u,%u", &seed, &lo, &hi, &first, &last) < 3) {
                std::fprintf(stderr, "--dt-jitter needs SEED,MIN_MS,MAX_MS[,FIRST,LAST]\n");
                return 2;
            }

            jitterSeed = seed ? seed : 1;
            jitterMin = lo;
            jitterMax = hi;
            jitterFirst = first;
            jitterLast = last;
        } else if (a == "--no-collision") {
            noCollision = true;
        } else if (a == "--anim") {
            anim = true;
        } else if (a == "--anim-signals") {
            animSignalList = std::atoll(value().c_str());
        } else if (a == "--doors") {
            doors = true;
        } else if (a == "--skin-placement") {
            skinPlacementFilter = value();
        } else if (a == "--nav-actors") {
            navActors = true;
        } else if (a == "--placement") {
            placementFilter = value();
        } else if (a == "--call") {
            const std::string v = value();
            ScriptCall item;
            std::vector<std::string> parts;

            for (size_t from = 0, to; from <= v.size(); from = to + 1) {
                to = v.find(',', from);
                if (to == std::string::npos) to = v.size();
                parts.push_back(v.substr(from, to - from));
            }

            if (parts.size() < 6 || parts.size() > 7) {
                std::fprintf(stderr, "--call needs OBJECT,CLASS,RANK,METHOD,ARG,T[,PERIOD]\n");
                return 2;
            }

            item.object = parts[0];
            item.className = parts[1];
            item.rank = std::atoi(parts[2].c_str());
            item.method = parts[3];

            // ARG is the stock's first word, or two words as W0:W1, with an object at +0x28 as ...@OBJECT
            std::string arg = parts[4];
            if (const size_t at = arg.find('@'); at != std::string::npos) {
                item.stockObject = arg.substr(at + 1);
                arg.resize(at);
            }

            item.argument = u32(std::strtoul(arg.c_str(), nullptr, 0));
            if (const size_t colon = arg.find(':'); colon != std::string::npos)
                item.argument1 = u32(std::strtoul(arg.c_str() + colon + 1, nullptr, 0));
            item.start = std::strtof(parts[5].c_str(), nullptr);
            if (parts.size() == 7) item.period = std::strtof(parts[6].c_str(), nullptr);
            scriptCalls.push_back(std::move(item));
        } else if (a == "--object-matrix") {
            objectMatrix = true;
            objectStateFilter = value();
        } else if (a == "--object-transform") {
            objectTransform = true;
            objectStateFilter = value();
        } else if (a == "--object-activity") {
            objectActivity = true;

            objectStateFilter = value();
        } else if (a == "--object-dyn") {
            objectDyn = true;
            objectStateFilter = value();
        } else if (a == "--fauna") {
            faunaFilter = value();
        } else if (a == "--object-state") {
            objectStateFilter = value();
        } else if (a == "--commodes") {
            commodes = true;
        } else if (a == "--loot-callbacks" && i + 1 < argc) {
            lootCallbacksFilter = argv[++i];
        } else if (a == "--gamertag") {
            gamerTag = true;
        } else if (a == "--loot" && i + 1 < argc) {
            loot = true;

            lootFilter = argv[++i];
        } else if (a == "--pickups" && i + 1 < argc) {
            pickups = true;
            pickupFilter = argv[++i];
        } else if (a == "--fields") {
            fields = withSound = true;
        } else if (a == "--sound-sources") {
            soundSources = fields = withSound = true;
        } else if (a == "--sound-voices") {
            soundVoices = fields = withSound = true;
        } else if (a == "--sound-mix") {
            soundMix = fields = withSound = true;  // (the kit that ducks is stepped by the sound world)
        } else if (a == "--sound-buses") {
            soundBuses = withSound = true;
        } else if (a == "--zombies") {
            zombies = true;
        } else if (a == "--corpse-attachments") {
            corpseAttachments = true;
        } else if (a == "--corpse-behaviours") {
            corpseBehaviours = true;
        } else if (a == "--corpse-rain") {
            corpseRain = true;
        } else if (a == "--corpses") {
            corpseRows = true;
        } else if (a == "--ragdoll-slots") {
            ragdollSlots = true;
        } else if (a == "--ragdoll-bodies") {
            ragdollSlots = ragdollBodiesToo = true;
        } else if (a == "--outfits") {
            zombies = outfits = true;
        } else if (a == "--zombie") {
            zombies = true;

            zombieFilter = value();
        } else if (a == "--omniscient") {
            omniscientFilter = value();
        } else if (a == "--look") {
            zombies = lookRows = true;
        } else if (a == "--penetration") {
            zombies = penetrationRows = true;
        } else if (a == "--melee") {
            melee = true;
        } else if (a == "--bone-reads") {
            boneReads = true;
        } else if (a == "--gore") {
            gore = true;
        } else if (a == "--motion-support") {
            motionSupportRows = true;

            if (i + 1 < argc && argv[i + 1][0] != '-') motionSupportFilter = argv[++i];
        } else if (a == "--mounted") {
            mountedRows = true;
        } else if (a == "--ladders") {
            ladderRows = true;
        } else if (a == "--c4") {
            c4Rows = true;
        } else if (a == "--mines") {
            mineRows = true;
        } else if (a == "--paf-records") {
            pafRows = true;  // with --mines: the paf listener records each mine has (docs/formats/world.md, loader)
        } else if (a == "--destructibles") {
            destructibleRows = true;
        } else if (a == "--explosions") {
            explosionRows = true;
        } else if (a == "--motion") {
            motionRows = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') motionFilter = argv[++i];

            // `zombie`: the --zombie-filtered zombies' bodies (their puppets')
            if (motionFilter == "zombie") motionZombies = true, motionFilter.clear();
        } else if (a == "--give") {
            give = value();
        } else if (a == "--paf") {
            if (std::sscanf(value().c_str(), "%i,%f,%f,%i,%f", reinterpret_cast<int*>(&pafType), &pafDamage, &pafPeriod,
                            &pafF2C, &pafFrom) < 3 ||
                !(0.0f < pafPeriod)) {
                std::fprintf(stderr, "--paf needs type,damage,period[,f2C[,fromDegrees]] (e.g. 0x1008001,20,2)\n");
                return 2;
            }

            melee = true;
        } else if (a == "--paf-count") {
            pafCount = u32(std::strtoul(value().c_str(), nullptr, 0));
        } else if (a == "--ray" || a == "--ray-eye") {
            // A probe ray after a frame: --ray F,ox,oy,oz,dx,dy,dz[,mask,max] (a segment) or
            // --ray-eye F,length[,mask,max] (from the view's eye along it)
            Probe pr;
            pr.eye = a == "--ray-eye";
            const std::string v = value();
            int n = pr.eye ? std::sscanf(v.c_str(), "%u,%f,%i,%i", &pr.frame, &pr.length, &pr.mask, &pr.max)
                           : std::sscanf(v.c_str(), "%u,%f,%f,%f,%f,%f,%f,%i,%i", &pr.frame, &pr.origin.x, &pr.origin.y,
                                         &pr.origin.z, &pr.delta.x, &pr.delta.y, &pr.delta.z, &pr.mask, &pr.max);

            if (n < (pr.eye ? 2 : 7)) {
                std::fprintf(stderr, "--ray needs F,ox,oy,oz,dx,dy,dz[,mask,max]; --ray-eye F,length[,mask,max]\n");
                return 2;
            }

            probes.push_back(pr);
        } else if (a == "--zpaf") {
            ZPaf z;
            if (std::sscanf(value().c_str(), "%i,%f,%i,%i,%f,%f,%i", reinterpret_cast<int*>(&z.type), &z.damage,
                            &z.weapon, &z.part, &z.start, &z.period, &z.count) != 7 ||
                z.count < 1) {
                std::fprintf(
                    stderr,
                    "--zpaf needs type,damage,weaponType,part,start,period,count (e.g. 0x100032,65,6,6,3,0.5,4)\n");
                return 2;
            }

            zpafs.push_back(z);
            melee = true;
        } else if (a == "--zreset") {
            zresets.push_back(f32(std::atof(value().c_str())));
        } else if (a == "--opaf") {
            const std::string v = value();
            const size_t comma = v.find(',');
            OPaf o;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%i,%f,%i,%f,%i", reinterpret_cast<int*>(&o.type), &o.damage,
                            &o.weapon, &o.start, &o.part) < 4) {
                std::fprintf(
                    stderr, "--opaf needs NAME,type,damage,weaponType,start (e.g. PFB_GPE_GazTank.obj,0x101,77,1,2)\n");
                return 2;
            }

            o.name = v.substr(0, comma);
            opafs.push_back(o);
            melee = true;
        } else if (a == "--zplace") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ZPlace zp;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%f,%f,%f,%f", &zp.pos.x, &zp.pos.y, &zp.pos.z, &zp.yaw) != 4) {
                std::fprintf(stderr, "--zplace needs name,x,y,z,yawDeg (e.g. Roaming_01,3.99,1.2,55.5,90)\n");
                return 2;
            }

            zp.name = v.substr(0, comma);
            zplaces.push_back(zp);
            zombies = true;
        } else if (a == "--zapply") {
            zapplies.push_back(value());
            zombies = true;
        } else if (a == "--zevolved") {
            zevolved.push_back(value());
            zombies = true;
        } else if (a == "--zroam") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ZRoam zr;

            if (comma == std::string::npos || std::sscanf(v.c_str() + comma + 1, "%f", &zr.radius) != 1) {
                std::fprintf(stderr, "--zroam needs name,radius (e.g. SPW_ZombieAScanner,0)\n");
                return 2;
            }

            zr.name = v.substr(0, comma);
            zroams.push_back(zr);
            zombies = true;
        } else if (a == "--zitem") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ZItem zi;

            if (comma == std::string::npos || std::sscanf(v.c_str() + comma + 1, "%i,%i", &zi.type, &zi.count) != 2) {
                std::fprintf(stderr, "--zitem needs name,type,count (e.g. AscShaft_A1_4,101,3)\n");
                return 2;
            }

            zi.name = v.substr(0, comma);
            zitems.push_back(zi);
            zombies = true;
        } else if (a == "--matanim") {
            char target[16] = {};
            MatAnimSwitch ms;
            if (std::sscanf(value().c_str(), "%15[a-z],%i,%i,%f", target, &ms.channel, &ms.on, &ms.start) != 4 ||
                (std::string(target) != "zombie" && std::string(target) != "weapon" && std::string(target) != "arms")) {
                std::fprintf(
                    stderr,
                    "--matanim needs target,channel,on,start (target zombie, weapon or arms; e.g. zombie,0xB,1,2)\n");
                return 2;
            }

            ms.target = std::string(target) == "zombie" ? 0 : std::string(target) == "weapon" ? 1 : 2;
            matSwitches.push_back(ms);
        } else if (a == "--zcmd") {
            // t:id,value entries separated by ';' (t in seconds)
            const std::string list = value();
            size_t at = 0;
            while (at < list.size()) {
                const size_t end = std::min(list.find(';', at), list.size());
                RagdollCommand c;
                if (std::sscanf(list.substr(at, end - at).c_str(), "%f:%i,%f", &c.start, &c.id, &c.value) != 3) {
                    std::fprintf(stderr,
                                 "--zcmd needs t:id,value entries separated by ';' (e.g. 2:0x32,0;2:0x33,1.5)\n");
                    return 2;
                }

                zcmds.push_back(c);
                at = end + 1;
            }
        } else if (a == "--local-second") {
            localSecond = std::atoi(value().c_str());
        } else if (a == "--crit-roll") {
            critRoll = true;
        } else if (a == "--profile") {
            profile = value();
        } else if (a == "--continue") {
            continueSlot = std::atoi(value().c_str());
        } else if (a == "--survival") {
            survival = true;
        } else if (a == "--chicken") {
            chicken = true;
        } else if (a == "--opening") {
            opening = true;
        } else if (a == "--generator") {
            generator = true;
        } else if (a == "--seq-done") {
            const std::string v = value();

            const size_t comma = v.find(',');
            if (comma == std::string::npos || !std::atoi(v.c_str())) {
                std::fprintf(stderr, "--seq-done needs MAP,OBJECT[,SEQUENCE]\n");
                return 2;
            }

            std::string name = v.substr(comma + 1);
            u32 sequence = 0xFFFFFFFFu;
            if (const size_t second = name.find(','); second != std::string::npos) {
                sequence = u32(std::strtoul(name.c_str() + second + 1, nullptr, 10));
                name.resize(second);
            }

            sequencersDone.emplace_back(std::atoi(v.c_str()), std::move(name), sequence);
        } else if (a == "--bed-use") {
            const std::string spec = value();
            const size_t comma = spec.find(',');
            BedUse b;

            if (comma == std::string::npos || std::sscanf(spec.c_str() + comma + 1, "%f", &b.start) != 1) {
                std::fprintf(stderr, "--bed-use needs NAME,T\n");
                return 2;
            }

            b.name = spec.substr(0, comma);
            bedUses.push_back(std::move(b));
        } else if (a == "--loot-zombie") {
            zombieLootTimes.push_back(std::strtof(value().c_str(), nullptr));
        } else if (a == "--surface") {
            surfaceLog = true;
        } else if (a == "--inventory") {
            inventoryLog = true;
        } else if (a == "--mouse") {
            mouseLog = true;
        } else if (a == "--mouse-zones") {
            mouseLog = mouseZones = true;
        } else if (a == "--displays") {
            displaysLog = true;
        } else if (a == "--fire-players") {
            firePlayersLog = true;
        } else if (a == "--score") {
            scoreLog = true;
        } else if (a == "--drc") {
            drcLog = true;
        } else if (a == "--drc-level") {
            ItemGive g;

            std::sscanf(value().c_str(), "%d,%u", &g.type, &g.frame);
            drcLevels.push_back(g);
        } else if (a == "--shortcut") {
            ItemGive g;
            std::sscanf(value().c_str(), "%d,%u", &g.type, &g.frame);
            shortcuts.push_back(g);
        } else if (a == "--macro-map") {
            macroMapLog = true;
        } else if (a == "--cctv") {
            cctvLog = true;
        } else if (a == "--workbench") {
            workbenchName = value();
        } else if (a == "--give-item") {
            ItemGive g;
            std::sscanf(value().c_str(), "%d,%d,%u,%d", &g.type, &g.count, &g.frame, &g.countMax);

            itemGives.push_back(g);
        } else if (a == "--render-params-blend") {
            renderParamsBlend = u32(std::strtoul(value().c_str(), nullptr, 0));
            renderParamsLog = true;
        } else if (a == "--render-params") {
            renderParamsLog = true;
        } else if (a == "--interact") {
            interact = true;
        } else if (a == "--reports") {
            reports = true;
        } else if (a == "--player-zombie") {
            playerZombieRows = true;
        } else if (a == "--hud") {
            hud = true;
        } else if (a == "--debug-text") {
            debugTextLog = true;
        } else if (a == "--rumble") {
            rumble = true;
        } else if (a == "--assist") {
            assist = true;
        } else if (a == "--cinematic-locks") {
            cinematicLog = true;
        } else if (a == "--torch") {
            torch = true;
        } else if (a == "--lights") {
            lights = true;
        } else if (a == "--torch-full") {
            torchFull = true;
        } else if (a == "--kit-triggers") {
            kitTriggers = true;
        } else if (a == "--check-aim-snap") {
            aimSnapGolden = value();
        } else if (a == "--crt-rand") {
            // The first N draws of the game thread's C runtime rand() the gamecode shares with the
            // engine (Gear/Math/CrtRand.h; tools/check_crt_rand.py), then exit
            const int count = std::atoi(value().c_str());
            for (int i = 0; i < count; i++) std::printf("crt-rand %d %d\n", i, Gear::crtRand().next());

            return 0;
        } else if (a == "--sound") {
            withSound = true;
        } else if (a == "--sound-keyed") {
            soundKeyed = withSound = true;
        } else if (a == "--sound-filters") {
            soundFilters = withSound = true;
        } else if (a == "--sound-mute") {
            soundMute = withSound = true;
        } else if (a == "--sound-wav") {
            soundWav = value();
            withSound = true;
        } else if (a == "--sound-probe") {
            const std::string arg = value();
            const size_t comma = arg.find(',');
            if (comma == std::string::npos || std::sscanf(arg.c_str() + comma + 1, "%f,%f,%f", &soundProbePosition.x,
                                                          &soundProbePosition.y, &soundProbePosition.z) != 3) {
                std::fprintf(stderr, "--sound-probe needs SET,x,y,z\n");
                return 2;
            }

            soundProbeSet = arg.substr(0, comma);
            withSound = true;
        } else if (a == "--sound-probe-every") {
            soundProbeEvery = std::max(1, std::atoi(value().c_str()));
        } else if (a == "--breath") {
            breath = withSound = true;
        } else if (a == "--switches") {
            switches = withSound = true;
        } else if (a == "--start") {
            if (std::sscanf(value().c_str(), "%f,%f,%f,%f", &startX, &startY, &startZ, &startYaw) != 4) {
                std::fprintf(stderr, "--start needs x,y,z,yawDeg\n");
                return 2;
            }

            haveStart = true;
        } else if (a == "--front-end-probe") {
            frontEndProbe = true;
        } else if (a == "--front-end-opening-probe") {
            frontEndProbe = frontEndOpeningProbe = true;
            frontEndFrames = 11400;
        } else if (a == "--front-end-options-probe") {
            frontEndProbe = true;
            frontEndOptionsProbe = true;
        } else if (a == "--front-end-remap-probe") {
            frontEndProbe = true;
            frontEndRemapProbe = true;
        } else if (a == "--front-end-idle-probe") {
            frontEndProbe = true;
            frontEndIdleProbe = true;
            frontEndFrames = 440;
        } else if (a == "--front-end-mouse-probe") {
            frontEndProbe = true;

            frontEndMouseProbe = true;
        } else if (a == "--front-end-skip-probe") {
            frontEndProbe = true;
            frontEndSkipProbe = true;
            frontEndFrames = 600;
        } else if (a == "--front-end-input") {
            frontEndProbe = true;
            frontEndInput = value();
        } else if (a == "--front-end-frames") {
            frontEndFrames = std::max(1, std::atoi(value().c_str()));
        } else if (a == "--front-end-view") {
            frontEndViewEvery = u32(std::max(1, std::atoi(value().c_str())));
        } else if (a == "--every") {
            every = std::max(1, std::atoi(value().c_str()));
        } else {
            worlds.push_back(u32(std::strtoul(a.c_str(), nullptr, 16)));
        }
    }

    return -1;
}

}  // namespace Host::Tools
