#include "devconsole/console.h"

#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace devconsole {

namespace {

constexpr size_t kMaxLines = 5000;

// `name value...`'s value: the words after the name, joined by spaces ("hide a b" sets "a b")
std::string valueOf(const Words& words) {
    std::string s;
    for (size_t i = 1; i < words.size(); i++) s += (i > 1 ? " " : "") + words[i];
    return s;
}

}  // namespace

Console::Console(Launch launch) : launch_(std::move(launch)), log_(std::make_unique<LogCapture>()) {
    registerCoreCommands();
}

void Console::push(Level level, const std::string& text) {
    lines_.push_back({text, level});
    added_++;
    while (lines_.size() > kMaxLines) lines_.pop_front();
}

void Console::print(Level level, const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        push(level, line);
        LogCapture::writeThrough(line);
    }
}

void Console::printf(Level level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    char buf[2048];
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    print(level, buf);
}

void Console::pollLog() {
    if (!log_) return;
    for (std::string& l : log_->take()) {
        const Level level = l.rfind("error: ", 0) == 0 ? Level::Error : l.rfind("warning: ", 0) == 0 ? Level::Warn : Level::Info;
        push(level, l);
    }
}

void Console::execute(const std::string& text, bool typed) {
    pollLog();  // what was logged before, before the command's output
    if (typed) print(Level::Echo, "] " + text);
    for (Words& words : parseCommands(text)) queue_.push_back({std::move(words), false});
    drain();
}

void Console::drain() {
    while (waitFrames_ == 0 && !queue_.empty()) {
        Queued q = std::move(queue_.front());
        queue_.pop_front();
        if (q.echo) print(Level::Echo, "] " + joinWords(q.words));
        run(q.words);
    }
    if (queue_.empty()) execs_ = 0;
}

void Console::frame() {
    if (waitFrames_ > 0 && --waitFrames_ == 0) drain();
}

void Console::run(const Words& words) {
    if (words.empty()) return;
    pollLog();
    if (zd_ConCommand* c = registry_.command(words[0])) {
        c->run(Args(words.begin() + 1, words.end()));
        pollLog();  // the command's log lines before the next one's
        return;
    }
    if (zd_ConVar* v = registry_.var(words[0])) {
        if (words.size() == 1) {
            std::string line = v->name + " = \"" + v->get() + "\"";
            if (v->get() != v->defaultValue) line += " (default \"" + v->defaultValue + "\")";
            print(Level::Info, line);
            if (!v->help.empty()) print(Level::Help, "  " + v->help);
            return;
        }
        setVar(*v, valueOf(words));
        return;
    }
    printf(Level::Warn, "Unknown command \"%s\" (find <text> searches the names)", words[0].c_str());
}

bool Console::setVar(zd_ConVar& var, const std::string& value, bool quiet) {
    std::string normalised, error;
    if (!checkValue(var, value, normalised, error)) {
        printf(Level::Warn, "%s: \"%s\" %s", var.name.c_str(), value.c_str(), error.c_str());
        return false;
    }
    const std::string before = var.get();
    startValues_.try_emplace(var.name, before);
    var.set(normalised);
    pollLog();  // what the setter logged
    const std::string after = var.get();
    if (quiet || after == before) return true;
    if (var.flags & kNeedsRestart)
        printf(Level::Info, "%s = \"%s\": takes effect at the next map or restart (it's read when the level loads)", var.name.c_str(),
               after.c_str());
    return true;
}

bool Console::readConfig(const std::string& name, std::string& text, std::string& path) {
    path = findConfig(name);
    if (path.empty()) return false;
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

// exec's files, expanded in place (at most 8 deep: a file that execs itself stops there)
void Console::expand(const Words& words, std::vector<Words>& out, int depth) {
    if (lower(words[0]) != "exec" || words.size() < 2) {
        out.push_back(words);
        return;
    }
    std::string text, path;
    if (depth >= 8 || !readConfig(words[1], text, path)) {
        out.push_back(words);  // exec says why when it runs
        return;
    }
    for (const Words& w : parseCommands(text)) expand(w, out, depth + 1);
}

std::vector<Words> Console::startupCommands() {
    if (startupCollected_) return startup_;
    startupCollected_ = true;
    if (!launch_.offscreen) {
        std::string text, path;
        if (readConfig("autoexec.cfg", text, path))
            for (const Words& w : parseCommands(text)) expand(w, startup_, 0);
    }
    for (const Words& w : launch_.commands) expand(w, startup_, 0);
    return startup_;
}

void Console::applyEarly() {
    for (const Words& w : startupCommands())
        if (w.size() >= 2)
            if (zd_ConVar* v = registry_.var(w[0]); v && (v->flags & kNeedsRestart)) setVar(*v, valueOf(w), true);
}

void Console::runStartup() {
    if (started_) return;
    started_ = true;
    const std::vector<Words> commands = startupCommands();
    if (commands.empty()) return;
    printf(Level::Info, "console: %zu start-up command%s (autoexec.cfg, then the +commands)", commands.size(),
           commands.size() == 1 ? "" : "s");
    for (const Words& w : commands) queue_.push_back({w, true});
    drain();
}

std::vector<std::string> Console::restartArguments() const {
    std::vector<std::string> out;
    for (const Words& w : launch_.commands) {
        if (const auto it = registry_.vars().find(lower(w[0])); it != registry_.vars().end()) continue;  // below
        if (const auto it = registry_.commands().find(lower(w[0])); it != registry_.commands().end() && (it->second.flags & kNotKept))
            continue;
        out.push_back("+" + w[0]);
        out.insert(out.end(), w.begin() + 1, w.end());
    }
    for (const auto& [name, v] : registry_.vars()) {
        if (v.flags & kNotKept) continue;
        const auto it = startValues_.find(name);
        const std::string now = v.get();
        if (it == startValues_.end() || it->second == now) {
            // unchanged since the console started, but set by this launch's +commands: kept too
            bool given = false;
            for (const Words& w : launch_.commands) given |= lower(w[0]) == name;
            if (!given) continue;
        }
        out.push_back("+" + name);
        out.push_back(now);
    }
    return out;
}

}  // namespace devconsole
