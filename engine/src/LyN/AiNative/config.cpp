#include "AiNative/config.h"

#include <cstdlib>
#include <sstream>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"

namespace LyN::AiNative {

Config configRead(const LyN::BigFile::Library& library) {
    for (const auto& archive : library.archives())
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name != "default.cfg") continue;
            auto bytes = library.read(e.key);
            if (!bytes) break;
            const LyN::Resource::Resource r(std::move(*bytes));
            const auto d = r.data();
            std::istringstream in(std::string(reinterpret_cast<const char*>(d.data()), d.size()));
            Config c;
            std::string line;

            auto trim = [](std::string s) {
                s.erase(0, s.find_first_not_of(" \t\r"));
                s.erase(s.find_last_not_of(" \t\r") + 1);
                return s;
            };
            while (std::getline(in, line)) {
                const size_t eq = line.find('=');
                if (eq == std::string::npos || line.rfind("//", 0) == 0) continue;
                const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
                if (key == "AI_LibrariesList") c.library = value.substr(0, value.find(';'));
                if (key == "AI_UniverseData") c.universe = u32(std::strtoul(value.c_str(), nullptr, 0));
            }

            return c;
        }
    throw Gear::LoadError("no default.cfg");
}

}  // namespace LyN::AiNative
