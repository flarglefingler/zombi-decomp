#include "k3d/material_anim/material_anim_commands.h"

#include <algorithm>

namespace k3d {

void zd_MatAnimCommands::run() {
    // 0xB60CF0 runs the list up to its end as it was when it started (each message's target's
    // vt+8), so a message posted meanwhile waits for the next render
    std::vector<Message> messages;
    messages.swap(pending_);
    for (Message& m : messages) m.command();
}

void zd_MatAnimCommands::forget(const void* target) {
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const Message& m) { return m.target == target; }),
                   pending_.end());
}

}  // namespace k3d
