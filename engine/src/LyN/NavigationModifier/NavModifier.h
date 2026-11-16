#pragma once

#include <memory>
#include <vector>

#include "NavigationModifier/NavFile.h"

namespace LyN::BigFile {
class Library;
}
namespace LyN::Navigation {
class EditorImplementation;
}

// The navigation world modifier (class 0x50, "ViD_ENGTYPE_NAVigation", "NAV", "Navmesh by Pilot";
// registered at 0x6CBC46 with resource type 0x93; 0xB0 bytes, constructor 0x768AB0, vtable
// 0xCA57B8): a world's .nav, listed in its .mdf with role (index << 16) | 0x50. Its load registers
// the navmeshes at once (one per generated layer); when the world has loaded, a non-master .nav
// destroys its meshes again, so a level state's navigation is its master .navs' meshes
// (docs/formats/nav.md 3).
namespace LyN::NavigationModifier {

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
    bool loaded_ = false;   // +0xA8
};

}  // namespace LyN::NavigationModifier
