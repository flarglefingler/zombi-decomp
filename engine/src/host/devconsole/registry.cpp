#include "devconsole/registry.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace devconsole {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(u8(c)));
    return s;
}

zd_ConVar& Registry::add(zd_ConVar var) {
    var.name = lower(var.name);
    const std::string key = var.name;
    return vars_[key] = std::move(var);
}

zd_ConCommand& Registry::add(zd_ConCommand command) {
    command.name = lower(command.name);
    const std::string key = command.name;
    return commands_[key] = std::move(command);
}

zd_ConVar* Registry::var(const std::string& name) {
    auto it = vars_.find(lower(name));
    return it == vars_.end() ? nullptr : &it->second;
}

zd_ConCommand* Registry::command(const std::string& name) {
    auto it = commands_.find(lower(name));
    return it == commands_.end() ? nullptr : &it->second;
}

std::vector<std::string> Registry::complete(const std::string& prefix) const {
    const std::string p = lower(prefix);
    std::vector<std::string> out;
    for (const auto& [name, v] : vars_)
        if (name.compare(0, p.size(), p) == 0) out.push_back(name);
    for (const auto& [name, c] : commands_)
        if (name.compare(0, p.size(), p) == 0) out.push_back(name);
    std::sort(out.begin(), out.end());
    return out;
}

bool checkValue(const zd_ConVar& var, const std::string& in, std::string& out, std::string& error) {
    if (var.validate && !var.validate(in, error)) return false;
    switch (var.type) {
        case zd_ConVar::Type::Bool: {
            const std::string v = lower(in);
            if (v == "1" || v == "true" || v == "on" || v == "yes") out = "1";
            else if (v == "0" || v == "false" || v == "off" || v == "no") out = "0";
            else {
                error = "wants 0 or 1";
                return false;
            }
            return true;
        }
        case zd_ConVar::Type::Int: {
            char* end = nullptr;
            errno = 0;
            const long long v = std::strtoll(in.c_str(), &end, 0);  // 0x... too
            if (in.empty() || *end || errno) {
                error = "wants a whole number";
                return false;
            }
            if (f64(v) < var.min || f64(v) > var.max) {
                error = "is out of range";
                return false;
            }
            out = std::to_string(v);
            return true;
        }
        case zd_ConVar::Type::Float: {
            char* end = nullptr;
            const f64 v = std::strtod(in.c_str(), &end);
            if (in.empty() || *end || !std::isfinite(v)) {
                error = "wants a number";
                return false;
            }
            if (v < var.min || v > var.max) {
                error = "is out of range";
                return false;
            }
            out = in;
            return true;
        }
        case zd_ConVar::Type::String: out = in; return true;
    }
    return false;
}

namespace {

std::string number(f64 v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", v);
    return buf;
}

}  // namespace

zd_ConVar bindBool(std::string name, bool* value, std::string help, bool defaultValue) {
    zd_ConVar v;
    v.name = std::move(name);
    v.help = std::move(help);
    v.type = zd_ConVar::Type::Bool;
    v.defaultValue = defaultValue ? "1" : "0";
    v.get = [value] { return std::string(*value ? "1" : "0"); };
    v.set = [value](const std::string& s) { *value = s == "1"; };
    return v;
}

zd_ConVar bindInt(std::string name, i32* value, std::string help, i32 defaultValue, i32 min, i32 max) {
    zd_ConVar v;
    v.name = std::move(name);
    v.help = std::move(help);
    v.type = zd_ConVar::Type::Int;
    v.defaultValue = std::to_string(defaultValue);
    v.min = min;
    v.max = max;
    v.get = [value] { return std::to_string(*value); };
    v.set = [value](const std::string& s) { *value = i32(std::strtoll(s.c_str(), nullptr, 0)); };
    return v;
}

zd_ConVar bindFloat(std::string name, f32* value, std::string help, f32 defaultValue, f32 min, f32 max) {
    zd_ConVar v;
    v.name = std::move(name);
    v.help = std::move(help);
    v.type = zd_ConVar::Type::Float;
    v.defaultValue = number(defaultValue);
    v.min = min;
    v.max = max;
    v.get = [value] { return number(*value); };
    v.set = [value](const std::string& s) { *value = f32(std::strtod(s.c_str(), nullptr)); };
    return v;
}

zd_ConVar bindString(std::string name, std::string* value, std::string help) {
    zd_ConVar v;
    v.name = std::move(name);
    v.help = std::move(help);
    v.get = [value] { return *value; };
    v.set = [value](const std::string& s) { *value = s; };
    return v;
}

zd_ConVar bindEnv(std::string name, std::string envVar, zd_ConVar::Type type, std::string help, u32 flags) {
    zd_ConVar v;
    v.name = std::move(name);
    v.help = std::move(help);
    v.type = type;
    v.envVar = envVar;
    v.flags = flags;
    v.defaultValue = type == zd_ConVar::Type::Bool ? "0" : "";
    if (type == zd_ConVar::Type::Bool) {
        v.get = [envVar] { return std::string(std::getenv(envVar.c_str()) ? "1" : "0"); };
        v.set = [envVar](const std::string& s) {
            if (s == "1") setenv(envVar.c_str(), "1", 1);
            else unsetenv(envVar.c_str());
        };
    } else {
        v.get = [envVar] {
            const char* e = std::getenv(envVar.c_str());
            return std::string(e ? e : "");
        };
        v.set = [envVar](const std::string& s) {
            if (s.empty()) unsetenv(envVar.c_str());
            else setenv(envVar.c_str(), s.c_str(), 1);
        };
    }
    return v;
}

}  // namespace devconsole
