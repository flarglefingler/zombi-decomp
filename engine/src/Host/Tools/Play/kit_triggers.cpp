#include "Tools/Play/kit_triggers.h"

#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Sound/Snk/kit.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Tools {

int kitTriggerCensus(const LyN::BigFile::Library& library, PlayerSession& session) {
    const LyN::AiNative::ClassRegistrator& classes = session.objects().classes();
    struct Row {
        u32 stocks = 0;
        std::set<u32> kits;
        u32 slots[LyN::Sound::SoundKit::kTriggerCount] = {};
        std::vector<std::string> examples;
    };

    std::map<std::pair<u32, u32>, Row> rows;
    u32 kitCount = 0, withTriggers = 0, stocks = 0, unreadable = 0;
    const char* slotName[LyN::Sound::SoundKit::kTriggerCount] = {"play test", "play exec", "stop test", "stop exec"};

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".skm") continue;
            const auto bytes = library.read(entry.key);
            if (!bytes) continue;
            kitCount++;
            LyN::Sound::SoundKit kit;
            try {
                kit = LyN::Sound::parseSoundKit(LyN::Resource::Resource(*bytes));
            } catch (const std::exception&) {
                unreadable++;
                continue;
            }

            bool any = false;
            for (int slot = 0; slot < LyN::Sound::SoundKit::kTriggerCount; slot++) {
                const LyN::Sound::SoundKit::TriggerStock& stock = kit.triggers[slot];
                if (stock.bytes.empty()) continue;
                any = true;
                const reflx::Resource resource{stock.bytes.data(), stock.bytes.size(), stock.refs.data(),
                                               stock.refs.size()};
                const auto trigger = classes.triggerStock(resource);

                if (!trigger) {
                    unreadable++;
                    continue;
                }

                stocks++;
                u32 classHash = 0, methodHash = 0;
                trigger->describe(classHash, methodHash);
                Row& row = rows[{classHash, methodHash}];
                row.stocks++;
                row.slots[slot]++;
                if (row.kits.insert(entry.key).second && row.examples.size() < 3)
                    row.examples.push_back(entry.name + " (" + slotName[slot] + ")");
            }

            withTriggers += any;
        }
    }

    std::printf("%u sound kits, %u with serialized triggers, %u triggers (%u unreadable)\n", kitCount, withTriggers,
                stocks, unreadable);
    int missing = 0;
    for (const auto& [key, row] : rows) {
        const reflx::Method* method = classes.method(key.first, key.second);
        const std::string* className = classes.className(key.first);
        std::printf("%s class %08X %s method %08X %s: %u triggers in %zu kits ",
                    method ? "registered  " : "UNREGISTERED", key.first, className ? className->c_str() : "?",
                    key.second, method && method->name ? method->name : "?", row.stocks, row.kits.size());
        std::printf("(play test %u, play exec %u, stop test %u, stop exec %u)", row.slots[0], row.slots[1],
                    row.slots[2], row.slots[3]);
        for (const std::string& example : row.examples) std::printf(" [%s]", example.c_str());
        std::printf("\n");
        missing += method == nullptr;
    }

    std::printf("%zu distinct methods, %d unregistered\n", rows.size(), missing);
    return missing ? 1 : 0;
}

}  // namespace Host::Tools
