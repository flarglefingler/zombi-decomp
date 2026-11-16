#include "FIRe/DebugRun.h"

#include <cstdlib>
#include <vector>

#include "Gear/Logging/Log.h"
#include "FIRe/MovieElement.h"
#include "FIRe/FIRePlayer.h"

namespace LyN::FIRe {

namespace {
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t end = s.find(sep, start);
        out.push_back(s.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) return out;
        start = end + 1;
    }
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
}  // namespace

bool runDebugSteps(Player& player, const std::string& steps) {
    const f32 dt = 1.0f / 60.0f;
    for (const std::string& raw : split(steps, ';')) {
        const std::string step = trim(raw);
        if (step.empty()) continue;
        const size_t space = step.find(' ');
        const std::string verb = step.substr(0, space),
                          rest = space == std::string::npos ? "" : trim(step.substr(space + 1));

        if (verb == "frames") {
            const u32 target = player.framesRun() + u32(std::max(0, std::atoi(rest.c_str())));
            while (player.framesRun() < target) player.advance(dt);
        } else if (verb == "seconds") {
            const f32 s = f32(std::atof(rest.c_str()));
            for (f32 t = 0; t + 1e-6f < s; t += dt) player.advance(dt);
        } else if (verb == "event") {
            const size_t gap = rest.find(' ');
            const std::string name = rest.substr(0, gap);
            std::vector<std::string> parts;

            if (gap != std::string::npos) parts = split(rest.substr(gap + 1), ',');
            for (std::string& part : parts)
                if (part == "''") part.clear();  // '' stands for an empty argument, as in zd_fire --event
            const bool sent = player.event(name, parts);
            LOG_INFO("fire: frame %u, event %s (%zu arguments) %s", player.framesRun(), name.c_str(), parts.size(),
                     sent ? "sent" : "with no listener");
        } else if (verb == "call") {
            // `call PATH.method arg,arg`
            const size_t gap = rest.find(' ');
            const std::string path = rest.substr(0, gap);
            std::vector<std::string> parts;

            if (gap != std::string::npos) parts = split(trim(rest.substr(gap + 1)), ',');
            for (std::string& part : parts)
                if (part == "''") part.clear();
            std::string answer;
            const bool ok = player.callMethod(path, parts, answer);
            LOG_INFO("fire: frame %u, call %s = %s", player.framesRun(), path.c_str(),
                     ok ? answer.c_str() : "(no such instance)");
        } else if (verb == "set") {
            applyElementSettings(player.root(), rest);
        } else {
            Gear::logCoded("FIRe", Gear::Severity::Error, 9001, "unknown step '%s'", step.c_str());
            return false;
        }
    }

    return true;
}

}  // namespace LyN::FIRe
