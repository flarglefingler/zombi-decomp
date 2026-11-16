#pragma once

#include <vector>

#include "Abi/Navigation.h"
#include "Resource/ResourceContainer.h"

// The .nav (tag NAV_, version 17; resource type 0x93): the navigation world modifier's file, read by
// 0x76A690 (docs/formats/nav.md 2). The editor's generation settings, untraversable pins and area
// names are read and thrown away; what's kept is the owner object, the LyN navlinks, the master
// flag, the dynamic update's time slice and, when the navmesh was built, the Pilot blob, which
// navigation::EditorImplementation loads (NavigationModifier/NavModifier.h).
namespace LyN::NavigationModifier {

struct NavFile {
    u16 version = 0;          // the resource's (+0xA)
    u32 owner = 0;            // +0x44: the owner object's key (0 none)
    std::vector<navigation::LinkDescriptor> navlinks;  // +0x34: those of layer < 8 (0x76B9DE)
    u32 master = 0;           // +0xA4 m_isMasterNavmesh
    f32 timeSlice = 1.0f;     // +0xA0 m_DynNavmeshUpdateSuggestedTimeSlice
    u32 available = 0;        // +0x9C mb_NavmeshAvailable
    size_t blobOffset = 0;    // where the Pilot blob starts in section 1 (when available)
};

// Throws core::LoadError (a version below 6: older layouts, none shipped).
NavFile parse(const LyN::Resource::Resource& resource);

}  // namespace LyN::NavigationModifier
