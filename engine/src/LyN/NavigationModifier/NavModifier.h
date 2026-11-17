#pragma once

#include <memory>
#include <vector>

#include "Abi/Navigation.h"
#include "Resource/ResourceContainer.h"
#include "Objects/ObjectModifier.h"
#include "Gear/Math/Math.h"

// NavModifier (header): the navigation world modifier and the navmesh mobile obstacle, with their file readers.
//   NavFile / parse         the .nav file (tag NAV_), reduced to the fields the engine keeps, and its reader
//   Nmob / parseNmob        the .nmo file (tag NMOB): the Pilot actor an object is, and its reader
//   Modifier                the navigation world modifier (class 0x50): one per .nav of a world
//   DelayedPlacement        the NMOB's second matrix and its two check clocks (when to place the actor again)
//   NmobModifier            the NMOB object modifier (class 0x51): registers the actor and keeps it placed
// Docs: docs/formats/nav.md sections 2 to 4.
// Was: NavModifier.h / NavModifier.cpp (the navigation world modifier, class 0x50), NavFile.h / NavFile.cpp
// (the .nav reader), nmob.h / nmob.cpp (the .nmo reader, class 0x51), nmob_modifier.h / nmob_modifier.cpp
// (the NMOB object modifier), delayed_placement.h / delayed_placement.cpp (its delayed placement).

namespace LyN::NavigationModifier {

// The .nav (tag NAV_, version 17; resource type 0x93): the navigation world modifier's file, read by
// 0x76A690 (docs/formats/nav.md 2). The editor's generation settings, untraversable pins and area
// names are read and thrown away; what's kept is the owner object, the LyN navlinks, the master
// flag, the dynamic update's time slice and, when the navmesh was built, the Pilot blob, which
// navigation::EditorImplementation loads (NavigationModifier/NavModifier.h).
struct NavFile {
    u16 version = 0;                                   // the resource's (+0xA)
    u32 owner = 0;                                     // +0x44: the owner object's key (0 none)
    std::vector<navigation::LinkDescriptor> navlinks;  // +0x34: those of layer < 8 (0x76B9DE)
    u32 master = 0;                                    // +0xA4 m_isMasterNavmesh
    f32 timeSlice = 1.0f;                              // +0xA0 m_DynNavmeshUpdateSuggestedTimeSlice
    u32 available = 0;                                 // +0x9C mb_NavmeshAvailable
    size_t blobOffset = 0;                             // where the Pilot blob starts in section 1 (when available)
};

// Throws core::LoadError (a version below 6: older layouts, none shipped).
NavFile parse(const LyN::Resource::Resource& resource);

// The navmesh mobile obstacle (.nmo, tag NMOB, resource type 148; an object modifier of class 0x51,
// "ViD_ENGTYPE_NavmeshMOB", "Navmesh Mobile Obstacle", 0x110 bytes, constructor 0x76BC90; loader
// 0x76C890): the Pilot actor an object is, which the navmeshes of the same actor id ride (the Ravens
// Flat elevator's two in BrickLane_CommonRavensFlat.nav; docs/formats/nav.md 4). At AfterLoading
// (0x76C700) it makes the actor (EditorInterface vt+0x28) and pushes its object's matrix (vt+0x3C).
// The live modifier and its delayed spatial refresh are in NavigationModifier/Nmob/.
constexpr u16 kNmobClass = 0x51;

struct Nmob {
    u16 id = 0;                   // +0x30 m_id: the Pilot actor's id
    f32 minimumDelayToCheck = 0;  // +0xD0 m_MinimumDelayToCheckToApplyToNavmesh
    f32 maxAllowedError = 0;      // +0xD4 m_MaxAllowedErrorBeforeApplyToNavmesh
    f32 minimumDelayToApply = 0;  // +0xD8 m_MinimumDelayToApplyExactPositionToNavmesh
    u32 affectedLayerMask = 0;    // +0x108 m_affectedLayerMask: bit i, layer i
};

// Throws core::LoadError.
Nmob parseNmob(const LyN::Resource::Resource& resource);

}  // namespace LyN::NavigationModifier

namespace LyN::BigFile {
class Library;
}
namespace LyN::Navigation {
class EditorImplementation;
}

namespace LyN::NavigationModifier {

// The navigation world modifier (class 0x50, "ViD_ENGTYPE_NAVigation", "NAV", "Navmesh by Pilot";
// registered at 0x6CBC46 with resource type 0x93; 0xB0 bytes, constructor 0x768AB0, vtable
// 0xCA57B8): a world's .nav, listed in its .mdf with role (index << 16) | 0x50. Its load registers
// the navmeshes at once (one per generated layer); when the world has loaded, a non-master .nav
// destroys its meshes again, so a level state's navigation is its master .navs' meshes
// (docs/formats/nav.md 3).
constexpr u16 kClass = 0x50;

class Modifier {
public:
    // The load (0x76A690): the file read, its Pilot blob into the navmesh manager (EditorInterface
    // vt+0xC) and the ids kept (+0x8C). Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 key,
                                          LyN::Navigation::EditorImplementation& editor);

    // The world's .nav modifiers in its .mdf's order, each loaded, then its AfterLoading and Attach
    // run, as the world's load does (0x60E2F0: vt+0xC0 then vt+0xC4). A .nav that can't be read is
    // logged and skipped.
    static std::vector<std::unique_ptr<Modifier>> loadWorld(const LyN::BigFile::Library& library, u32 worldKey,
                                                            LyN::Navigation::EditorImplementation& editor,
                                                            bool deferAttach = false);

    // vt+0xC0 (0x769160): the owner resolved, the meshes placed by its matrix (EditorInterface
    // vt+0x3C/+0x58; the Nursery's master owner is not at the origin, docs/formats/nav.md), and
    // a non-master .nav's meshes that ride no actor destroyed (vt+0x20)
    void afterLoading();

    // vt+0xC4 (0x7691C0): the LyN navlinks added (0x76A570, EditorInterface vt+0x60; [I] not moved
    // by the owner's matrix), the ids no longer valid dropped and released (vt+0x10, vt+0x14)
    void attach();

    // [I] The world's unload (an area change, 0x610FD0): its meshes released (EditorInterface vt+0x14).
    // The destructor (0x769120 -> 0x768FF0) hands EditorInterface vt+0x54 (0xBA0350) its listener
    // (found in the registry, told, deleted) and frees its two lists (0x768F60, 0x768ED0); it releases
    // no mesh, so what releases a dropped world's in the exe isn't found (docs/deviations.md T80)
    void unload();

    u32 key() const { return key_; }
    bool master() const { return file_.master != 0; }
    const NavFile& file() const { return file_; }
    const std::vector<u64>& meshIds() const { return ids_; }

private:
    Modifier(u32 key, NavFile file, LyN::Navigation::EditorImplementation& editor)
        : key_(key), file_(std::move(file)), editor_(editor) {}

    u32 key_ = 0;
    NavFile file_;
    LyN::Navigation::EditorImplementation& editor_;
    std::vector<u64> ids_;  // +0x8C
    Gear::Mat4 ownerTransform_;
    bool attached_ = false;
    bool loaded_ = false;  // +0xA8
};

// NMOB's second matrix (+0x88) and its two check clocks (+0xC8/+0xCC).
class DelayedPlacement {
public:
    void reset(const Gear::Mat4& frame);
    bool take(const Gear::Mat4& frame, f32 now, const Nmob& tuning);
    const Gear::Mat4& frame() const { return frame_; }

private:
    Gear::Mat4 frame_;
    f32 lastCheck_ = 0;
    f32 lastPlacement_ = 0;
};

// [I] Test-only: the clock the NMOB's delayed placement reads (0x462670, QueryPerformanceCounter
// seconds since start-up) follows the game clock (TIME_Get) rather than the wall clock, so that a
// headless or offscreen run's navmesh placements come on the same frames whatever the machine's load
// (docs/engine.md, Headless determinism; deviations.md T311). The window keeps the wall clock.
void nmobClockStepped(bool on);

// NMOB object modifier, vtable 0xCA64D8 (constructor 0x76BC90).
class NmobModifier final : public LyN::Objects::Modifier {
public:
    NmobModifier(u32 key, u32 object, Nmob file);
    ~NmobModifier() override;
    static std::unique_ptr<NmobModifier> load(const LyN::BigFile::Library& library, u32 key, u32 object);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;
    void enterWorld() override;
    void init() override;
    void stateChange(u32 flags) override;
    void applyChanged(bool on, bool flag) override;

private:
    void place();
    Nmob file_;
    LyN::Navigation::EditorImplementation* editor_ = nullptr;
    bool registered_ = false;
    bool active_ = false;
    Gear::Mat4 frame_;
    DelayedPlacement delayed_;
    bool hasMeshes_ = false;
};

}  // namespace LyN::NavigationModifier
