// ZOMBI --headless: the setup of a run, its frame loop and what it writes at the end. What each check prints is a member
// function of HeadlessRun (HeadlessRun.h), in the Headless*.cpp file of its command.
// Was: the old headlessMain (HeadlessOptions holds its option loop).
#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

int HeadlessRun::execute(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(
            stderr,
            "usage: ZOMBI --headless [<Data dir>] [--wog <level state> | world keys] [--input <script>] "
            "[--fps 60] [--every N] [--start x,y,z,yawDeg] [--no-collision] [--torch] [--sound] [--breath] "
            "[--anim] [--fields] [--sound-sources] [--interact] [--reports] [--player-zombie] [--doors] [--commodes] [--zombies] [--zombie NAME] [--zreset S] [--omniscient NAME] [--crit-roll] [--look] [--hud] [--melee] "
            "[--paf type,damage,period] [--give NAME[,clip,reserve]] [--gore]\n");

        return 2;
    }

    LyN::BigFile::Library lib(argv[1]);
    library_ = &lib;
    if (const int status = parse(argc, argv, lib); status >= 0) return status;

    // A continue is selected before the world load. The front end's continue path reads the
    // profile's saved WOG (0x101BE4F0, PlayerState.loadedWog) to choose that level state.
    if (continueSlot >= 0 && !bootState) {
        LyN::SaveGame::SaveImplementation files;
        std::vector<u8> payload;
        if (!files.read(("ZombiU_data_" + std::to_string(continueSlot)).c_str(), payload, 2)) {
            std::fprintf(stderr, "--continue: slot %d is missing or invalid\n", continueSlot);
            return 2;
        }

        try {
            const auto root = reflx::decodeNode(payload);
            const reflx::View profile({}, &root, {}, nullptr);
            bootState = profile.structField("player").structField("state").keyField("loadedWog").value_or(0);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "--continue: %s\n", e.what());
            return 2;
        }

        if (!bootState) {
            std::fprintf(stderr, "--continue: slot %d has no resume level\n", continueSlot);
            return 2;
        }

        worlds = LyN::World::worldsToLoad(lib, bootState);
    }

    // The level's collision objects, which the player's DYN walks on (--no-collision: none)
    LyN::K3D::Assets assets(lib);
    const LyN::K3D::Scene scene = LyN::K3D::buildScene(assets, worlds);
    LyN::CollisionObject::World collision = LyN::CollisionObject::buildWorld(lib, scene.collisionObjects);

    // Keep the borrowed sound interfaces alive through the session's object
    // teardown: Entity::puppetRelease (0x1025C270) stops sounds through
    // 0x10274490 / 0x10274FB0 while Objects::flush runs.
    std::unique_ptr<LyN::Sound::System> sound;
    std::unique_ptr<LyN::Sound::SoundWorld> soundWorld;
    sound_ = &sound;
    soundWorld_ = &soundWorld;
    Host::Tools::PlayerSession player(lib, noCollision ? nullptr : &collision, true);
    player_ = &player;

    if (kitTriggers) return Host::Tools::kitTriggerCensus(lib, player);
    if (!aimSnapGolden.empty()) return Host::Tools::aimSnapCheck(player, aimSnapGolden);
    player.setDeterministicRun(true);
    player.setSectors(&scene.sectors);
    player.setLevelRenderParams(scene.renderParams);
    player.setLevelObjects(&scene.aiObjects, &scene.placedObjects, &scene.zoneObjects, &scene.autoEventObjects);
    player.loadNavigation(worlds);
    player.setLevelMotion(lib, scene.motionObjects);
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
        sound = std::make_unique<LyN::Sound::System>(lib, argv[1], false);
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
    player.setLevelChanged([&](const LyN::K3D::Scene& s, LyN::CollisionObject::World&) {
        if (!soundWorld) return;
        auto next = std::make_unique<LyN::Sound::SoundWorld>(*sound, s);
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
    auto gamePadMovie = [](u32 fp) { return fp == 1 || fp == 2 || fp == 5 || fp == 7; };
    std::map<std::string, std::string> gamePadLast;
    if (hud)
        player.setFireEventLog([&](u32 fp, const std::string& name, const std::vector<std::string>& args, bool sent) {
            std::string list;
            for (const std::string& x : args) list += (list.empty() ? "\"" : ", \"") + x + "\"";
            if (gamePadMovie(fp)) {
                const std::string key = std::to_string(fp) + " " + name;
                auto it = gamePadLast.find(key);
                if (it != gamePadLast.end() && it->second == list) return;
                gamePadLast[key] = list;
            }

            std::printf("%6u %7.3f hud %u %s(%s)%s\n", hudFrame, hudFrame * dt, fp, name.c_str(), list.c_str(),
                        sent ? "" : " no movie");
        });

    // --hud: the movie elements' properties the gamecode sets, each when its value (or whether FIRe
    // took it) changes ("frame time hud player element.property = value", "refused" when it didn't)
    std::map<std::string, std::string> elementLast;
    if (hud)
        player.setFireElementLog(
            [&](u32 fp, const std::string& el, const std::string& prop, const std::string& value, bool taken) {
                const std::string key = std::to_string(fp) + " " + el + " " + prop;
                const std::string v = value + (taken ? "" : " refused");
                auto it = elementLast.find(key);

                if (it != elementLast.end() && it->second == v) return;
                elementLast[key] = v;
                std::printf("%6u %7.3f hud %u %s.%s = %s\n", hudFrame, hudFrame * dt, fp, el.c_str(), prop.c_str(),
                            v.c_str());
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
    player.setLevelState(bootState ? bootState : (worlds.empty() ? 0 : worlds.front()), worlds);
    std::optional<Gear::Mat4> start;
    if (haveStart) {
        // --start: the feet at the point, the sight (Y) at the yaw, Z up (the test switch: the game
        // flow's start places the player there)
        const f32 c = std::cos(startYaw * 0.017453292f), sn = std::sin(startYaw * 0.017453292f);
        Gear::Mat4 m = Gear::Mat4::identity();
        const Gear::Vec3 axes[3] = {{sn, -c, 0}, {c, sn, 0}, {0, 0, 1}};

        for (int col = 0; col < 3; col++) {
            m.at(0, col) = axes[col].x;
            m.at(1, col) = axes[col].y;
            m.at(2, col) = axes[col].z;
        }

        m.at(0, 3) = startX;
        m.at(1, 3) = startY;
        m.at(2, 3) = startZ;
        start = m;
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
    if (!profile.empty() && !player.inventoryProfile(lib, profile)) {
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
    for (const ZPlace& zp : zplaces)
        std::printf("zplace %s at %.3f,%.3f,%.3f yaw %.1f: %d spawner(s)\n", zp.name.c_str(), zp.pos.x, zp.pos.y,
                    zp.pos.z, zp.yaw, player.spawnerPlace(lib, zp.name, zp.pos, zp.yaw));

    // --zevolved: the spawners' next zombie evolved, and --zapply: the spawners started as a script would,
    // before the session's first frame (test switches)
    for (const std::string& name : zevolved)
        std::printf("zevolved %s: %d spawner(s)\n", name.c_str(), player.spawnerEvolved(lib, name));
    for (const ZRoam& zr : zroams)
        std::printf("zroam %s %.2f: %d spawner(s)\n", zr.name.c_str(), double(zr.radius),
                    player.spawnerRoamingRadius(lib, zr.name, zr.radius));
    for (const ZItem& zi : zitems)
        std::printf("zitem %s %d x%d: %d spawner(s)\n", zi.name.c_str(), zi.type, zi.count,
                    player.spawnerItem(lib, zi.name, zi.type, zi.count));
    for (const std::string& name : zapplies)
        std::printf("zapply %s: %d spawner(s)\n", name.c_str(), player.spawnerApply(lib, name));


    steps = Host::Tools::loadInputScript(script);

    // speed: the DYN's speed after the frame. The mv columns are what the view saw this frame:
    // the feet's horizontal move per second, along the camera's right (mvLat) and view (mvFwd)
    // axes, and its direction from the view (mvDeg, positive to the right).
    std::printf("%6s %7s %3s %4s %7s %8s %8s %8s %8s %8s %8s %8s %7s %7s %6s %6s %7s %7s %7s %7s %7s %3s %6s %6s %6s\n",
                "frame", "t", "beh", "gait", "speed", "feet.x", "feet.y", "feet.z", "eye.x", "eye.y", "eye.z", "eyeH",
                "yaw", "pitch", "stam", "fov", "roll", "mv", "mvLat", "mvFwd", "mvDeg", "gnd", "gt", "air", "land");

    // --sound: the audio of a frame, at the mixer's rate (stereo)
    mixFrames = sound ? u32(std::lround(f32(sound->outputRate()) * dt)) : 0;
    soundProbeKey = soundProbeSet.empty() ? 0 : lib.keyByName(soundProbeSet);

    if (!soundProbeSet.empty() && !soundProbeKey && soundProbeSet.find('.') == std::string::npos)
        soundProbeKey = lib.keyByName(soundProbeSet + ".set");
    if (!soundProbeSet.empty() && !soundProbeKey) {
        std::fprintf(stderr, "no sound probe set %s\n", soundProbeSet.c_str());
        return 2;
    }


    // --paf: a paf to the player every period (the first a period in), before the frame
    pafEvery = pafPeriod > 0.0f ? std::max(1u, u32(std::lround(pafPeriod / dt))) : 0;


    // The session until play (Tools/Play/PlayerSession.h): the logs of its frames at frame 0 (--flow's
    // numbered from the boot, B1...), then the play from frame 0
    player.runToPlay(dt, [&](u32 f) {
        printBoot(f);
        if (f > 0) afterFrame(0, false);
    });

    if (torchFull) player.torchFull();
    if (flowLog)
        std::printf("%6d flow in state %#x after %u frames\n", 0, u32(player.flowState()), player.startFrames());

    // --give: a weapon given to the player at the play's start (a tools' stand-in for the pickup)
    if (!give.empty()) {
        if (!player.weaponGive(lib, give)) {
            std::fprintf(stderr, "--give: %s isn't a weapon entity\n", give.c_str());
            return 2;
        }
    }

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
                frameDt = (jitterMin + (jitterMax - jitterMin) * f32(jitterSeed & 0xFFFFu) / 65535.0f) * 0.001f;
            }

            player.frame(frameDt, step.input);
            Gear::perf::frameEnd(
                std::chrono::duration<double, std::milli>(Gear::perf::Clock::now() - frameStart).count());
            frame++;
            afterFrame(frame, true);
        }
    }

    if (!soundWav.empty()) {
        std::ofstream wav(soundWav, std::ios::binary);
        if (!wav) {
            std::fprintf(stderr, "can't write %s\n", soundWav.c_str());
            return 1;
        }

        auto u32le = [&](u32 v) { wav.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16le = [&](u16 v) { wav.write(reinterpret_cast<const char*>(&v), 2); };
        const u32 bytes = u32(soundPcm.size() * sizeof(i16));

        wav.write("RIFF", 4);
        u32le(36 + bytes);
        wav.write("WAVEfmt ", 8);
        u32le(16);
        u16le(1);
        u16le(2);
        u32le(sound->outputRate());
        u32le(sound->outputRate() * 4);
        u16le(4);
        u16le(16);
        wav.write("data", 4);
        u32le(bytes);
        wav.write(reinterpret_cast<const char*>(soundPcm.data()), bytes);
        std::printf("sound WAV %s: %.2f s\n", soundWav.c_str(), f64(soundPcm.size()) / (2 * sound->outputRate()));
    }

    return 0;
}

}  // namespace Host::Tools
