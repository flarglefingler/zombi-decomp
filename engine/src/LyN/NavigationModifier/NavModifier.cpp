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

// NavModifier (source): the navigation world modifier (class 0x50) and the navmesh mobile obstacle (class 0x51).
//   parse / NavFile           reads a .nav (tag NAV_) down to the fields the engine keeps (0x76A690)
//   Modifier                  loads a world's .nav files, hands their Pilot blobs to the navmesh manager, places the
//                             meshes by the owner's matrix on AfterLoading and adds the navlinks on Attach
//   parseNmob / Nmob          reads a .nmo (tag NMOB)
//   NmobModifier              makes the Pilot actor of its object and keeps it placed (0x76C700, 0x76CA70)
//   DelayedPlacement          decides when the actor's exact frame is pushed again (0x76CC10)
// Docs: docs/formats/nav.md sections 2 to 4.
// Was: NavModifier.cpp (the navigation world modifier, class 0x50), NavFile.cpp (the .nav reader), nmob.cpp
// (the .nmo reader, class 0x51), nmob_modifier.cpp (the NMOB object modifier), delayed_placement.cpp (its
// delayed placement).

namespace LyN::NavigationModifier {

namespace {

// The header every modifier file starts with (0x6ECBB0): 0xC0DEC0DE, u16 4, u32 flags, u16 type, u16 id, u32 prefab.
constexpr u32 kModifierMagic = 0xC0DEC0DE;

// What follows the magic: version, flags, type, id, prefab.
constexpr size_t kModifierHeaderRestSize = 2 + 4 + 2 + 2 + 4;

// [I] The header's flags word: bit 0 is the modifier's applied state (NmobModifier::load passes it to appliedSet).
constexpr u32 kHeaderFlagApplied = 1;

// A world's .mdf lists a modifier with the role (index << 16) | class: the low half is the class.
constexpr u32 kRoleClassMask = 0xFFFF;

// The .nav versions (docs/formats/nav.md 2) at which a field appears (or, for kVersionNoLayerDummy, disappears).
// The fields are read by 0x76A690 (loader, 0x76AFF8..0x76B639 for the layer descriptors).
constexpr int kMinimumVersion = 6;           // older single-layer layouts are not read (none shipped)
constexpr int kVersionNavlinkLayer = 2;      // the navlink's layer byte
constexpr int kVersionTimeSlice = 3;         // m_DynNavmeshUpdateSuggestedTimeSlice
constexpr int kVersionCapturedGeometry = 7;  // the captured navmesh geometry settings
constexpr int kVersionCoverInfo = 8;         // the layer's generateCoverInfo
constexpr int kVersionLayerWalls = 9;        // the layer's wall settings (numberOfwalls .. minNavmeshEdgeLength)
constexpr int kVersionNavlinkKind = 9;       // the navlink's kind and position2
constexpr int kVersionOwner = 10;            // the owner object reference
constexpr int kVersionUseUntr = 11;          // the layer's useUNTR
constexpr int kVersionPins = 11;             // the untraversable pins
constexpr int kVersionMaster = 12;           // m_isMasterNavmesh
constexpr int kVersionAreaNames = 14;        // the area names
constexpr int kVersionNavlinks = 16;         // Attach adds the navlinks only from here (0x7691C0)
constexpr int kVersionNoLayerDummy = 0x11;   // the layer's dummy word is gone from here

// The sizes of what the reader skips (docs/formats/nav.md 2); every generation value is read and thrown away.
constexpr size_t kWordSize = 4;                   // one u32 / f32 / bool word
constexpr size_t kLayerBaseSize = 27 * 4;         // useThisLayer .. useWall
constexpr size_t kLayerWallSettingsSize = 5 * 4;  // numberOfwalls .. minNavmeshEdgeLength
constexpr size_t kLayerNameSize = 0x20;           // the layer's name (no label)
constexpr size_t kReferenceSize = 4;              // one object reference
constexpr size_t kPinSize = 12 + 12 + 4;          // position, normal, layer mask
constexpr size_t kAreaNameSize = 0x20;            // char[32]

// tileSize, mergeTiledMeshWhenPossible, usePhysicsModifiers, useColmapModifiers
constexpr size_t kTileSettingsSize = 4 * 4;

// m_NavLinkDefaultParams.uniDirectional, .type, mb_nextNavLinkId
constexpr size_t kNavLinkDefaultParamsSize = 4 + 4 + 4;

// The LyN navlinks (0x76B89E..0x76B9FC) are kept when their layer is below this (0x76B9DE).
constexpr int kNavlinkLayerLimit = 8;

// The NMOB's delayed placement compares the 3x3 basis and the translation of the two matrices (0x76C090).
constexpr u32 kBasisSize = 3;              // axes and rows of the basis
constexpr u32 kMatrixColumnStride = 4;     // a 4x4 matrix's axis starts every four values
constexpr u32 kComparedMatrixValues = 15;  // all but the homogeneous bottom-right value (index 15)

// NmobModifier::stateChange (vt+0x38, 0x76BE80): the flag that asks for the actor to be placed.
constexpr u32 kStateChangePlace = 2;

// CRT rand() answers 15 bits (0..0x7FFF): the range of a new actor id (0x76C080).
constexpr u32 kCrtRandMask = 0x7FFF;

Gear::Vec3 readVec3(LyN::Resource::Reader& reader) {
    Gear::Vec3 vector;
    vector.x = reader.readF32();
    vector.y = reader.readF32();
    vector.z = reader.readF32();

    return vector;
}

const auto kSystemStart = std::chrono::steady_clock::now();
bool gameClockStepped = false;

f32 systemTime() {
    // 0x462670: elapsed high-resolution wall-clock seconds since process startup.
    // The platform replacement uses steady_clock instead of QueryPerformanceCounter.
    if (gameClockStepped) return LyN::Time::TIME_Get();  // [I] test-only, see nmobClockStepped
    return std::chrono::duration<f32>(std::chrono::steady_clock::now() - kSystemStart).count();
}

}  // namespace

// The navigation world modifier (class 0x50)

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 key,
                                         LyN::Navigation::EditorImplementation& editor) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    const LyN::Resource::Resource resource(std::move(*bytes));
    std::unique_ptr<Modifier> modifier(new Modifier(key, parse(resource), editor));

    if (modifier->file_.owner) {
        auto ownerBytes = library.read(modifier->file_.owner);
        if (!ownerBytes) throw Gear::LoadError(Gear::format(".nav owner %08X is absent", modifier->file_.owner));
        modifier->ownerTransform_ =
            LyN::Objects::parse(LyN::Resource::Resource(std::move(*ownerBytes))).transform.matrix();
    }

    if (modifier->file_.available) {
        // the Pilot blob through EditorInterface vt+0xC (after 0xBAC6F0)
        LyN::Resource::Reader blobReader(resource.data());
        blobReader.skip(modifier->file_.blobOffset);
        if (!editor.loadBlob(blobReader, &modifier->ids_))
            Gear::logCoded("Pilot", Gear::Severity::Warning, 9015,
                           "navigation modifier $k%08X (%s): its Pilot blob stopped at a mesh refused", key,
                           library.nameOf(key).c_str());
    }

    return modifier;
}

std::vector<std::unique_ptr<Modifier>> Modifier::loadWorld(const LyN::BigFile::Library& library, u32 worldKey,
                                                           LyN::Navigation::EditorImplementation& editor,
                                                           bool deferAttach) {
    std::vector<std::unique_ptr<Modifier>> modifiers;
    try {
        auto bytes = library.read(worldKey);
        if (!bytes) throw Gear::LoadError("not in the archives");
        const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));

        for (const LyN::Resource::Ref& worldRef : world.refs) {
            auto mdfBytes = library.read(worldRef.key);
            if (!mdfBytes) continue;
            const LyN::Resource::Resource modifierList(std::move(*mdfBytes));
            if (modifierList.tag() != "MDF_") continue;

            for (const LyN::Resource::Ref& modifierRef : modifierList.refs()) {
                if ((modifierRef.role & kRoleClassMask) != kClass) continue;
                try {
                    modifiers.push_back(load(library, modifierRef.key, editor));
                } catch (const std::exception& error) {
                    Gear::logCoded("Pilot", Gear::Severity::Warning, 9016, "navigation modifier $k%08X (%s): %s",
                                   modifierRef.key, library.nameOf(modifierRef.key).c_str(), error.what());
                }
            }
        }
    } catch (const std::exception& error) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9017, "world $k%08X (%s): %s", worldKey,
                       library.nameOf(worldKey).c_str(), error.what());
    }

    for (auto& modifier : modifiers) modifier->afterLoading();

    if (!deferAttach) {
        for (auto& modifier : modifiers) modifier->attach();
    }

    return modifiers;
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
    if (file_.version >= kVersionNavlinks) {
        for (navigation::LinkDescriptor link : file_.navlinks) {
            if (file_.owner) {
                const Gear::Vec3 origin = ownerTransform_.transformPoint({});
                for (auto& extremity : link.extremities) {
                    extremity.position = ownerTransform_.transformPoint(extremity.position);
                    extremity.position2 = ownerTransform_.transformPoint(extremity.position2);
                    extremity.normal = ownerTransform_.transformPoint(extremity.normal) - origin;
                }
            }

            editor_.navLinkAdd(link);
        }
    }

    std::vector<u64> dropped;
    for (auto idIterator = ids_.begin(); idIterator != ids_.end();) {
        if (editor_.isValid(*idIterator)) {
            ++idIterator;
        } else {
            dropped.push_back(*idIterator);
            idIterator = ids_.erase(idIterator);
        }
    }

    if (!dropped.empty()) editor_.release(dropped);
}

void Modifier::unload() {
    if (!ids_.empty()) editor_.release(ids_);
    ids_.clear();
}

// The .nav reader (loader 0x76A690, docs/formats/nav.md 2)

NavFile parse(const LyN::Resource::Resource& resource) {
    resource.expectTag("NAV_");
    NavFile file;
    file.version = u16(resource.version());
    const u16 version = file.version;
    if (version < kMinimumVersion)
        throw Gear::LoadError(Gear::format(".nav version %u isn't read (none shipped)", version));
    LyN::Resource::Reader reader(resource.data());

    // the modifier header (0x6ECBB0): 0xC0DEC0DE, u16 4, u32 flags, u16 type 0x50, u16 id, u32 prefab
    if (reader.readU32() != kModifierMagic) throw Gear::LoadError(".nav: no modifier header");
    reader.skip(kModifierHeaderRestSize);

    // maxNbLayers, then each layer's generation descriptor (0x76AFF8..0x76B639): skipped
    const u8 layerCount = reader.readU8();
    for (u8 i = 0; i < layerCount; i++) {
        reader.skip(kLayerBaseSize);  // useThisLayer .. useWall
        if (version >= kVersionLayerWalls) {
            reader.skip(kLayerWallSettingsSize);  // numberOfwalls .. minNavmeshEdgeLength
            if (version < kVersionNoLayerDummy) reader.skip(kWordSize);  // dummy
            reader.skip(kWordSize);  // maxConvexAngle
        }

        reader.skip(kLayerNameSize);  // the layer's name
        if (version >= kVersionCoverInfo) reader.skip(kWordSize);  // generateCoverInfo
        if (version >= kVersionUseUntr) reader.skip(kWordSize);  // useUNTR
    }

    reader.skip(kTileSettingsSize);  // tileSize, mergeTiledMeshWhenPossible, usePhysicsModifiers, useColmapModifiers
    reader.skip(kReferenceSize);  // the settings template (a reference from v7, m_settingsTemplateFileKey below)
    if (version >= kVersionCapturedGeometry) {
        reader.skip(kWordSize);  // m_updateCapturedNavmeshGeometryAfterNavmeshBuilding
        const u8 capturedCount = reader.readU8();
        reader.skip(size_t(capturedCount) * kReferenceSize);  // the captured geometry's references
        reader.skip(kWordSize + kWordSize);  // m_includeMovingNavmeshInCapturedNavmeshGeometry, the surface filter
    }

    if (version >= kVersionOwner) {
        const size_t at = reader.pos();
        file.owner = resource.keyAt(at, reader.readU32());  // big_RefSerializer → +0x44
    }

    reader.skip(kNavLinkDefaultParamsSize);  // m_NavLinkDefaultParams.uniDirectional, .type, mb_nextNavLinkId

    // the LyN navlinks (0x76B89E..0x76B9FC), kept when their layer is below 8
    for (u32 remaining = reader.readU32(); remaining; remaining--) {
        navigation::LinkDescriptor link;
        link.id = u64(reader.readU32());
        link.id |= u64(reader.readU32()) << 32;
        link.kind = version >= kVersionNavlinkKind ? reader.readU32() : 0;
        link.type = reader.readU32();
        link.uniDirectional = reader.readU32();
        link.layer = version >= kVersionNavlinkLayer ? reader.readU8() : 0;
        for (auto& extremity : link.extremities) {
            extremity.surfaceType = reader.readU32();
            extremity.position = readVec3(reader);
            if (version >= kVersionNavlinkKind) extremity.position2 = readVec3(reader);
            extremity.normal = readVec3(reader);
        }

        if (link.layer < kNavlinkLayerLimit) file.navlinks.push_back(link);
    }

    if (version >= kVersionPins) {
        for (u32 remaining = reader.readU32(); remaining; remaining--) reader.skip(kPinSize);  // untraversable pins
    }

    if (version >= kVersionMaster) file.master = reader.readU32();
    if (version >= kVersionAreaNames) {
        const u8 areaCount = reader.readU8();
        reader.skip(size_t(areaCount) * kAreaNameSize);  // the area names
    }

    if (version >= kVersionTimeSlice) file.timeSlice = reader.readF32();
    file.available = reader.readU32();
    file.blobOffset = reader.pos();
    return file;
}

// The .nmo reader and the NMOB object modifier (class 0x51)

Nmob parseNmob(const LyN::Resource::Resource& resource) {
    resource.expectTag("NMOB");
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kModifierMagic) throw Gear::LoadError(".nmo: no modifier header");
    reader.skip(kModifierHeaderRestSize);

    Nmob nmob;
    nmob.id = reader.readU16();
    nmob.minimumDelayToCheck = reader.readF32();
    nmob.maxAllowedError = reader.readF32();
    nmob.minimumDelayToApply = reader.readF32();
    nmob.affectedLayerMask = reader.readU32();
    if (reader.remaining() != 0) throw Gear::LoadError(Gear::format(".nmo: %zu bytes left", reader.remaining()));

    return nmob;
}

void nmobClockStepped(bool on) { gameClockStepped = on; }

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
    result->appliedSet((LyN::Objects::readModifierHeader(resource).flags & kHeaderFlagApplied) != 0);

    return result;
}

std::unique_ptr<LyN::Objects::Modifier> NmobModifier::copy() const {
    // 0x76C630: copied components get a new actor id from CRT rand() (0x76C080), the game thread's
    // sequence the gamecode's draws share (Gear/Math/CrtRand.h, T335). The creation (0x76CA00, from the
    // loader) draws one too, on the loader thread's own state, and the file's id replaces it.
    Nmob file = file_;
    file.id = u16(Gear::crtRand().next() & kCrtRandMask);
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
    if (flags & kStateChangePlace) place();  // vt+0x38, 0x76BE80
}

void NmobModifier::applyChanged(bool on, bool) {
    // 0x76BEA0: deactivate delayed updates; keep the registered actor/frame.
    if (on && !active_)
        init();
    else if (!on)
        active_ = false;
}

// The NMOB's delayed placement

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
    for (u32 axis = 0; axis < kBasisSize; axis++) {
        for (u32 row = 0; row < kBasisSize; row++) {
            const u32 i = axis * kMatrixColumnStride + row;
            if (tuning.maxAllowedError < std::fabs(frame_.m[i] - frame.m[i])) withinError = false;
        }
    }

    // The three basis-w lanes (indices 3, 7, 11) and the translation (12, 13, 14).
    for (u32 i : {3u, 7u, 11u, 12u, 13u, 14u}) {
        if (!(std::fabs(frame_.m[i] - frame.m[i]) <= tuning.maxAllowedError)) withinError = false;
    }

    if (withinError) {
        if (!(now - lastPlacement_ > tuning.minimumDelayToApply)) return false;
        lastPlacement_ = now;  // updated even when 0x75D7B0 finds an identical matrix

        bool equal = true;
        for (u32 i = 0; i < kComparedMatrixValues; i++) {
            if (frame_.m[i] != frame.m[i]) equal = false;
        }

        if (equal) return false;
    } else {
        lastPlacement_ = now;
    }

    frame_ = frame;  // 0x476350, then 0x834030 and EditorInterface vt+0x3C
    return true;
}

}  // namespace LyN::NavigationModifier
