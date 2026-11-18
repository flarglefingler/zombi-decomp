#include "AiNative/AiNativeModifier.h"

#include "AiNative/Engine.h"
#include "AiNative/UniverseConfig.h"
#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "Objects/Object.h"

// AiNativeModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AiNativeModifier.cpp               (no class of its own)
//   Instance.cpp                       (no class of its own)

namespace LyN::AiNative {

Modifier::Modifier(Component component, u32 fileKey, u32 objectKey)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), component_(std::move(component)) {
    // The apply flag from the file's (0x63EBC0: +0xC bit 2 from the header's bit 0): a modifier the
    // level switches on later (MDF_ControlApplySet: Exec_MdfActive, a cinematic's stop) starts off
    appliedSet((component_.headerFlags & 1) != 0);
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
    ::ai::Model* m = nullptr;
    try {
        const ReflectionFiles files(world.library(), component_.reflxKey, component_.className);
        m = create(&files.instance(), files.defaults());
    } catch (const std::exception& e) {
        Gear::logCoded("AI", Gear::Severity::Warning, 9001, "class instance %s: %s", component_.className.c_str(),
                       e.what());
    }

    if (!m) return;
    m->object = owner();
    m->modifier = handle();
    model_.reset(m);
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
    // 0x7032B0: the instance's values applied again (0x704790, 0x7043D0: [I] not mirrored, the
    // gamecode reads its values once), its vt+0x10, the flag 0x10000000 set (vt+0x18 at the next apply)
    //
    // It starts with the modifier's own init (0x63EBC0), instance or not: the apply flag (+0xC bit 2)
    // back at the file's (the header's bit 0). So a modifier a script switched off (Exec_MdfActive)
    // or a rabbids::Sequencer_LD that switched itself off once complete (0x10248A70) runs again
    // after WOR_Reinit: the Circus arena's sequencers after a death there. 0x63EBC0 frees the
    // modifier's callback list (0x63E8F0) before it reports the change (vt+0x9C), so no gamecode
    // callback hears it: none is run here.
    appliedSet((component_.headerFlags & 1) != 0);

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

namespace {
std::vector<u8> readFile(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    return std::move(*bytes);
}
}  // namespace

Component readComponent(const LyN::BigFile::Library& library, u32 aiKey) {
    const LyN::Resource::Resource resource(readFile(library, aiKey));
    resource.expectTag("AI");
    LyN::Resource::Reader r(resource.data());

    // The modifier header (0x6ECC80, like the .dyn's): magic, version (3: two more bytes),
    // flags, type, id, prefab key
    if (r.readU32() != 0xC0DEC0DEu) throw Gear::LoadError(".ai: no modifier header");
    if (r.readU16() == 3) r.skip(2);
    Component c;
    c.headerFlags = r.readU32();
    r.skip(2 + 2 + 4);
    r.skip(4);
    c.className = r.readString();
    for (const LyN::Resource::Ref& ref : resource.refs())
        if (ref.role == 0) c.reflxKey = ref.key;
    if (!c.reflxKey) throw Gear::LoadError(Gear::format(".ai %08X: no .reflx", aiKey));

    return c;
}

std::optional<Component> findComponent(const LyN::BigFile::Library& library, u32 objectKey,
                                       std::string_view className) {
    const LyN::Objects::Object o = LyN::Objects::parse(LyN::Resource::Resource(readFile(library, objectKey)));
    for (const LyN::Resource::Ref* ref : o.components(LyN::Objects::kComponentAi)) {
        Component c = readComponent(library, ref->key);
        if (className.empty() || c.className == className) return c;
    }

    return std::nullopt;
}

}  // namespace LyN::AiNative
