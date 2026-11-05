#include "nav/nmob/modifier.h"

#include <cstdlib>

#include "big/archive.h"
#include "navigation/editor_implementation.h"
#include "obj/game_object.h"
#include "obj/modifier_header.h"
#include "wor/objects.h"

namespace nav {

zd_NmobModifier::zd_NmobModifier(u32 key, u32 object, Nmob file)
    : obj::Modifier(kNmobClass, key, object), file_(file) {}

zd_NmobModifier::~zd_NmobModifier() {
    // 0x76BE20 -> EditorInterface vt+0x2C (0xBA0290).
    if (registered_) editor_->actorRemove(file_.id, this);
}

std::unique_ptr<zd_NmobModifier> zd_NmobModifier::load(const big::Library& library, u32 key, u32 object) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError(".nmo not in the archives");
    const res::Resource resource(std::move(*bytes));
    auto result = std::make_unique<zd_NmobModifier>(key, object, parseNmob(resource));
    result->appliedSet((obj::readModifierHeader(resource).flags & 1) != 0);
    return result;
}

std::unique_ptr<obj::Modifier> zd_NmobModifier::copy() const {
    // 0x76C630: copied components get a new actor id from CRT rand() (0x76C080).
    // [I] T31: the shared Windows CRT sequence is not mirrored; use the host draw.
    Nmob file = file_;
    file.id = u16(std::rand() & 0x7FFF);
    auto result = std::make_unique<zd_NmobModifier>(fileKey(), objectKey(), file);
    // The common modifier copy (0x63EB50) carries flags and the modifier id too.
    result->appliedSet(applied());
    result->renderedSet(rendered());
    result->setId(id());
    return result;
}

void zd_NmobModifier::enterWorld() {
    // 0x76C700: register once, then place from the owning object's matrix.
    if (!owner()) return;
    editor_ = owner()->world().navigationEditor();
    if (!editor_) return;
    if (!registered_) registered_ = editor_->actorAdd(file_.id, this, owner()->matrix);
    init();
}

void zd_NmobModifier::init() {
    // 0x76BFC0 -> 0x76C700 / 0x76CA70. Reinit restores the current frame too.
    active_ = registered_ && file_.affectedLayerMask && applied() && owner()->zd_ControlAppliedGet();
    if (active_) {
        frame_ = owner()->matrix;
        editor_->actorPlace(file_.id, this, frame_);
    }
}

void zd_NmobModifier::place() {
    // 0x76CA70 -> 0x76C5B0: exact frame placement precedes delayed obstacle updates.
    if (!registered_ || !owner()) return;
    frame_ = owner()->matrix;
    editor_->actorPlace(file_.id, this, frame_);
}

void zd_NmobModifier::stateChange(u32 flags) {
    if (flags & 2) place();  // vt+0x40, 0x76BE80
}

void zd_NmobModifier::zd_ApplyChanged(bool on, bool) {
    // 0x76BEA0: deactivate delayed updates; keep the registered actor/frame.
    if (on && !active_) init();
    else if (!on) active_ = false;
}

// 0x76CC10's delayed obstacle cutting/repair is distinct from the exact actor frame.
// [I] T31: it is not mirrored yet; timing/error fields remain read in Nmob's file.

}  // namespace nav
