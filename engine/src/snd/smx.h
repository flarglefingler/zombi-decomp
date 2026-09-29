#pragma once

#include <string>
#include <vector>

#include "res/resource.h"
#include "snd/volume.h"

// Scene mixes (.smx, tag SMX_, version 0x100B; SLib type 5). Loader 0x5EA460: u16 group
// count, u16 version, then u32 tags until -1. The project's default mix, _Smx_Config.smx
// (default.cfg SND_SceneMix), defines the bus tree ("groups"): each group has a parent
// (mu_OutputId) and a level. Per-room .smx files (the SNF's layer-1 bank) override levels
// and set the reverb; those aren't applied yet. Format notes: docs/formats/sound.md.
namespace snd {

struct SceneMix {
    struct Group {
        bool defined = false;
        u32 id = 0;             // mapo_GroupDef[u]->mu_GroupId
        u32 output = 0;         // mu_OutputId: the parent group; >= 0x80000000 = the device
        Millibel level = 0;     // mi_GroupLevel
        std::string name;       // tag 10's name table, when the walk gets there
    };
    u16 version = 0;
    std::vector<Group> groups;  // by group index

    // The sum of the levels from `group` up to the master (a bus's effective level).
    Millibel chainLevel(u32 group) const;
    const Group* find(u32 id) const;
};

SceneMix parseSceneMix(const res::Resource& resource);  // throws core::LoadError

}  // namespace snd
