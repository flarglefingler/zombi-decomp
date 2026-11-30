#include "AiNative/AiNativeModifier.h"

#include <utility>
#include <vector>

#include "AiNative/Engine.h"
#include "AiNative/UniverseConfig.h"
#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Objects/Object.h"
#include "World/Objects.h"

// AiNativeModifier (source): the AI modifier (component class 69, .ai) and the reader of the .ai file.
//   readComponent / findComponent  read an .ai file's modifier header, class name and .reflx reference, or look the
//                                  first matching .ai component up in an object
//   Modifier                       makes the gamecode's instance through the class registrator, runs its init
//                                  (initReset, then initFinish), its reinit pair, its first apply and its updates,
//                                  and the render and apply callbacks
// Was: AiNativeModifier.cpp (Modifier), Instance.cpp (readComponent, findComponent).
// Docs: docs/formats/reflection.md.

namespace LyN::AiNative {

namespace {

// The .ai file: the modifier header (0x6ECC80, like the .dyn's) is a magic, a version (3: two more bytes), the flags, a
// type (2 bytes), an id (2 bytes) and a prefab key (4 bytes); a u32 and the class name follow
constexpr u32 kModifierHeaderMagic = 0xC0DEC0DE;
constexpr u16 kModifierHeaderVersionWithExtraBytes = 3;
constexpr size_t kModifierHeaderExtraBytes = 2;
constexpr size_t kModifierTypeBytes = 2;
constexpr size_t kModifierIdBytes = 2;
constexpr size_t kModifierPrefabKeyBytes = 4;
constexpr size_t kAiFileWordBytes = 4;  // the u32 between the modifier header and the class name (skipped)

// The modifier header's flags: bit 0 is the apply flag from the load (0x63EBC0: +0xC bit 2 from the header's bit 0)
constexpr u32 kHeaderFlagApplied = 1;

// The reference role of the instance's values (the .reflx) among the .ai's references
constexpr u32 kReflxReferenceRole = 0;

// The log code of the AI tag (Gear::logCoded): the class instance that can't be made
constexpr int kLogInstanceFailed = 9001;

std::vector<u8> readFile(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));

    return std::move(*bytes);
}

}  // namespace

Component readComponent(const LyN::BigFile::Library& library, u32 aiKey) {
    const LyN::Resource::Resource resource(readFile(library, aiKey));
    resource.expectTag("AI");
    LyN::Resource::Reader reader(resource.data());

    // The modifier header (0x6ECC80, like the .dyn's): magic, version (3: two more bytes),
    // flags, type, id, prefab key
    if (reader.readU32() != kModifierHeaderMagic) throw Gear::LoadError(".ai: no modifier header");
    if (reader.readU16() == kModifierHeaderVersionWithExtraBytes) reader.skip(kModifierHeaderExtraBytes);

    Component component;
    component.headerFlags = reader.readU32();
    reader.skip(kModifierTypeBytes + kModifierIdBytes + kModifierPrefabKeyBytes);
    reader.skip(kAiFileWordBytes);
    component.className = reader.readString();

    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.role == kReflxReferenceRole) component.reflxKey = ref.key;
    }

    if (!component.reflxKey) throw Gear::LoadError(Gear::format(".ai %08X: no .reflx", aiKey));

    return component;
}

std::optional<Component> findComponent(const LyN::BigFile::Library& library, u32 objectKey,
                                       std::string_view className) {
    const LyN::Objects::Object object = LyN::Objects::parse(LyN::Resource::Resource(readFile(library, objectKey)));
    for (const LyN::Resource::Ref* ref : object.components(LyN::Objects::kComponentAi)) {
        Component component = readComponent(library, ref->key);
        if (className.empty() || component.className == className) return component;
    }

    return std::nullopt;
}

Modifier::Modifier(Component component, u32 fileKey, u32 objectKey)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), component_(std::move(component)) {
    // The apply flag from the file's (0x63EBC0: +0xC bit 2 from the header's bit 0): a modifier the
    // level switches on later (MDF_ControlApplySet: Exec_MdfActive, a cinematic's stop) starts off
    appliedSet((component_.headerFlags & kHeaderFlagApplied) != 0);
}

Modifier::~Modifier() = default;

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 aiKey, u32 objectKey) {
    return std::make_unique<Modifier>(readComponent(library, aiKey), aiKey, objectKey);
}

std::unique_ptr<LyN::Objects::Modifier> Modifier::copy() const { return std::make_unique<Modifier>(*this); }

void Modifier::renderChanged(bool render) {
    // 0x7030C0
    stateChange(1);
    callbacksRun(render ? ::ai::kCallbackRenderOn : ::ai::kCallbackRenderOff);
}

void Modifier::applyChanged(bool applies, bool) {
    // 0x703080
    callbacksRun(applies ? ::ai::kCallbackApplyOn : ::ai::kCallbackApplyOff);
}

void Modifier::enterWorld() {
    if (owner()) instantiate(owner()->world());
}

void Modifier::instantiate(const LyN::World::Objects& world) {
    if (model_ || component_.className.empty()) return;

    const reflx::CreateFn create = world.classes().find(component_.className);
    if (!create) return;

    ::ai::Model* instance = nullptr;
    try {
        const ReflectionFiles files(world.library(), component_.reflxKey, component_.className);
        instance = create(&files.instance(), files.defaults());
    } catch (const std::exception& error) {
        Gear::logCoded("AI", Gear::Severity::Warning, kLogInstanceFailed, "class instance %s: %s",
                       component_.className.c_str(), error.what());
    }

    if (!instance) return;

    instance->object = owner();
    instance->modifier = handle();
    model_.reset(instance);
}

void Modifier::init() {
    initReset();
    initFinish();
}

void Modifier::initReset() {
    if (!model_ || initialised_) return;
    initialised_ = true;

    // 0x632250 -> modifier vt+0x1C (0x7032B0): only the model's reset.
    model_->reset();
    initPending_ = true;
}

void Modifier::initFinish() {
    if (!model_ || !initPending_) return;
    initPending_ = false;

    // 0x601880 -> 0x6A2FC0 -> 0x6E9680 -> modifier vt+0xCC (0x702F30).
    model_->init();
}

void Modifier::reinit() {
    // 0x7032B0: the instance's values read again over the live instance (0x704790: the stored .reflx buffer
    // through the class's registered reader, 0xBB14C0 / 0xBB2570, so a reflected field changed at run time is
    // back at the file's value; 0x7043D0: the method stock re-initialised), its vt+0x10, the flag 0x10000000 set
    // (vt+0x18 at the next apply). Traced 2026-11-30 (docs/formats/reflection.md, How the engine applies them),
    // [I] not mirrored: the gamecode's classes register no field table here, they read their fields once in
    // their constructors, and the run-time changes the census found are set again by each class's own reset or
    // init (docs/open-traces/a-physics-world.md OT-0068)
    //
    // It starts with the modifier's own init (0x63EBC0), instance or not: the apply flag (+0xC bit 2)
    // back at the file's (the header's bit 0). So a modifier a script switched off (Exec_MdfActive)
    // or a rabbids::Sequencer_LD that switched itself off once complete (0x10248A70) runs again
    // after WOR_Reinit: the Circus arena's sequencers after a death there. 0x63EBC0 frees the
    // modifier's callback list (0x63E8F0) before it reports the change (vt+0x9C), so no gamecode
    // callback hears it: none is run here.
    appliedSet((component_.headerFlags & kHeaderFlagApplied) != 0);

    if (!model_) return;

    model_->reset();
    started_ = false;
}

void Modifier::reinitInit() {
    if (model_) model_->init();
}

void Modifier::objectReinit() {
    // OBJ::reinit (0x632250's vt+0x1C, 0x6E9680's vt+0xCC): the first time the instance's init
    // (init() runs once); after it the pair the world's reinit runs, the callbacks hooked on it
    // freed first (0x63EBC0 -> 0x63E8F0), so an object a script initialises again starts over
    if (!initialised_) {
        init();
        return;
    }

    callbacksClear();
    reinit();
    reinitInit();
}

void Modifier::apply(f32 dt) {
    // 0x702FA0: the instance's vt+0x18 once, while the modifier's flag 0x10000000 is set (the
    // modifier's vt+0x1C, 0x7032B0, sets it after the instance's vt+0x10), then its update with
    // TIME's dt (unless the global pause bit, DAT_00D32724 +8 & 0x2000). [I] The flag is set from
    // the start (init(), which stands for the object's init calling the modifier's vt+0x1C).
    if (!model_) return;

    if (!started_) {
        started_ = true;
        model_->start();
    }

    model_->update(dt);
}

}  // namespace LyN::AiNative
