#include "NavigationModifier/Nmob/modifier.h"

#include <cstdlib>
#include <chrono>

#include "BigFile/Archive.h"
#include "Gear/Math/CrtRand.h"
#include "Navigation/EditorImplementation.h"
#include "Objects/GameObject.h"
#include "Objects/modifier_header.h"
#include "Time/Time.h"
#include "World/Objects.h"

namespace LyN::NavigationModifier {
namespace {
const auto kSystemStart = std::chrono::steady_clock::now();
bool g_stepped = false;

f32 systemTime() {
    // 0x462670: elapsed high-resolution wall-clock seconds since process startup.
    // The platform replacement uses steady_clock instead of QueryPerformanceCounter.
    if (g_stepped) return LyN::Time::TIME_Get();  // [I] test-only, see nmobClockStepped
    return std::chrono::duration<f32>(std::chrono::steady_clock::now() - kSystemStart).count();
}

}  // namespace

void nmobClockStepped(bool on) { g_stepped = on; }


NmobModifier::NmobModifier(u32 key, u32 object, Nmob file)
    : LyN::Objects::Modifier(kNmobClass, key, object), file_(file) {}

NmobModifier::~NmobModifier() {
    // 0x76BE20 -> EditorInterface vt+0x2C (0xBA0290).
    if (registered_) editor_->actorRemove(file_.id, this);
}

std::unique_ptr<NmobModifier> NmobModifier::load(const LyN::BigFile::Library& library, u32 key, u32 object) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(".nmo not in the archives");
    const LyN::Resource::Resource resource(std::move(*bytes));
    auto result = std::make_unique<NmobModifier>(key, object, parseNmob(resource));
    result->appliedSet((LyN::Objects::readModifierHeader(resource).flags & 1) != 0);

    return result;
}

std::unique_ptr<LyN::Objects::Modifier> NmobModifier::copy() const {
    // 0x76C630: copied components get a new actor id from CRT rand() (0x76C080), the game thread's
    // sequence the gamecode's draws share (Gear/Math/CrtRand.h, T335). The creation (0x76CA00, from the
    // loader) draws one too, on the loader thread's own state, and the file's id replaces it.
    Nmob file = file_;
    file.id = u16(Gear::crtRand().next() & 0x7FFF);
    auto result = std::make_unique<NmobModifier>(fileKey(), objectKey(), file);

    // The common modifier copy (0x63EB50) carries flags and the modifier id too.
    result->appliedSet(applied());
    result->renderedSet(rendered());
    result->setId(id());

    return result;
}

void NmobModifier::enterWorld() {
    // 0x76C700: register once, then place from the owning object's matrix.
    if (!owner()) return;
    editor_ = owner()->world().navigationEditor();
    if (!editor_) return;
    if (!registered_) registered_ = editor_->actorAdd(file_.id, this, owner()->matrix);
    init();
}

void NmobModifier::init() {
    // 0x76BFC0 -> 0x76C700 / 0x76CA70. Reinit restores the current frame too.
    if (!owner()) return;
    active_ = registered_ && file_.affectedLayerMask && applied() && owner()->controlAppliedGet();
    delayed_.reset(owner()->matrix);
    if (active_) {
        frame_ = owner()->matrix;
        editor_->actorPlace(file_.id, this, frame_);
    }

    hasMeshes_ = editor_ && editor_->actorHasMeshes(file_.id);  // 0xB9F440
}

void NmobModifier::place() {
    // 0x76CA70: actors with riding meshes place their exact frame first (0x76C5B0).
    if (!registered_ || !owner()) return;
    if (hasMeshes_) {
        frame_ = owner()->matrix;
        editor_->actorPlace(file_.id, this, frame_);
    }

    // 0x76CC10 refreshes the spatial entries only after its error/time tests.
    // Pilot's 0x40C950 -> 0x40CAC0 removes/reinserts actor-owned meshes;
    // our candidate scan reads their live transformed bounds instead (T31).
    if (active_ && delayed_.take(owner()->matrix, systemTime(), file_))
        editor_->actorPlace(file_.id, this, delayed_.frame());
}

void NmobModifier::stateChange(u32 flags) {
    if (flags & 2) place();  // vt+0x38, 0x76BE80
}

void NmobModifier::applyChanged(bool on, bool) {
    // 0x76BEA0: deactivate delayed updates; keep the registered actor/frame.
    if (on && !active_)
        init();
    else if (!on)
        active_ = false;
}

}  // namespace LyN::NavigationModifier
