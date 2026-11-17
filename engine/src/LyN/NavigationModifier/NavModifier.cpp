#include "NavigationModifier/NavModifier.h"

#include <cstdlib>
#include <chrono>
#include <cmath>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "Navigation/Implementation.h"
#include "Objects/Object.h"
#include "World/World.h"
#include "Gear/Math/CrtRand.h"
#include "Objects/GameObject.h"
#include "Objects/modifier_header.h"
#include "Time/Time.h"
#include "World/Objects.h"

// NavModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   NavModifier.cpp                    (no class of its own)
//   NavFile.cpp                        (no class of its own)
//   nmob.cpp                           (no class of its own)
//   NavModifier.cpp                  (no class of its own)
//   NavModifier.cpp              (no class of its own)

namespace LyN::NavigationModifier {

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 key,
                                         LyN::Navigation::EditorImplementation& editor) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    const LyN::Resource::Resource resource(std::move(*bytes));
    std::unique_ptr<Modifier> m(new Modifier(key, parse(resource), editor));
    if (m->file_.owner) {
        auto ownerBytes = library.read(m->file_.owner);
        if (!ownerBytes) throw Gear::LoadError(Gear::format(".nav owner %08X is absent", m->file_.owner));
        m->ownerTransform_ = LyN::Objects::parse(LyN::Resource::Resource(std::move(*ownerBytes))).transform.matrix();
    }

    if (m->file_.available) {
        // the Pilot blob through EditorInterface vt+0xC (after 0xBAC6F0)
        LyN::Resource::Reader r(resource.data());
        r.skip(m->file_.blobOffset);
        if (!editor.loadBlob(r, &m->ids_))
            Gear::logCoded("Pilot", Gear::Severity::Warning, 9015,
                           "navigation modifier $k%08X (%s): its Pilot blob stopped at a mesh refused", key,
                           library.nameOf(key).c_str());
    }

    return m;
}

std::vector<std::unique_ptr<Modifier>> Modifier::loadWorld(const LyN::BigFile::Library& library, u32 worldKey,
                                                           LyN::Navigation::EditorImplementation& editor,
                                                           bool deferAttach) {
    std::vector<std::unique_ptr<Modifier>> out;
    try {
        auto bytes = library.read(worldKey);
        if (!bytes) throw Gear::LoadError("not in the archives");
        const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
        for (const LyN::Resource::Ref& ref : world.refs) {
            auto mdf = library.read(ref.key);
            if (!mdf) continue;
            const LyN::Resource::Resource list(std::move(*mdf));
            if (list.tag() != "MDF_") continue;
            for (const LyN::Resource::Ref& m : list.refs()) {
                if ((m.role & 0xFFFF) != kClass) continue;
                try {
                    out.push_back(load(library, m.key, editor));
                } catch (const std::exception& e) {
                    Gear::logCoded("Pilot", Gear::Severity::Warning, 9016, "navigation modifier $k%08X (%s): %s", m.key,
                                   library.nameOf(m.key).c_str(), e.what());
                }
            }
        }
    } catch (const std::exception& e) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9017, "world $k%08X (%s): %s", worldKey,
                       library.nameOf(worldKey).c_str(), e.what());
    }

    for (auto& m : out) m->afterLoading();
    if (!deferAttach)
        for (auto& m : out) m->attach();
    return out;
}

void Modifier::afterLoading() {
    // 0x769160 → 0x76A380
    loaded_ = true;
    if (file_.owner) editor_.place(ids_, ownerTransform_);  // 0x833CC0: the owner's matrix
    if (!file_.master) editor_.destroyStatic(ids_);
}

void Modifier::attach() {
    if (attached_) return;
    attached_ = true;

    // 0x7691C0: from version 16 the navlinks (0x76A570)
    if (file_.version > 15)
        for (navigation::LinkDescriptor d : file_.navlinks) {
            if (file_.owner) {
                const Gear::Vec3 origin = ownerTransform_.transformPoint({});
                for (auto& e : d.extremities) {
                    e.position = ownerTransform_.transformPoint(e.position);
                    e.position2 = ownerTransform_.transformPoint(e.position2);
                    e.normal = ownerTransform_.transformPoint(e.normal) - origin;
                }
            }

            editor_.navLinkAdd(d);
        }
    std::vector<u64> dropped;
    for (auto it = ids_.begin(); it != ids_.end();) {
        if (editor_.isValid(*it)) {
            ++it;
        } else {
            dropped.push_back(*it);
            it = ids_.erase(it);
        }
    }

    if (!dropped.empty()) editor_.release(dropped);
}

void Modifier::unload() {
    if (!ids_.empty()) editor_.release(ids_);
    ids_.clear();
}

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& r) {
    Gear::Vec3 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();

    return v;
}

}  // namespace

NavFile parse(const LyN::Resource::Resource& resource) {
    resource.expectTag("NAV_");
    NavFile f;
    f.version = u16(resource.version());
    const u16 v = f.version;
    if (v < 6) throw Gear::LoadError(Gear::format(".nav version %u isn't read (none shipped)", v));
    LyN::Resource::Reader r(resource.data());

    // the modifier header (0x6ECBB0): 0xC0DEC0DE, u16 4, u32 flags, u16 type 0x50, u16 id, u32 prefab
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError(".nav: no modifier header");
    r.skip(2 + 4 + 2 + 2 + 4);

    // maxNbLayers, then each layer's generation descriptor (0x76AFF8..0x76B639): skipped
    const u8 layers = r.readU8();
    for (u8 i = 0; i < layers; i++) {
        r.skip(27 * 4);           // useThisLayer .. useWall
        if (v > 8) {
            r.skip(5 * 4);        // numberOfwalls .. minNavmeshEdgeLength
            if (v < 0x11) r.skip(4);  // dummy
            r.skip(4);            // maxConvexAngle
        }

        r.skip(0x20);             // the layer's name
        if (v > 7) r.skip(4);     // generateCoverInfo
        if (v > 10) r.skip(4);    // useUNTR
    }

    r.skip(4 * 4);  // tileSize, mergeTiledMeshWhenPossible, usePhysicsModifiers, useColmapModifiers
    r.skip(4);      // the settings template (a reference from v7, m_settingsTemplateFileKey below)
    if (v > 6) {
        r.skip(4);  // m_updateCapturedNavmeshGeometryAfterNavmeshBuilding
        const u8 n = r.readU8();
        r.skip(size_t(n) * 4);  // the captured geometry's references
        r.skip(4 + 4);          // m_includeMovingNavmeshInCapturedNavmeshGeometry, the surface filter
    }

    if (v > 9) {
        const size_t at = r.pos();
        f.owner = resource.keyAt(at, r.readU32());  // big_RefSerializer → +0x44
    }

    r.skip(4 + 4 + 4);  // m_NavLinkDefaultParams.uniDirectional, .type, mb_nextNavLinkId

    // the LyN navlinks (0x76B89E..0x76B9FC), kept when their layer is below 8
    for (u32 n = r.readU32(); n; n--) {
        navigation::LinkDescriptor d;
        d.id = u64(r.readU32());
        d.id |= u64(r.readU32()) << 32;
        d.kind = v > 8 ? r.readU32() : 0;
        d.type = r.readU32();
        d.uniDirectional = r.readU32();
        d.layer = v > 1 ? r.readU8() : 0;
        for (auto& e : d.extremities) {
            e.surfaceType = r.readU32();
            e.position = readVec3(r);
            if (v > 8) e.position2 = readVec3(r);
            e.normal = readVec3(r);
        }

        if (d.layer < 8) f.navlinks.push_back(d);
    }

    if (v > 10)
        for (u32 n = r.readU32(); n; n--) r.skip(12 + 12 + 4);  // untraversable pins
    if (v > 11) f.master = r.readU32();
    if (v > 13) {
        const u8 n = r.readU8();
        r.skip(size_t(n) * 0x20);  // the area names
    }

    if (v > 2) f.timeSlice = r.readF32();
    f.available = r.readU32();
    f.blobOffset = r.pos();
    return f;
}

Nmob parseNmob(const LyN::Resource::Resource& resource) {
    resource.expectTag("NMOB");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError(".nmo: no modifier header");
    r.skip(2 + 4 + 2 + 2 + 4);
    Nmob n;
    n.id = r.readU16();
    n.minimumDelayToCheck = r.readF32();
    n.maxAllowedError = r.readF32();
    n.minimumDelayToApply = r.readF32();
    n.affectedLayerMask = r.readU32();
    if (r.remaining() != 0) throw Gear::LoadError(Gear::format(".nmo: %zu bytes left", r.remaining()));

    return n;
}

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

void DelayedPlacement::reset(const Gear::Mat4& frame) {
    // 0x76C850 / 0x76C700: clocks reset to zero, second matrix takes the owner.
    frame_ = frame;
    lastCheck_ = 0;
    lastPlacement_ = 0;
}

bool DelayedPlacement::take(const Gear::Mat4& frame, f32 now, const Nmob& tuning) {
    // 0x76CC10: both comparisons are strictly greater, including the exact-position timer.
    if (!(now - lastCheck_ > tuning.minimumDelayToCheck)) return false;
    lastCheck_ = now;

    // 0x76C090: compare the 3x3 basis, translation and three basis-w lanes;
    // the homogeneous bottom-right value is not compared.
    bool withinError = true;
    for (u32 axis = 0; axis < 3; axis++)
        for (u32 row = 0; row < 3; row++) {
            const u32 i = axis * 4 + row;
            if (tuning.maxAllowedError < std::fabs(frame_.m[i] - frame.m[i])) withinError = false;
        }
    for (u32 i : {3u, 7u, 11u, 12u, 13u, 14u})
        if (!(std::fabs(frame_.m[i] - frame.m[i]) <= tuning.maxAllowedError)) withinError = false;

    if (withinError) {
        if (!(now - lastPlacement_ > tuning.minimumDelayToApply)) return false;
        lastPlacement_ = now;  // updated even when 0x75D7B0 finds an identical matrix
        bool equal = true;
        for (u32 i = 0; i < 15; i++)
            if (frame_.m[i] != frame.m[i]) equal = false;
        if (equal) return false;
    } else {
        lastPlacement_ = now;
    }

    frame_ = frame;  // 0x476350, then 0x834030 and EditorInterface vt+0x3C
    return true;
}

}  // namespace LyN::NavigationModifier
