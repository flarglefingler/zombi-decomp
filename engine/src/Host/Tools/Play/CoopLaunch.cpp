#include "Tools/Play/CoopLaunch.h"

#include <chrono>
#include <cstdlib>
#include <thread>

#include "Network/CoopSession.h"
#include "coop_build.h"
#include "SaveGame/SaveImplementation.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Tools {

namespace {

// The version of the profile's data file (SaveManager.cpp's kDataFileVersion)
constexpr u32 kProfileDataFileVersion = 2;

constexpr double kWaitSeconds = 60.0;
constexpr double kStepMilliseconds = 1000.0 / 60.0;
constexpr int kDecimalBase = 10;

}  // namespace

bool CoopLaunch::parse(const std::string& option, const std::string& value, std::string* error) {
    if (option == "--coop-sim") {
        simulation = value;

        return true;
    }

    if (option != "--coop-host" && option != "--coop-join") return false;

    // PORT[,NAME] for the host, ADDRESS:PORT[,NAME] for a guest
    std::string spec = value;
    if (const size_t comma = spec.find(','); comma != std::string::npos) {
        name = spec.substr(comma + 1);
        spec.resize(comma);
    }

    if (option == "--coop-join") {
        const size_t colon = spec.rfind(':');
        if (colon == std::string::npos) {
            if (error) *error = "--coop-join needs ADDRESS:PORT[,NAME]";

            return false;
        }

        address = spec.substr(0, colon);
        spec = spec.substr(colon + 1);
    }

    port = u16(std::strtoul(spec.c_str(), nullptr, kDecimalBase));
    (option == "--coop-host" ? host : join) = true;

    return true;
}

int CoopLaunch::start(std::unique_ptr<Network::CoopSession>& coop, int& continueSlot,
                      const std::function<void(const std::string&)>& say) const {
    Network::CoopOptions options;
    options.host = host;
    options.buildId = ZD_COOP_BUILD_ID;
    options.port = port;
    options.address = address;
    options.playerName = name;
    options.wallClock = wallClock;

    // The host's package is its save as it stands on disk (a continue slot: "joining happens at a save")
    LyN::SaveGame::SaveImplementation saveFiles;
    if (host && continueSlot >= 0) {
        if (!saveFiles.read(("ZombiU_data_" + std::to_string(continueSlot)).c_str(), options.package,
                            kProfileDataFileVersion)) {
            say("co-op: slot " + std::to_string(continueSlot) + " is missing or invalid");

            return 2;
        }
    }

    if (!simulation.empty()) {
        std::string error;
        options.simulate = Network::parseSimulatedLinkConfig(simulation, options.simulation, &error);
        if (!options.simulate) {
            say("--coop-sim: " + error);

            return 2;
        }
    }

    std::string error;
    coop = Network::CoopSession::start(options, &error);
    if (!coop) {
        say("co-op: " + error);

        return 2;
    }

    if (host) say("coop listening port=" + std::to_string(coop->listeningPort()));
    PlayerSession::coopSessionSet(coop.get());

    const auto begin = std::chrono::steady_clock::now();
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < kWaitSeconds) {
        coop->update(kStepMilliseconds);
        for (const std::string& notice : coop->notices()) say("coop " + notice);
        coop->clearNotices();
        if (coop->refused()) return 2;

        if (host ? coop->peerCount() > 0 : coop->joined() && coop->packageReady()) {
            say("coop session up: player " + std::to_string(coop->localPlayerId()) + ", " +
                std::to_string(coop->peerCount()) + " other(s)");

            // A guest plays the host's campaign from its own copy of the host's save, in a slot of its own
            if (join && !coop->package().empty()) {
                if (!saveFiles.write(("ZombiU_data_" + std::to_string(coop::kGuestSaveSlot)).c_str(),
                                     coop->package().data(), u32(coop->package().size()), kProfileDataFileVersion)) {
                    say("co-op: the guest's copy of the save could not be written");

                    return 2;
                }

                continueSlot = int(coop::kGuestSaveSlot);
                say("coop guest continues the host's save in slot " + std::to_string(continueSlot));
            }

            return 0;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    say("co-op: nobody joined within " + std::to_string(int(kWaitSeconds)) + " s");

    return 2;
}

}  // namespace Host::Tools
