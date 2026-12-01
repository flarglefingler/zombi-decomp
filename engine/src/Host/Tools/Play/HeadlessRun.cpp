// ZOMBI --headless: the setup of a run, its frame loop and what it writes at the end (HeadlessRun::execute). It makes
// the library, the continue slot's level state, the scene and its collision, the player session and the sound system,
// sets the test fixtures the options ask for (--start, --profile, --zplace, ...), runs the session to the play, then
// runs the script's frames, calling afterFrame (HeadlessFrame.cpp) after each, and writes the --sound-wav file. What
// each check prints is a member function of HeadlessRun (HeadlessRun.h), in the Headless*.cpp file of its command.
// Specified in docs/engine.md (the headless tool, Direct starts).
// Was: the old headlessMain (HeadlessOptions holds its option loop).
#include "Tools/Play/HeadlessRun.h"

#include <chrono>
#include <thread>

#include "Network/CoopSession.h"

namespace Host::Tools {

namespace {

// The clock --coop-pace paces the frames against
using Pace = std::chrono::steady_clock::time_point;

// The version of the profile's data file, as the front end's continue path reads it (SaveManager::continueLoad)
constexpr u32 kProfileDataFileVersion = 2;

// --start's yaw is given in degrees
constexpr f32 kRadiansPerDegree = 0.017453292f;

// The GamePad's movies are FIRe's players 1, 2, 5 and 7 (the applications' screens, docs/formats/fire.md 3)
constexpr u32 kFirePlayerGamePadFirst = 1;
constexpr u32 kFirePlayerGamePadSecond = 2;
constexpr u32 kFirePlayerGamePadThird = 5;
constexpr u32 kFirePlayerGamePadFourth = 7;

// The frame time jitter (--jitter): one xorshift32 draw a frame becomes a time between the switch's two times by its
// low 16 bits, in milliseconds
constexpr u32 kJitterDrawMask = 0xFFFFu;
constexpr f32 kJitterDrawRange = 65535.0f;
constexpr f32 kMillisecondsToSeconds = 0.001f;

// The WAV file --sound-wav writes (44-byte header, then 16-bit stereo samples)
constexpr u32 kWavSizeBeforeData = 36;  // the RIFF size without the 8 bytes of "RIFF" and its size field
constexpr u32 kWavFormatChunkSize = 16;
constexpr u16 kWavFormatPcm = 1;
constexpr u16 kWavChannels = 2;
constexpr u16 kWavBytesPerFrame = 4;  // two channels of 16-bit samples
constexpr u16 kWavBitsPerSample = 16;

}  // namespace

// The co-op session of --coop-host / --coop-join: started, its port printed, and waited for until a peer is in (the
// host) or the join is answered (a guest); 0, or the exit status of a failure
int HeadlessRun::coopStart(std::unique_ptr<Host::Network::CoopSession>& coop) {
    constexpr double kWaitSeconds = 60.0;
    constexpr double kStepMilliseconds = 1000.0 / 60.0;

    Host::Network::CoopOptions options;
    options.host = coopHost;

    // The host's package is its save as it stands on disk (--continue N: "joining happens at a save")
    LyN::SaveGame::SaveImplementation saveFiles;
    if (coopHost && continueSlot >= 0) {
        if (!saveFiles.read(("ZombiU_data_" + std::to_string(continueSlot)).c_str(), options.package,
                            kProfileDataFileVersion)) {
            std::fprintf(stderr, "co-op: slot %d is missing or invalid\n", continueSlot);
            return 2;
        }
    }

    options.port = coopPort;
    options.address = coopAddress;
    options.playerName = coopName;
    if (!coopSimulation.empty()) {
        std::string error;
        options.simulate = Host::Network::parseSimulatedLinkConfig(coopSimulation, options.simulation, &error);
        if (!options.simulate) {
            std::fprintf(stderr, "--coop-sim: %s\n", error.c_str());
            return 2;
        }
    }

    std::string error;
    coop = Host::Network::CoopSession::start(options, &error);
    if (!coop) {
        std::fprintf(stderr, "co-op: %s\n", error.c_str());
        return 2;
    }

    if (coopHost) std::printf("coop listening port=%u\n", unsigned(coop->listeningPort()));
    std::fflush(stdout);
    Host::Tools::PlayerSession::coopSessionSet(coop.get());

    const auto begin = std::chrono::steady_clock::now();
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < kWaitSeconds) {
        coop->update(kStepMilliseconds);
        for (const std::string& notice : coop->notices()) std::printf("coop %s\n", notice.c_str());
        coop->clearNotices();
        if (coop->refused()) return 2;
        if (coopHost ? coop->peerCount() > 0 : coop->joined() && coop->packageReady()) {
            std::printf("coop session up: player %u, %d other(s)\n", unsigned(coop->localPlayerId()),
                        coop->peerCount());

            // A guest plays the host's campaign from its own copy of the host's save, in a slot of its own
            if (coopJoin && !coop->package().empty()) {
                if (!saveFiles.write(("ZombiU_data_" + std::to_string(coop::kGuestSaveSlot)).c_str(),
                                     coop->package().data(), u32(coop->package().size()), kProfileDataFileVersion)) {
                    std::fprintf(stderr, "co-op: the guest's copy of the save could not be written\n");
                    return 2;
                }

                continueSlot = int(coop::kGuestSaveSlot);
                std::printf("coop guest continues the host's save in slot %d\n", continueSlot);
            }

            std::fflush(stdout);
            return 0;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    std::fprintf(stderr, "co-op: nobody joined within %.0f s\n", kWaitSeconds);

    return 2;
}

int HeadlessRun::execute(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(
            stderr,
            "usage: ZOMBI --headless [<Data dir>] [--wog <level state> | world keys] [--input <script>] "
            "[--fps 60] [--every N] [--start x,y,z,yawDeg] [--no-collision] [--torch] [--sound] [--breath] "
            "[--anim] [--fields] [--sound-sources] [--interact] [--reports] [--player-zombie] [--doors] [--commodes] "
            "[--zombies] [--zombie NAME] [--zreset S] [--omniscient NAME] [--crit-roll] [--look] [--hud] [--melee] "
            "[--paf type,damage,period] [--give NAME[,clip,reserve]] [--gore]\n");

        return 2;
    }

    LyN::BigFile::Library library(argv[1]);
    library_ = &library;
    if (const int status = parse(argc, argv, library); status >= 0) return status;

    // A co-op session (ours, --coop-host / --coop-join): started and waited for (the handshake, and a guest's copy of the
    // host's save) before anything is loaded; the player session's registry hands it to the gamecode
    std::unique_ptr<Host::Network::CoopSession> coop;
    if (coopHost || coopJoin) {
        if (const int status = coopStart(coop); status != 0) return status;
    }

    // A continue is selected before the world load. The front end's continue path reads the
    // profile's saved WOG (0x101BE4F0, PlayerState.loadedWog) to choose that level state.
    if (continueSlot >= 0 && !bootState) {
        LyN::SaveGame::SaveImplementation saveFiles;
        std::vector<u8> payload;
        if (!saveFiles.read(("ZombiU_data_" + std::to_string(continueSlot)).c_str(), payload,
                            kProfileDataFileVersion)) {
            std::fprintf(stderr, "--continue: slot %d is missing or invalid\n", continueSlot);
            return 2;
        }

        try {
            const auto root = reflx::decodeNode(payload);
            const reflx::View profile({}, &root, {}, nullptr);
            bootState = profile.structField("player").structField("state").keyField("loadedWog").value_or(0);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "--continue: %s\n", error.what());
            return 2;
        }

        if (!bootState) {
            std::fprintf(stderr, "--continue: slot %d has no resume level\n", continueSlot);
            return 2;
        }

        worlds = LyN::World::worldsToLoad(library, bootState);
    }

    // The level's collision objects, which the player's DYN walks on (--no-collision: none)
    LyN::K3D::Assets assets(library);
    const LyN::K3D::Scene scene = LyN::K3D::buildScene(assets, worlds);
    LyN::CollisionObject::World collision = LyN::CollisionObject::buildWorld(library, scene.collisionObjects);

    // Keep the borrowed sound interfaces alive through the session's object
    // teardown: Entity::puppetRelease (0x1025C270) stops sounds through
    // 0x10274490 / 0x10274FB0 while Objects::flush runs.
    std::unique_ptr<LyN::Sound::System> sound;
    std::unique_ptr<LyN::Sound::SoundWorld> soundWorld;
    sound_ = &sound;
    soundWorld_ = &soundWorld;
    Host::Tools::PlayerSession player(library, noCollision ? nullptr : &collision, true);
    player_ = &player;

    // The developer console (--console's lines, the ` key of the input script): ours, off without ZD_CONSOLE
    if (!consoleLines.empty() && !console_.enabled()) {
        std::fprintf(stderr, "--console needs ZD_CONSOLE=1 (the developer console is off without it)\n");
        return 2;
    }

    console_.attach({[&player] { return &player; }, &library});
    console_.setMirror([this](const std::string& line) { std::printf("%6u console %s\n", frame, line.c_str()); });

    if (kitTriggers) return Host::Tools::kitTriggerCensus(library, player);
    if (!aimSnapGolden.empty()) return Host::Tools::aimSnapCheck(player, aimSnapGolden);
    player.setDeterministicRun(true);
    player.setSectors(&scene.sectors);
    player.setLevelRenderParams(scene.renderParams);
    player.setLevelObjects(&scene.aiObjects, &scene.placedObjects, &scene.zoneObjects, &scene.autoEventObjects);
    player.loadNavigation(worlds);
    player.setLevelMotion(library, scene.motionObjects);
    if (scriptMethods) {
        // What tools/level_scripts.py --methods --registered compares the data's calls with
        std::vector<std::string> lines;
        for (const auto& [classHash, methods] : player.objects().classes().methods())
            for (const auto& [methodHash, method] : methods)
                lines.push_back(Gear::format("script method %08X %08X %s", classHash, methodHash, method->name));
        std::sort(lines.begin(), lines.end());
        for (const std::string& line : lines) std::printf("%s\n", line.c_str());

        return 0;
    }

    if (scriptClasses) {
        // What tools/level_scripts.py --classes compares the data's AI classes with
        std::vector<std::string> lines;
        for (const auto& [classHash, name] : player.objects().classes().classNames())
            lines.push_back(Gear::format("script class %08X %s", classHash, name.c_str()));
        std::sort(lines.begin(), lines.end());
        for (const std::string& line : lines) std::printf("%s\n", line.c_str());

        return 0;
    }

    // --music alone plays the sounds without printing the gamecode's (their Material column reads a
    // switch by an owner's address, which a run can reuse)
    soundStarts = withSound;

    withSound = withSound || musicLog;

    // --sound: the gamecode's sounds play in a sound system without a device (the torch's On / Off)
    if (withSound) {
        sound = std::make_unique<LyN::Sound::System>(library, argv[1], false);
        sound->setPropagationInterfaces(&player.physics(), &player.navigation());
        player.setSound(sound.get());
    }

    // --fields: the level's sound world, whose binds the doors open and close
    if (fields || musicLog) {
        soundWorld = std::make_unique<LyN::Sound::SoundWorld>(*sound, scene);
        player.setSoundWorld(soundWorld.get());
    }

    // The loader commit keeps sound players for retained objects and stops the
    // dropped worlds' players (0x610FD0 -> 0x60EC90 -> 0x6311A0).
    player.setLevelChanged([&](const LyN::K3D::Scene& newScene, LyN::CollisionObject::World&) {
        if (!soundWorld) return;
        auto next = std::make_unique<LyN::Sound::SoundWorld>(*sound, newScene);
        next->takeRetainedFrom(*soundWorld);
        soundWorld = std::move(next);
        soundWorld->activate();
        player.setSoundWorld(soundWorld.get());
    });

    player.setLocalSecond(localSecond);
    if (critRoll) player.criticalRollForce(true);

    // getTimer from the engine's clock, so the movies' tweens repeat (docs/deviations.md T33)
    player.fireUseEngineClock(true);
    const f32 dt = 1.0f / fps;
    dt_ = dt;
    if (frontEndProbe) return frontEndProbeRun();

    if (rumble)
        player.setPadRumbleOutput([&](i32 pad, u16 low, u16 high, u32 ms) {
            std::printf("%6u %7.3f rumble pad %d low %u high %u duration_ms %u\n", hudFrame, hudFrame * dt, pad, low,
                        high, ms);
        });

    // The GamePad's movies (FIRe's players 1, 2, 5 and 7: the applications' screens, docs/formats/
    // fire.md 3): an event repeated as that event was last sent to the same player isn't printed
    // again (the inventory's screen sends setSlotPositionEvent and displayItemInfoEvent every frame)
    auto gamePadMovie = [](u32 firePlayer) {
        return firePlayer == kFirePlayerGamePadFirst || firePlayer == kFirePlayerGamePadSecond ||
               firePlayer == kFirePlayerGamePadThird || firePlayer == kFirePlayerGamePadFourth;
    };

    std::map<std::string, std::string> gamePadLast;
    if (hud)
        player.setFireEventLog(
            [&](u32 firePlayer, const std::string& name, const std::vector<std::string>& args, bool sent) {
                std::string list;
                for (const std::string& arg : args) list += (list.empty() ? "\"" : ", \"") + arg + "\"";

                if (gamePadMovie(firePlayer)) {
                    const std::string key = std::to_string(firePlayer) + " " + name;
                    auto last = gamePadLast.find(key);
                    if (last != gamePadLast.end() && last->second == list) return;
                    gamePadLast[key] = list;
                }

                std::printf("%6u %7.3f hud %u %s(%s)%s\n", hudFrame, hudFrame * dt, firePlayer, name.c_str(),
                            list.c_str(), sent ? "" : " no movie");
            });

    // --hud: the movie elements' properties the gamecode sets, each when its value (or whether FIRe
    // took it) changes ("frame time hud player element.property = value", "refused" when it didn't)
    std::map<std::string, std::string> elementLast;
    if (hud)
        player.setFireElementLog([&](u32 firePlayer, const std::string& element, const std::string& property,
                                     const std::string& value, bool taken) {
            const std::string key = std::to_string(firePlayer) + " " + element + " " + property;
            const std::string shown = value + (taken ? "" : " refused");
            auto last = elementLast.find(key);

            if (last != elementLast.end() && last->second == shown) return;
            elementLast[key] = shown;
            std::printf("%6u %7.3f hud %u %s.%s = %s\n", hudFrame, hudFrame * dt, firePlayer, element.c_str(),
                        property.c_str(), shown.c_str());
        });

    // The logs off before their maps go: the session's teardown frees the gamecode's HUD elements,
    // whose removal hides their clips (fire::Interface::movieElementRemove) through the log
    struct FireLogsOff {
        Host::Tools::PlayerSession& session;
        ~FireLogsOff() {
            session.setFireEventLog({});
            session.setFireElementLog({});
        }
    } fireLogsOff{player};


    // The level state the boot loaded (a world list: its first world, [I] the boot's .wol)
    u32 levelState = bootState;
    if (!levelState && !worlds.empty()) levelState = worlds.front();
    player.setLevelState(levelState, worlds);
    std::optional<Gear::Mat4> start;
    if (haveStart) {
        // --start: the feet at the point, the sight (Y) at the yaw, Z up (the test switch: the game
        // flow's start places the player there)
        const f32 cosYaw = std::cos(startYaw * kRadiansPerDegree);
        const f32 sinYaw = std::sin(startYaw * kRadiansPerDegree);
        Gear::Mat4 startMatrix = Gear::Mat4::identity();
        const Gear::Vec3 axes[3] = {{sinYaw, -cosYaw, 0}, {cosYaw, sinYaw, 0}, {0, 0, 1}};

        for (int column = 0; column < 3; column++) {
            startMatrix.at(0, column) = axes[column].x;
            startMatrix.at(1, column) = axes[column].y;
            startMatrix.at(2, column) = axes[column].z;
        }

        startMatrix.at(0, 3) = startX;
        startMatrix.at(1, 3) = startY;
        startMatrix.at(2, 3) = startZ;
        start = startMatrix;
    }


    // The direct-start fixture (docs/engine.md, Direct starts)
    const bool pastOpening = !opening && continueSlot < 0;
    if (pastOpening) player.openingDoneSet();
    if (pastOpening && generator) player.generatorDoneSet();
    if (pastOpening)
        for (const auto& [map, name, sequence] : sequencersDone) player.sequencerDoneSet(map, name, sequence);
    if (continueSlot >= 0) player.saveContinueSet(u32(continueSlot));
    player.startSession(start ? &*start : nullptr);
    if (continueSlot >= 0 && player.saveContinueSucceeded()) {
        std::printf("save: continued slot %d\n", continueSlot);
    }

    // --subtitles: the option as the options menu's item 7 sets it (a test switch)
    if (subtitles && !player.subtitlesShow(true)) std::fprintf(stderr, "--subtitles: no universe\n");

    // --profile: the save's state the spawn loads into the inventory
    if (!profile.empty() && !player.inventoryProfile(library, profile)) {
        std::fprintf(stderr, "--profile: %s isn't rebirth or new\n", profile.c_str());
        return 2;
    }

    if (survival) player.testSurvivalSet(true);
    if (chicken) player.testChickenSet(true);

    // Again after the profile fixtures, which make the new profile again
    if (pastOpening) player.openingDone();

    // The profile's difficulty is printed when it isn't Normal (--chicken, a continued Chicken game)
    if (bool easy = false, survivor = false; player.difficultyGet(&easy, &survivor) && easy)
        std::printf("save: difficulty Chicken (easyMode)\n");

    // --zplace: the spawners moved before the session's first frame (a test switch)
    for (const ZPlace& place : zplaces)
        std::printf("zplace %s at %.3f,%.3f,%.3f yaw %.1f: %d spawner(s)\n", place.name.c_str(), place.pos.x,
                    place.pos.y, place.pos.z, place.yaw,
                    player.spawnerPlace(library, place.name, place.pos, place.yaw));

    // --zevolved: the spawners' next zombie evolved, and --zapply: the spawners started as a script would,
    // before the session's first frame (test switches)
    for (const std::string& name : zevolved)
        std::printf("zevolved %s: %d spawner(s)\n", name.c_str(), player.spawnerEvolved(library, name));
    for (const ZRoam& roam : zroams)
        std::printf("zroam %s %.2f: %d spawner(s)\n", roam.name.c_str(), double(roam.radius),
                    player.spawnerRoamingRadius(library, roam.name, roam.radius));
    for (const ZItem& item : zitems)
        std::printf("zitem %s %d x%d: %d spawner(s)\n", item.name.c_str(), item.type, item.count,
                    player.spawnerItem(library, item.name, item.type, item.count));
    for (const std::string& name : zapplies)
        std::printf("zapply %s: %d spawner(s)\n", name.c_str(), player.spawnerApply(library, name));

    // --workbench: the bench object whose workbench state the check prints (0: none asked)
    workbenchKey = workbenchName.empty() ? 0 : library.keyByName(workbenchName + ".obj");

    steps = Host::Tools::loadInputScript(script);
    Pace coopPaceStart{};

    // speed: the DYN's speed after the frame. The mv columns are what the view saw this frame:
    // the feet's horizontal move per second, along the camera's right (mvLat) and view (mvFwd)
    // axes, and its direction from the view (mvDeg, positive to the right).
    std::printf("%6s %7s %3s %4s %7s %8s %8s %8s %8s %8s %8s %8s %7s %7s %6s %6s %7s %7s %7s %7s %7s %3s %6s %6s "
                "%6s\n",
                "frame", "t", "beh", "gait", "speed", "feet.x", "feet.y", "feet.z", "eye.x", "eye.y", "eye.z", "eyeH",
                "yaw", "pitch", "stam", "fov", "roll", "mv", "mvLat", "mvFwd", "mvDeg", "gnd", "gt", "air", "land");

    // --sound: the audio of a frame, at the mixer's rate (stereo)
    mixFrames = sound ? u32(std::lround(f32(sound->outputRate()) * dt)) : 0;
    soundProbeKey = soundProbeSet.empty() ? 0 : library.keyByName(soundProbeSet);

    if (!soundProbeSet.empty() && !soundProbeKey && soundProbeSet.find('.') == std::string::npos)
        soundProbeKey = library.keyByName(soundProbeSet + ".set");
    if (!soundProbeSet.empty() && !soundProbeKey) {
        std::fprintf(stderr, "no sound probe set %s\n", soundProbeSet.c_str());
        return 2;
    }


    // --paf: a paf to the player every period (the first a period in), before the frame
    pafEvery = pafPeriod > 0.0f ? std::max(1u, u32(std::lround(pafPeriod / dt))) : 0;


    // The session until play (Tools/Play/PlayerSession.h): the logs of its frames at frame 0 (--flow's
    // numbered from the boot, B1...), then the play from frame 0
    player.runToPlay(dt, [&](u32 bootFrame) {
        printBoot(bootFrame);
        if (bootFrame > 0) afterFrame(0, false);
    });

    if (torchFull) player.torchFull();
    if (flowLog)
        std::printf("%6d flow in state %#x after %u frames\n", 0, u32(player.flowState()), player.startFrames());

    // --give: a weapon given to the player at the play's start (a tools' stand-in for the pickup)
    if (!give.empty()) {
        if (!player.weaponGive(library, give)) {
            std::fprintf(stderr, "--give: %s isn't a weapon entity\n", give.c_str());
            return 2;
        }
    }

    if (minimapLag) minimapLagStart();

    lastFeet = feetOf();
    print(frame);
    survivorLookCheck(frame);
    survivorVisualsCheck(frame);
    if (zombies) zombiesCheck(frame);
    for (const Host::Tools::InputStep& step : steps) {
        for (u32 i = 0; i < step.frames; i++) {
            hudFrame = frame + 1;
            scriptedActions();

            Gear::perf::frameBegin();
            const auto frameStart = Gear::perf::Clock::now();
            f32 frameDt = dt;
            if (jitterSeed && frame >= jitterFirst && frame <= jitterLast) {
                // xorshift32: one draw a frame between the switch's two times
                jitterSeed ^= jitterSeed << 13;
                jitterSeed ^= jitterSeed >> 17;
                jitterSeed ^= jitterSeed << 5;
                frameDt = (jitterMin + (jitterMax - jitterMin) * f32(jitterSeed & kJitterDrawMask) / kJitterDrawRange) *
                          kMillisecondsToSeconds;
            }

            // The developer console: its lines before the frame, then its keys; while it holds the keyboard the game gets
            // an empty input (the window's connected state kept)
            const LyN::Input::Input* gameInput = &step.input;
            LyN::Input::Input consoleHeld;
            if (console_.enabled()) {
                for (const ConsoleLine& line : consoleLines)
                    if (line.frame == frame) console_.run(line.text);
                if (console_.frame(frameDt, {step.input.vk.data(), {}, false})) {
                    consoleHeld.windowActive = step.input.windowActive;
                    gameInput = &consoleHeld;
                }
            }

            player.frame(frameDt, *gameInput);
            Gear::perf::frameEnd(
                std::chrono::duration<double, std::milli>(Gear::perf::Clock::now() - frameStart).count());
            frame++;
            afterFrame(frame, true);

            // --coop-pace: each frame lasts its time on the clock, so two processes play side by side
            if (coopPace) {
                if (coopPaceStart == Pace{}) coopPaceStart = std::chrono::steady_clock::now();
                std::this_thread::sleep_until(coopPaceStart + std::chrono::duration_cast<Pace::duration>(
                                                                  std::chrono::duration<double>(double(frame) * dt)));
            }
        }
    }

    if (!soundWav.empty()) {
        std::ofstream wav(soundWav, std::ios::binary);
        if (!wav) {
            std::fprintf(stderr, "can't write %s\n", soundWav.c_str());
            return 1;
        }

        auto u32le = [&](u32 value) { wav.write(reinterpret_cast<const char*>(&value), 4); };
        auto u16le = [&](u16 value) { wav.write(reinterpret_cast<const char*>(&value), 2); };
        const u32 bytes = u32(soundPcm.size() * sizeof(i16));

        wav.write("RIFF", 4);
        u32le(kWavSizeBeforeData + bytes);
        wav.write("WAVEfmt ", 8);
        u32le(kWavFormatChunkSize);
        u16le(kWavFormatPcm);
        u16le(kWavChannels);
        u32le(sound->outputRate());
        u32le(sound->outputRate() * kWavBytesPerFrame);
        u16le(kWavBytesPerFrame);
        u16le(kWavBitsPerSample);
        wav.write("data", 4);
        u32le(bytes);
        wav.write(reinterpret_cast<const char*>(soundPcm.data()), bytes);
        std::printf("sound WAV %s: %.2f s\n", soundWav.c_str(), f64(soundPcm.size()) / (2 * sound->outputRate()));
    }

    return 0;
}

}  // namespace Host::Tools
