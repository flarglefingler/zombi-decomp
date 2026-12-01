// The command line of `ZOMBI --headless`: HeadlessOptions::parse reads argv[2..] one option at a time and fills the
// option variables declared in HeadlessOptions.h. Each option is one branch of the argument loop: a plain switch sets a
// flag (and the switches it implies, like the sound ones that need the sound world), an option with a value reads it
// with sscanf/atoi/strtoul, and a test switch that can be repeated appends a record to its list. The list of options
// and what each prints is the comment at the top of PlayerTool.cpp; docs/engine.md describes the tool.
//
// An argument that is no option is a world key in hex (the old way of naming the worlds to load).
//
// Was: the argument loop of headlessMain in PlayerTool.cpp (earlier player.cpp).
#include "Tools/Play/HeadlessOptions.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "Gear/Math/Random.h"
#include "BigFile/Archive.h"
#include "World/WorldGroup.h"

namespace Host::Tools {

namespace {

// The frames a front-end probe runs for when it is not given --front-end-frames: the opening cinematic's length
// (--front-end-opening-probe), the idle attract wait (--front-end-idle-probe) and the skip test
// (--front-end-skip-probe)
constexpr u32 kFrontEndOpeningProbeFrames = 11400;
constexpr u32 kFrontEndIdleProbeFrames = 440;
constexpr u32 kFrontEndSkipProbeFrames = 600;

// The fields each option's sscanf format reads (the exact count it must return), or the least it may return when the
// format ends in optional fields
constexpr int kWeatherSetFields = 2;
constexpr int kMissionFields = 4;
constexpr int kCustomBitsFields = 3;
constexpr int kMdfActiveFields = 4;
constexpr int kEvalTriggersMinFields = 2;
constexpr int kObjectApplyFields = 2;
constexpr int kAreaChangeFields = 2;
constexpr int kTeleportFields = 5;
constexpr int kDtJitterMinFields = 3;
constexpr int kPafMinFields = 3;
constexpr int kRayEyeMinFields = 2;
constexpr int kRaySegmentMinFields = 7;
constexpr int kZpafFields = 7;
constexpr int kOpafMinFields = 4;
constexpr int kZplaceFields = 4;
constexpr int kZitemFields = 2;
constexpr int kMatAnimFields = 4;
constexpr int kZcmdFields = 3;
constexpr int kSoundProbeFields = 3;
constexpr int kStartFields = 4;

// --weather-set: the heaviest weather state (0 dry, 1 light, 2 heavy)
constexpr i32 kHeaviestWeatherState = 2;

// --mission: how many actions the option names (kActionNames), and the size of the buffer the action word is read into
// (the "%15[a-z]" of its format leaves room for the terminator); --matanim reads its target word into the same size
constexpr i32 kMissionActionCount = 5;
constexpr size_t kWordBufferSize = 16;

// --call OBJECT,CLASS,RANK,METHOD,ARG,T[,PERIOD]: the least and the most comma separated parts
constexpr size_t kScriptCallMinParts = 6;
constexpr size_t kScriptCallMaxParts = 7;

// The default of --dt-jitter's LAST and --seq-done's SEQUENCE: no limit, no sequence
constexpr unsigned kNoLastFrame = ~0u;
constexpr u32 kNoSequence = 0xFFFFFFFFu;

// The bases of strtoul
constexpr int kDecimalBase = 10;
constexpr int kHexadecimalBase = 16;

}  // namespace

int HeadlessOptions::parse(int argc, char** argv, const LyN::BigFile::Library& library) {
    for (int i = 2; i < argc; i++) {
        const std::string option = argv[i];

        // The value of the option: the next argument, or the end of the run when there is none
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", option.c_str());
                std::exit(2);
            }

            return argv[++i];
        };

        if (option == "--wog") {
            const std::string name = value();
            const u32 key = library.keyByName(name + ".wog");
            if (!key) {
                std::fprintf(stderr, "no level state %s\n", name.c_str());
                return 2;
            }

            const auto levelWorlds = LyN::World::worldsToLoad(library, key);
            worlds.insert(worlds.end(), levelWorlds.begin(), levelWorlds.end());
            if (!bootState) {
                bootState = key;
            }
        } else if (option == "--flow") {
            flowLog = true;
        } else if (option == "--survivor-look") {
            survivorLook = true;
        } else if (option == "--survivor-visuals") {
            survivorVisuals = true;
        } else if (option == "--arms") {
            armsLog = true;
        } else if (option == "--seq") {
            seqLog = true;
        } else if (option == "--missions") {
            missionLog = true;
        } else if (option == "--dialogs") {
            dialogLog = true;
        } else if (option == "--scanner") {
            scannerLog = true;
        } else if (option == "--scanner-channels") {
            scannerLog = true;

            scannerChannels = true;
        } else if (option == "--minimap") {
            minimapLog = true;
        } else if (option == "--minimap-lag") {
            minimapLag = true;
        } else if (option == "--music") {
            musicLog = true;
        } else if (option == "--drops") {
            dropLog = true;
        } else if (option == "--ressources") {
            ressLog = true;
        } else if (option == "--videos") {
            videoLog = true;
        } else if (option == "--view") {
            viewLog = true;
        } else if (option == "--water") {
            waterLog = true;
        } else if (option == "--weather") {
            weatherLog = true;
        } else if (option == "--script-methods") {
            scriptMethods = true;
        } else if (option == "--script-classes") {
            scriptClasses = true;
        } else if (option == "--shakes") {
            shakeLog = true;
        } else if (option == "--sound-watch") {
            soundWatch = value();

            withSound = true;
        } else if (option == "--sound-spans") {
            // A comma separated list of sound set names; an empty name between two commas is skipped
            std::string list = value();
            for (size_t from = 0; from <= list.size();) {
                const size_t comma = std::min(list.find(',', from), list.size());
                if (comma > from) {
                    soundSpans.push_back({list.substr(from, comma - from), 0});
                }

                from = comma + 1;
            }

            withSound = true;
        } else if (option == "--particles") {
            particleFilter = value();
        } else if (option == "--splashes") {
            splashLog = true;
        } else if (option == "--weather-set") {
            WeatherSet weatherSet;
            if (std::sscanf(value().c_str(), "%d,%f", &weatherSet.target, &weatherSet.start) != kWeatherSetFields ||
                weatherSet.target < 0 || weatherSet.target > kHeaviestWeatherState) {
                std::fprintf(stderr, "--weather-set needs STATE,T (STATE 0 dry, 1 light, 2 heavy)\n");
                return 2;
            }

            weatherSets.push_back(weatherSet);
        } else if (option == "--subtitles") {
            subtitles = true;
        } else if (option == "--mission") {
            static const char* const kActionNames[] = {"activate", "validate", "silence", "osilence", "reset"};
            char action[kWordBufferSize] = {};
            MissionAct missionAct;

            missionAct.action = -1;
            if (std::sscanf(value().c_str(), "%15[a-z],%d,%d,%f", action, &missionAct.mission, &missionAct.objective,
                            &missionAct.start) == kMissionFields) {
                for (i32 k = 0; k < kMissionActionCount; k++) {
                    if (std::string(action) == kActionNames[k]) {
                        missionAct.action = k;
                    }
                }
            }

            if (missionAct.action < 0) {
                std::fprintf(
                    stderr,
                    "--mission needs ACTION,M,O,T (activate, validate, silence, osilence or reset; e.g. validate,1,1,2)\n");
                return 2;
            }

            missionActs.push_back(missionAct);
        } else if (option == "--custom-bits") {
            const std::string text = value();
            const size_t comma = text.find(',');
            CustomBitsSet customBitsSet;

            if (comma == std::string::npos ||
                std::sscanf(text.c_str() + comma + 1, "%i,%i,%f", reinterpret_cast<i32*>(&customBitsSet.set),
                            reinterpret_cast<i32*>(&customBitsSet.clear), &customBitsSet.start) != kCustomBitsFields) {
                std::fprintf(stderr, "--custom-bits needs NAME,set,clear,T (e.g. GPE_Generator,1,0,2)\n");
                return 2;
            }

            customBitsSet.name = text.substr(0, comma);
            customBits.push_back(customBitsSet);
        } else if (option == "--mdf-active") {
            const std::string text = value();
            const size_t comma = text.find(',');
            MdfActive mdfActive;

            if (comma == std::string::npos ||
                std::sscanf(text.c_str() + comma + 1, "%i,%i,%i,%f", &mdfActive.type, &mdfActive.rank, &mdfActive.on,
                            &mdfActive.start) != kMdfActiveFields) {
                std::fprintf(stderr, "--mdf-active needs OBJECT,CLASS,RANK,ON,T (e.g. 0xADD19835,0x45,1,1,2)\n");
                return 2;
            }

            mdfActive.object = text.substr(0, comma);
            mdfActives.push_back(mdfActive);
        } else if (option == "--zone-pairs") {
            const std::string text = value();
            for (size_t from = 0, to; from <= text.size(); from = to + 1) {
                to = text.find(',', from);
                if (to == std::string::npos) {
                    to = text.size();
                }

                zonePairObjects.push_back(text.substr(from, to - from));
            }
        } else if (option == "--eval-triggers") {
            const std::string text = value();
            const size_t comma = text.find(',');
            EvalTriggers item;

            if (comma == std::string::npos ||
                std::sscanf(text.c_str() + comma + 1, "%f,%f,%d,%d", &item.start, &item.period, &item.execution,
                            &item.sequence) < kEvalTriggersMinFields ||
                item.period <= 0.0f) {
                std::fprintf(stderr, "--eval-triggers needs OBJECT,T,PERIOD[,EXEC[,SEQUENCE]]\n");
                return 2;
            }

            item.object = text.substr(0, comma);
            evalTriggers.push_back(std::move(item));
        } else if (option == "--obj-apply") {
            const std::string text = value();
            const size_t comma = text.find(',');
            ObjectApply item;

            if (comma == std::string::npos ||
                std::sscanf(text.c_str() + comma + 1, "%d,%f", &item.on, &item.start) != kObjectApplyFields) {
                std::fprintf(stderr, "--obj-apply needs OBJECT,ON,T\n");
                return 2;
            }

            item.object = text.substr(0, comma);
            objectApplies.push_back(std::move(item));
        } else if (option == "--area-change") {
            const std::string spec = value();
            const size_t comma = spec.find(',');
            AreaChange change;

            if (comma == std::string::npos ||
                std::sscanf(spec.c_str() + comma + 1, "%i,%f", &change.map, &change.time) != kAreaChangeFields) {
                std::fprintf(stderr, "--area-change needs WOG,MAP_ID,T\n");
                return 2;
            }

            change.state = library.keyByName(spec.substr(0, comma) + ".wog");
            if (!change.state) {
                std::fprintf(stderr, "--area-change: unknown level state\n");
                return 2;
            }

            areaChanges.push_back(change);
        } else if (option == "--console") {
            // FRAME,TEXT: the text is everything after the first comma (a command line can hold commas)
            const std::string spec = value();
            const size_t comma = spec.find(',');
            char* end = nullptr;
            ConsoleLine line;
            line.frame = u32(std::strtoul(spec.c_str(), &end, 10));
            if (comma == std::string::npos || end != spec.c_str() + comma || comma + 1 >= spec.size()) {
                std::fprintf(stderr, "--console needs FRAME,TEXT (e.g. 60,god)\n");
                return 2;
            }

            line.text = spec.substr(comma + 1);
            consoleLines.push_back(std::move(line));
        } else if (option == "--coop-host" || option == "--coop-join") {
            // PORT[,NAME] for the host, ADDRESS:PORT[,NAME] for a guest
            std::string spec = value();
            if (const size_t comma = spec.find(','); comma != std::string::npos) {
                coopName = spec.substr(comma + 1);
                spec.resize(comma);
            }

            if (option == "--coop-join") {
                const size_t colon = spec.rfind(':');
                if (colon == std::string::npos) {
                    std::fprintf(stderr, "--coop-join needs ADDRESS:PORT[,NAME]\n");
                    return 2;
                }

                coopAddress = spec.substr(0, colon);
                spec = spec.substr(colon + 1);
            }

            coopPort = u16(std::strtoul(spec.c_str(), nullptr, kDecimalBase));
            (option == "--coop-host" ? coopHost : coopJoin) = true;
        } else if (option == "--coop-sim") {
            coopSimulation = value();
        } else if (option == "--coop-pace") {
            coopPace = true;
        } else if (option == "--teleport") {
            Teleport teleport;
            if (std::sscanf(value().c_str(), "%f,%f,%f,%f,%f", &teleport.start, &teleport.x, &teleport.y, &teleport.z,
                            &teleport.yaw) != kTeleportFields) {
                std::fprintf(stderr, "--teleport needs T,x,y,z,yawDeg (e.g. 2,46.32,-18.7,1.73,180)\n");
                return 2;
            }

            teleports.push_back(teleport);
        } else if (option == "--input") {
            script = value();
        } else if (option == "--fps") {
            fps = f32(std::atof(value().c_str()));
        } else if (option == "--dt-jitter") {
            unsigned seed = 0, first = 0, last = kNoLastFrame;
            float minimumMs = 0, maximumMs = 0;
            if (std::sscanf(value().c_str(), "%u,%f,%f,%u,%u", &seed, &minimumMs, &maximumMs, &first, &last) <
                kDtJitterMinFields) {
                std::fprintf(stderr, "--dt-jitter needs SEED,MIN_MS,MAX_MS[,FIRST,LAST]\n");
                return 2;
            }

            jitterSeed = seed ? seed : 1;
            jitterMin = minimumMs;
            jitterMax = maximumMs;
            jitterFirst = first;
            jitterLast = last;
        } else if (option == "--no-collision") {
            noCollision = true;
        } else if (option == "--anim") {
            anim = true;
        } else if (option == "--anim-signals") {
            animSignalList = std::atoll(value().c_str());
        } else if (option == "--doors") {
            doors = true;
        } else if (option == "--skin-placement") {
            skinPlacementFilter = value();
        } else if (option == "--nav-actors") {
            navActors = true;
        } else if (option == "--placement") {
            placementFilter = value();
        } else if (option == "--call") {
            const std::string text = value();
            ScriptCall item;
            std::vector<std::string> parts;

            for (size_t from = 0, to; from <= text.size(); from = to + 1) {
                to = text.find(',', from);
                if (to == std::string::npos) {
                    to = text.size();
                }

                parts.push_back(text.substr(from, to - from));
            }

            if (parts.size() < kScriptCallMinParts || parts.size() > kScriptCallMaxParts) {
                std::fprintf(stderr, "--call needs OBJECT,CLASS,RANK,METHOD,ARG,T[,PERIOD]\n");
                return 2;
            }

            item.object = parts[0];
            item.className = parts[1];
            item.rank = std::atoi(parts[2].c_str());
            item.method = parts[3];

            // ARG is the stock's first word, or two words as W0:W1, with an object at +0x28 as ...@OBJECT
            std::string argumentText = parts[4];
            if (const size_t at = argumentText.find('@'); at != std::string::npos) {
                item.stockObject = argumentText.substr(at + 1);
                argumentText.resize(at);
            }

            item.argument = u32(std::strtoul(argumentText.c_str(), nullptr, 0));
            if (const size_t colon = argumentText.find(':'); colon != std::string::npos) {
                item.argument1 = u32(std::strtoul(argumentText.c_str() + colon + 1, nullptr, 0));
            }

            item.start = std::strtof(parts[5].c_str(), nullptr);
            if (parts.size() == kScriptCallMaxParts) {
                item.period = std::strtof(parts[6].c_str(), nullptr);
            }

            scriptCalls.push_back(std::move(item));
        } else if (option == "--object-matrix") {
            objectMatrix = true;
            objectStateFilter = value();
        } else if (option == "--object-transform") {
            objectTransform = true;
            objectStateFilter = value();
        } else if (option == "--object-activity") {
            objectActivity = true;

            objectStateFilter = value();
        } else if (option == "--object-dyn") {
            objectDyn = true;
            objectStateFilter = value();
        } else if (option == "--fauna") {
            faunaFilter = value();
        } else if (option == "--object-state") {
            objectStateFilter = value();
        } else if (option == "--commodes") {
            commodes = true;
        } else if (option == "--loot-callbacks" && i + 1 < argc) {
            lootCallbacksFilter = argv[++i];
        } else if (option == "--gamertag") {
            gamerTag = true;
        } else if (option == "--loot" && i + 1 < argc) {
            loot = true;

            lootFilter = argv[++i];
        } else if (option == "--pickups" && i + 1 < argc) {
            pickups = true;
            pickupFilter = argv[++i];
        } else if (option == "--fields") {
            fields = withSound = true;
        } else if (option == "--sound-sources") {
            soundSources = fields = withSound = true;
        } else if (option == "--sound-voices") {
            soundVoices = fields = withSound = true;
        } else if (option == "--sound-mix") {
            soundMix = fields = withSound = true;  // (the kit that ducks is stepped by the sound world)
        } else if (option == "--sound-buses") {
            soundBuses = withSound = true;
        } else if (option == "--sound-aux") {
            soundAux = fields = withSound = true;  // (the room's reverb comes from the field's scene mix)
        } else if (option == "--zombies") {
            zombies = true;
        } else if (option == "--corpse-attachments") {
            corpseAttachments = true;
        } else if (option == "--corpse-behaviours") {
            corpseBehaviours = true;
        } else if (option == "--corpse-rain") {
            corpseRain = true;
        } else if (option == "--corpses") {
            corpseRows = true;
        } else if (option == "--ragdoll-slots") {
            ragdollSlots = true;
        } else if (option == "--ragdoll-bodies") {
            ragdollSlots = ragdollBodiesToo = true;
        } else if (option == "--outfits") {
            zombies = outfits = true;
        } else if (option == "--zombie") {
            zombies = true;

            zombieFilter = value();
        } else if (option == "--omniscient") {
            omniscientFilter = value();
        } else if (option == "--look") {
            zombies = lookRows = true;
        } else if (option == "--penetration") {
            zombies = penetrationRows = true;
        } else if (option == "--melee") {
            melee = true;
        } else if (option == "--bone-reads") {
            boneReads = true;
        } else if (option == "--gore") {
            gore = true;
        } else if (option == "--motion-support") {
            motionSupportRows = true;

            if (i + 1 < argc && argv[i + 1][0] != '-') {
                motionSupportFilter = argv[++i];
            }
        } else if (option == "--mounted") {
            mountedRows = true;
        } else if (option == "--ladders") {
            ladderRows = true;
        } else if (option == "--c4") {
            c4Rows = true;
        } else if (option == "--mines") {
            mineRows = true;
        } else if (option == "--paf-records") {
            pafRows = true;  // with --mines: the paf listener records each mine has (docs/formats/world.md, loader)
        } else if (option == "--destructibles") {
            destructibleRows = true;
        } else if (option == "--explosions") {
            explosionRows = true;
        } else if (option == "--motion") {
            motionRows = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                motionFilter = argv[++i];
            }

            // `zombie`: the --zombie-filtered zombies' bodies (their puppets')
            if (motionFilter == "zombie") {
                motionZombies = true;
                motionFilter.clear();
            }
        } else if (option == "--give") {
            give = value();
        } else if (option == "--paf") {
            if (std::sscanf(value().c_str(), "%i,%f,%f,%i,%f", reinterpret_cast<int*>(&pafType), &pafDamage, &pafPeriod,
                            &pafF2C, &pafFrom) < kPafMinFields ||
                !(0.0f < pafPeriod)) {
                std::fprintf(stderr, "--paf needs type,damage,period[,f2C[,fromDegrees]] (e.g. 0x1008001,20,2)\n");
                return 2;
            }

            melee = true;
        } else if (option == "--paf-count") {
            pafCount = u32(std::strtoul(value().c_str(), nullptr, 0));
        } else if (option == "--ray" || option == "--ray-eye") {
            // A probe ray after a frame: --ray F,ox,oy,oz,dx,dy,dz[,mask,max] (a segment) or
            // --ray-eye F,length[,mask,max] (from the view's eye along it)
            Probe probe;
            probe.eye = option == "--ray-eye";
            const std::string text = value();
            int fieldCount = probe.eye ? std::sscanf(text.c_str(), "%u,%f,%i,%i", &probe.frame, &probe.length,
                                                     &probe.mask, &probe.max)
                                       : std::sscanf(text.c_str(), "%u,%f,%f,%f,%f,%f,%f,%i,%i", &probe.frame,
                                                     &probe.origin.x, &probe.origin.y, &probe.origin.z, &probe.delta.x,
                                                     &probe.delta.y, &probe.delta.z, &probe.mask, &probe.max);

            if (fieldCount < (probe.eye ? kRayEyeMinFields : kRaySegmentMinFields)) {
                std::fprintf(stderr, "--ray needs F,ox,oy,oz,dx,dy,dz[,mask,max]; --ray-eye F,length[,mask,max]\n");
                return 2;
            }

            probes.push_back(probe);
        } else if (option == "--zpaf") {
            ZPaf zpaf;
            if (std::sscanf(value().c_str(), "%i,%f,%i,%i,%f,%f,%i", reinterpret_cast<int*>(&zpaf.type), &zpaf.damage,
                            &zpaf.weapon, &zpaf.part, &zpaf.start, &zpaf.period, &zpaf.count) != kZpafFields ||
                zpaf.count < 1) {
                std::fprintf(
                    stderr,
                    "--zpaf needs type,damage,weaponType,part,start,period,count (e.g. 0x100032,65,6,6,3,0.5,4)\n");
                return 2;
            }

            zpafs.push_back(zpaf);
            melee = true;
        } else if (option == "--zreset") {
            zresets.push_back(f32(std::atof(value().c_str())));
        } else if (option == "--opaf") {
            const std::string text = value();
            const size_t comma = text.find(',');
            OPaf opaf;

            if (comma == std::string::npos ||
                std::sscanf(text.c_str() + comma + 1, "%i,%f,%i,%f,%i", reinterpret_cast<int*>(&opaf.type),
                            &opaf.damage, &opaf.weapon, &opaf.start, &opaf.part) < kOpafMinFields) {
                std::fprintf(
                    stderr, "--opaf needs NAME,type,damage,weaponType,start (e.g. PFB_GPE_GazTank.obj,0x101,77,1,2)\n");
                return 2;
            }

            opaf.name = text.substr(0, comma);
            opafs.push_back(opaf);
            melee = true;
        } else if (option == "--zplace") {
            const std::string text = value();
            const size_t comma = text.find(',');
            ZPlace placement;

            if (comma == std::string::npos ||
                std::sscanf(text.c_str() + comma + 1, "%f,%f,%f,%f", &placement.pos.x, &placement.pos.y,
                            &placement.pos.z, &placement.yaw) != kZplaceFields) {
                std::fprintf(stderr, "--zplace needs name,x,y,z,yawDeg (e.g. Roaming_01,3.99,1.2,55.5,90)\n");
                return 2;
            }

            placement.name = text.substr(0, comma);
            zplaces.push_back(placement);
            zombies = true;
        } else if (option == "--zapply") {
            zapplies.push_back(value());
            zombies = true;
        } else if (option == "--zevolved") {
            zevolved.push_back(value());
            zombies = true;
        } else if (option == "--zroam") {
            const std::string text = value();
            const size_t comma = text.find(',');
            ZRoam roam;

            if (comma == std::string::npos || std::sscanf(text.c_str() + comma + 1, "%f", &roam.radius) != 1) {
                std::fprintf(stderr, "--zroam needs name,radius (e.g. SPW_ZombieAScanner,0)\n");
                return 2;
            }

            roam.name = text.substr(0, comma);
            zroams.push_back(roam);
            zombies = true;
        } else if (option == "--zitem") {
            const std::string text = value();
            const size_t comma = text.find(',');
            ZItem zitem;

            if (comma == std::string::npos ||
                std::sscanf(text.c_str() + comma + 1, "%i,%i", &zitem.type, &zitem.count) != kZitemFields) {
                std::fprintf(stderr, "--zitem needs name,type,count (e.g. AscShaft_A1_4,101,3)\n");
                return 2;
            }

            zitem.name = text.substr(0, comma);
            zitems.push_back(zitem);
            zombies = true;
        } else if (option == "--matanim") {
            char target[kWordBufferSize] = {};
            MatAnimSwitch matSwitch;
            if (std::sscanf(value().c_str(), "%15[a-z],%i,%i,%f", target, &matSwitch.channel, &matSwitch.on,
                            &matSwitch.start) != kMatAnimFields ||
                (std::string(target) != "zombie" && std::string(target) != "weapon" && std::string(target) != "arms")) {
                std::fprintf(
                    stderr,
                    "--matanim needs target,channel,on,start (target zombie, weapon or arms; e.g. zombie,0xB,1,2)\n");
                return 2;
            }

            // The target the animation switch drives: 0 the zombie, 1 the weapon, 2 the arms (kept as a nested ternary:
            // an if/else chain compiles to other code, checked with cleanup_asm_compare.py)
            matSwitch.target = std::string(target) == "zombie" ? 0 : std::string(target) == "weapon" ? 1 : 2;
            matSwitches.push_back(matSwitch);
        } else if (option == "--zcmd") {
            // t:id,value entries separated by ';' (t in seconds)
            const std::string list = value();
            size_t at = 0;
            while (at < list.size()) {
                const size_t end = std::min(list.find(';', at), list.size());
                RagdollCommand command;
                if (std::sscanf(list.substr(at, end - at).c_str(), "%f:%i,%f", &command.start, &command.id,
                                &command.value) != kZcmdFields) {
                    std::fprintf(stderr,
                                 "--zcmd needs t:id,value entries separated by ';' (e.g. 2:0x32,0;2:0x33,1.5)\n");
                    return 2;
                }

                zcmds.push_back(command);
                at = end + 1;
            }
        } else if (option == "--local-second") {
            localSecond = std::atoi(value().c_str());
        } else if (option == "--crit-roll") {
            critRoll = true;
        } else if (option == "--profile") {
            profile = value();
        } else if (option == "--continue") {
            continueSlot = std::atoi(value().c_str());
        } else if (option == "--survival") {
            survival = true;
        } else if (option == "--chicken") {
            chicken = true;
        } else if (option == "--opening") {
            opening = true;
        } else if (option == "--generator") {
            generator = true;
        } else if (option == "--seq-done") {
            const std::string text = value();

            const size_t comma = text.find(',');
            if (comma == std::string::npos || !std::atoi(text.c_str())) {
                std::fprintf(stderr, "--seq-done needs MAP,OBJECT[,SEQUENCE]\n");
                return 2;
            }

            std::string name = text.substr(comma + 1);
            u32 sequence = kNoSequence;
            if (const size_t second = name.find(','); second != std::string::npos) {
                sequence = u32(std::strtoul(name.c_str() + second + 1, nullptr, kDecimalBase));
                name.resize(second);
            }

            sequencersDone.emplace_back(std::atoi(text.c_str()), std::move(name), sequence);
        } else if (option == "--bed-use") {
            const std::string spec = value();
            const size_t comma = spec.find(',');
            BedUse bedUse;

            if (comma == std::string::npos || std::sscanf(spec.c_str() + comma + 1, "%f", &bedUse.start) != 1) {
                std::fprintf(stderr, "--bed-use needs NAME,T\n");
                return 2;
            }

            bedUse.name = spec.substr(0, comma);
            bedUses.push_back(std::move(bedUse));
        } else if (option == "--loot-zombie") {
            zombieLootTimes.push_back(std::strtof(value().c_str(), nullptr));
        } else if (option == "--surface") {
            surfaceLog = true;
        } else if (option == "--inventory") {
            inventoryLog = true;
        } else if (option == "--mouse") {
            mouseLog = true;
        } else if (option == "--mouse-zones") {
            mouseLog = mouseZones = true;
        } else if (option == "--displays") {
            displaysLog = true;
        } else if (option == "--fire-players") {
            firePlayersLog = true;
        } else if (option == "--score") {
            scoreLog = true;
        } else if (option == "--drc") {
            drcLog = true;
        } else if (option == "--drc-level") {
            ItemGive levelEntry;

            std::sscanf(value().c_str(), "%d,%u", &levelEntry.type, &levelEntry.frame);
            drcLevels.push_back(levelEntry);
        } else if (option == "--shortcut") {
            ItemGive shortcut;
            std::sscanf(value().c_str(), "%d,%u", &shortcut.type, &shortcut.frame);
            shortcuts.push_back(shortcut);
        } else if (option == "--macro-map") {
            macroMapLog = true;
        } else if (option == "--cctv") {
            cctvLog = true;
        } else if (option == "--workbench") {
            workbenchName = value();
        } else if (option == "--give-item") {
            ItemGive itemGive;
            std::sscanf(value().c_str(), "%d,%d,%u,%d", &itemGive.type, &itemGive.count, &itemGive.frame,
                        &itemGive.countMax);

            itemGives.push_back(itemGive);
        } else if (option == "--render-params-blend") {
            renderParamsBlend = u32(std::strtoul(value().c_str(), nullptr, 0));
            renderParamsLog = true;
        } else if (option == "--render-params") {
            renderParamsLog = true;
        } else if (option == "--interact") {
            interact = true;
        } else if (option == "--reports") {
            reports = true;
        } else if (option == "--player-zombie") {
            playerZombieRows = true;
        } else if (option == "--hud") {
            hud = true;
        } else if (option == "--debug-text") {
            debugTextLog = true;
        } else if (option == "--rumble") {
            rumble = true;
        } else if (option == "--assist") {
            assist = true;
        } else if (option == "--cinematic-locks") {
            cinematicLog = true;
        } else if (option == "--torch") {
            torch = true;
        } else if (option == "--lights") {
            lights = true;
        } else if (option == "--torch-full") {
            torchFull = true;
        } else if (option == "--kit-triggers") {
            kitTriggers = true;
        } else if (option == "--check-aim-snap") {
            aimSnapGolden = value();
        } else if (option == "--crt-rand") {
            // The first N draws of the game thread's C runtime rand() the gamecode shares with the
            // engine (Gear/Math/Random.h; tools/check_crt_rand.py), then exit
            const int count = std::atoi(value().c_str());

            for (int draw = 0; draw < count; draw++) {
                std::printf("crt-rand %d %d\n", draw, Gear::crtRand().next());
            }

            return 0;
        } else if (option == "--sound") {
            withSound = true;
        } else if (option == "--sound-keyed") {
            soundKeyed = withSound = true;
        } else if (option == "--sound-filters") {
            soundFilters = withSound = true;
        } else if (option == "--sound-mute") {
            soundMute = withSound = true;
        } else if (option == "--sound-wav") {
            soundWav = value();
            withSound = true;
        } else if (option == "--sound-probe") {
            const std::string spec = value();
            const size_t comma = spec.find(',');
            if (comma == std::string::npos ||
                std::sscanf(spec.c_str() + comma + 1, "%f,%f,%f", &soundProbePosition.x, &soundProbePosition.y,
                            &soundProbePosition.z) != kSoundProbeFields) {
                std::fprintf(stderr, "--sound-probe needs SET,x,y,z\n");
                return 2;
            }

            soundProbeSet = spec.substr(0, comma);
            withSound = true;
        } else if (option == "--sound-probe-every") {
            soundProbeEvery = std::max(1, std::atoi(value().c_str()));
        } else if (option == "--breath") {
            breath = withSound = true;
        } else if (option == "--switches") {
            switches = withSound = true;
        } else if (option == "--start") {
            if (std::sscanf(value().c_str(), "%f,%f,%f,%f", &startX, &startY, &startZ, &startYaw) != kStartFields) {
                std::fprintf(stderr, "--start needs x,y,z,yawDeg\n");
                return 2;
            }

            haveStart = true;
        } else if (option == "--front-end-probe") {
            frontEndProbe = true;
        } else if (option == "--front-end-opening-probe") {
            frontEndProbe = frontEndOpeningProbe = true;
            frontEndFrames = kFrontEndOpeningProbeFrames;
        } else if (option == "--front-end-options-probe") {
            frontEndProbe = true;
            frontEndOptionsProbe = true;
        } else if (option == "--front-end-remap-probe") {
            frontEndProbe = true;
            frontEndRemapProbe = true;
        } else if (option == "--front-end-idle-probe") {
            frontEndProbe = true;
            frontEndIdleProbe = true;
            frontEndFrames = kFrontEndIdleProbeFrames;
        } else if (option == "--front-end-mouse-probe") {
            frontEndProbe = true;

            frontEndMouseProbe = true;
        } else if (option == "--front-end-skip-probe") {
            frontEndProbe = true;
            frontEndSkipProbe = true;
            frontEndFrames = kFrontEndSkipProbeFrames;
        } else if (option == "--front-end-input") {
            frontEndProbe = true;
            frontEndInput = value();
        } else if (option == "--front-end-frames") {
            frontEndFrames = std::max(1, std::atoi(value().c_str()));
        } else if (option == "--front-end-view") {
            frontEndViewEvery = u32(std::max(1, std::atoi(value().c_str())));
        } else if (option == "--every") {
            every = std::max(1, std::atoi(value().c_str()));
        } else {
            // Not an option: a world key in hex
            worlds.push_back(u32(std::strtoul(option.c_str(), nullptr, kHexadecimalBase)));
        }
    }

    return -1;
}

}  // namespace Host::Tools
