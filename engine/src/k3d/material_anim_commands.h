#pragma once

#include <functional>
#include <vector>

#include "core/types.h"

// The render command list (DAT_00D93CB0) as the material animations use it: the MATANIM natives post
// their messages to [0xD304BC] (the object at 0xD945E8, vtable 0xC6CEF0) through 0x477AF0 -> 0xB60BA0,
// and the render runs them in order at its next start (0xB60CF0 -> vt+4, 0x4EB250 by command), before
// it collects the views, so in the frame that posted them (as the texture projectors' commands,
// docs/gameplay/gore.md 6.3): 1 an instance registered with its render instance (0x4D1180),
// 4 SetFloat (0x4EAF10), 7 SetInt (0x4EAF40), 12 MATANIM_AddProjDesc (0x4EAF80). A get reads the
// instance at once, so a set and a get in the same frame read the value from before the set.
// docs/formats/material.md, Material animation instances. (The exe's other commands, 0 a material made
// again, 2, 3, 5, 6, 10 and 13, aren't mirrored.)
namespace k3d {

class zd_MatAnimCommands {
public:
    // A message for the next render's start; `target` is the render instance it names, so a render
    // instance that goes before then takes its messages with it (forget)
    void post(const void* target, std::function<void()> command) { pending_.push_back({target, std::move(command)}); }
    // 0xB60CF0: every message, in the order they were posted
    void run();
    void forget(const void* target);
    bool empty() const { return pending_.empty(); }

private:
    struct Message {
        const void* target;
        std::function<void()> command;
    };
    std::vector<Message> pending_;
};

}  // namespace k3d
