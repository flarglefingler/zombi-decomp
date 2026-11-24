#include "AiNative/Engine.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <unordered_map>

#include "AiNative/AiNativeModifier.h"
#include "AiNative/LibraryLoading.h"
#include "AiNative/UniverseConfig.h"
#include "Gear/Logging/Log.h"
#include "Input/Input.h"
#include "K3D/Visual/VisualModifier.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "World/World.h"

// Engine (source): the class registry the gamecode registers with, and the engine interface it calls.
//   ClassRegistrator::...   the registry's tables: classes by hash and name, methods by class and name hash, the
//                           reflected records, and the lookups the engine makes in them
//   Engine::...             the exe's ai::Engine: the function table, the AI modifiers' models (class instances read
//                           from the reflection files) and callbacks, and the curve / object lookups by key
// docs/gameplay/flow/scripts.md 2 (the method table), docs/deviations.md (T9, T124).
// Was: ClassRegistrator.cpp (ClassRegistrator), Engine.cpp (Engine)

namespace LyN::AiNative {

namespace {

// Our own coded diagnostics (docs/deviations.md, the coded warning lines of the 9xxx range): the codes of the two
// warnings the engine interface prints.
constexpr int kClassInstanceWarningCode = 9001;  // the reflection files of a class instance could not be read
constexpr int kMissingObjectWarningCode = 9002;  // an object asked for by name is in no archive
constexpr size_t kFirstModifier = 0;  // the first modifier of a component class
constexpr int kMappingWarningCode = 9006;  // a name's index in AIFunctionsMapping.txt is not the table's

// The characters strtok splits a line of AIFunctionsMapping.txt at (0x6DB3D0)
constexpr const char* kMappingDelimiters = " \t\r\n";

// The next token of `line` from `position`, as strtok gives it: after any delimiters, up to the next one; empty at the
// end
std::string nextToken(const std::string& line, size_t& position) {
    const size_t begin = line.find_first_not_of(kMappingDelimiters, position);
    if (begin == std::string::npos) {
        position = line.size();
        return {};
    }

    const size_t end = line.find_first_of(kMappingDelimiters, begin);
    position = end == std::string::npos ? line.size() : end;
    return line.substr(begin, position - begin);
}

}  // namespace

void ClassRegistrator::recordRegister(const reflx::RecordDescriptor& record) {
    records_.insert_or_assign(record.hash, record);
}

const reflx::RecordDescriptor* ClassRegistrator::record(u32 hash) const {
    const auto found = records_.find(hash);

    return found == records_.end() ? nullptr : &found->second;
}

void ClassRegistrator::classRegister(u32 hash, const char* name, reflx::CreateFn create) {
    hashes_[hash] = name;
    byName_[name] = create;
}

void ClassRegistrator::methodRegister(u32 classHash, const reflx::Method* method) {
    // vt+0x28: the record kept under the class (a second record of the same hash replaces the first)
    if (method) methods_[classHash][method->hash] = method;
}

const reflx::Method* ClassRegistrator::methodGet(u32 classHash, u32 methodHash) {
    // vt+0x48
    return method(classHash, methodHash);
}

const reflx::Method* ClassRegistrator::method(u32 classHash, u32 methodHash) const {
    const auto classMethods = methods_.find(classHash);
    if (classMethods == methods_.end()) return nullptr;

    const auto found = classMethods->second.find(methodHash);

    return found == classMethods->second.end() ? nullptr : found->second;
}

reflx::CreateFn ClassRegistrator::find(std::string_view name) const {
    const auto found = byName_.find(std::string(name));

    return found == byName_.end() ? nullptr : found->second;
}

Engine::Engine(LyN::World::Objects& objects, LyN::World::WorldCallbacks& callbacks)
    : objects_(objects), callbacks_(callbacks) {}

const ::ai::AIFunctionTable* Engine::functionTableGet() { return &functionTable(); }

size_t Engine::verifyFunctionsMapping(const std::string& path) {
    std::ifstream file(path);
    if (!file) return 0;

    // 0x6DB3D0: a line is "<index> <name>"; strtok's first token is skipped when it starts with an apostrophe (the
    // file's comments) and is the index (atoi); the next token is the name. A std::map keeps the first of two equal
    // names [I]. A line with an index and no name crashes the exe (strtok's null); here it is skipped
    std::unordered_map<std::string, int> indices;
    std::string line;
    while (std::getline(file, line)) {
        size_t position = 0;
        const std::string first = nextToken(line, position);
        if (first.empty() || first[0] == '\'') continue;

        const std::string name = nextToken(line, position);
        if (!name.empty()) indices.emplace(name, std::atoi(first.c_str()));
    }

    // 0x6DAFD0 stores each registered native at the index its name has in the file; a name the file lacks is counted
    // and left out. The compiled table is the layout the gamecode was built against, so only a different index is
    // worth a line
    size_t different = 0;
    for (const ::ai::FunctionIndex& member : ::ai::kFunctionIndices) {
        const auto found = indices.find(member.name);
        if (found == indices.end() || found->second == member.index) continue;

        Gear::logCoded("AI", Gear::Severity::Warning, kMappingWarningCode,
                       "AIFunctionsMapping.txt: %s is index %d in the file, %d in the table", member.name,
                       found->second, member.index);
        ++different;
    }

    return different;
}

::ai::Model* Engine::modelGet(MDF* aiModifier) {
    if (!objects_.modifierHandleLive(aiModifier)) return nullptr;

    LyN::Objects::Modifier* modifier = LyN::Objects::Modifier::from(aiModifier);

    return modifier ? modifier->model() : nullptr;
}

void Engine::callbackAdd(MDF* modifier, u32 id, MDF* aiModifier, ::ai::ModifierCallback callback) {
    if (modifier && aiModifier && callback) {
        LyN::Objects::Modifier::from(modifier)->callbackAdd(id, LyN::Objects::Modifier::from(aiModifier), callback);
    }
}

void Engine::callbackRemove(MDF* modifier, u32 id, MDF* aiModifier, ::ai::ModifierCallback callback) {
    if (objects_.modifierHandleLive(modifier)) {
        LyN::Objects::Modifier::from(modifier)->callbackRemove(id, LyN::Objects::Modifier::from(aiModifier), callback);
    }
}

void Engine::worldCallbackAdd(MDF* aiModifier, u32 list, u32 event, ::ai::ModifierCallback callback) {
    // 0x6DA230 -> 0x60C860 on the world
    callbacks_.add(LyN::Objects::Modifier::from(aiModifier), list, event, callback);
}

void Engine::worldCallbacksRemove(MDF* aiModifier) {
    // 0x6DB900 -> 0x6059A0 on the world
    if (aiModifier) callbacks_.remove(LyN::Objects::Modifier::from(aiModifier));
}

bool Engine::applicationActive() {
    // [I] The host's window focus (io::Input::windowActive, the platform's) for the exe's three
    // conditions (docs/deviations.md T124)
    return LyN::Input::current().windowActive;
}

MathCurve* Engine::curveGet(u32 key) {
    // the world's cache, which the SCR's curve natives share
    return reinterpret_cast<MathCurve*>(objects_.curves().getMutable(key));
}

OBJ* Engine::objectGet(u32 key) {
    // The exe's vt+0x18 (0x6DAB30) is the loader's lookup (loa::Interface vt+0x28): an object the
    // level state's load made, else none; the model stands in for the object (T9)
    return key && objects_.loaderHolds(key) ? objects_.model(key) : nullptr;
}

OBJ* Engine::levelObjectGet(u32 key) { return key ? objects_.levelObject(key) : nullptr; }

OBJ* Engine::kitObjectGet(u32 key) { return key ? objects_.kitObject(key) : nullptr; }

OBJ* Engine::scrObjectGet(u32 word) { return objects_.scrObject(word); }

u32 Engine::scrObjectWordGet(OBJ* object) { return objects_.scrObjectWord(LyN::Objects::GameObject::from(object)); }

void Engine::visualShReset(OBJ* object) {
    // [I] T360: what 0x5AE200 does to a rebuilt render instance's SH block (zero, no hit yet)
    if (!object) return;

    if (auto* visual = dynamic_cast<LyN::K3D::VisualModifier*>(
            LyN::Objects::GameObject::from(object)->modifier(LyN::K3D::kComponentVisual, kFirstModifier)))
        visual->shBlockReset();
}

bool Engine::modelValuesRead(MDF* aiModifier, ModelValuesFn read, void* context) {
    const auto* modifier =
        aiModifier ? dynamic_cast<const Modifier*>(LyN::Objects::Modifier::from(aiModifier)) : nullptr;
    if (!modifier || !read || modifier->component().className.empty()) return false;

    try {
        const ReflectionFiles files(objects_.library(), modifier->component().reflxKey,
                                    modifier->component().className);
        read(context, &files.instance(), files.defaults());
    } catch (const std::exception& e) {
        Gear::logCoded("AI", Gear::Severity::Warning, kClassInstanceWarningCode, "class instance %s: %s",
                       modifier->component().className.c_str(), e.what());
        return false;
    }

    return true;
}

const char* Engine::modelClassNameGet(MDF* aiModifier) {
    const auto* modifier =
        aiModifier ? dynamic_cast<const Modifier*>(LyN::Objects::Modifier::from(aiModifier)) : nullptr;

    return modifier ? modifier->component().className.c_str() : nullptr;
}

OBJ* Engine::objectGetByName(const char* name) {
    const u32 key = objects_.library().keyByName(name);
    if (!key) {
        Gear::logCoded("AI", Gear::Severity::Warning, kMissingObjectWarningCode, "no %s in the archives", name);
        return nullptr;
    }

    return objects_.model(key);
}

}  // namespace LyN::AiNative
