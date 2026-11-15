#include "k3d/material_anim/material_anim_commands.h"

#include <algorithm>

#include "k3d/material_anim/material_anim.h"

namespace k3d {

void zd_MatAnimCommands::postSetFloat(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, f32 value) {
    Message m;
    m.target = instance.get();
    m.kind = Message::Kind::SetFloat;
    m.instance = std::move(instance);
    m.level = level;
    m.param = param;
    m.floats[0] = value;
    pending_.push_back(std::move(m));
}

void zd_MatAnimCommands::postSetFloat4(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param,
                                       const f32 value[4]) {
    Message m;
    m.target = instance.get();
    m.kind = Message::Kind::SetFloat4;
    m.instance = std::move(instance);
    m.level = level;
    m.param = param;
    std::copy(value, value + 4, m.floats);
    pending_.push_back(std::move(m));
}

void zd_MatAnimCommands::postSetInt(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, i32 value) {
    Message m;
    m.target = instance.get();
    m.kind = Message::Kind::SetInt;
    m.instance = std::move(instance);
    m.level = level;
    m.param = param;
    m.integer = value;
    pending_.push_back(std::move(m));
}

void zd_MatAnimCommands::postWords(const void* target, WordsFunction function, void* context, u32 a, u32 b, u32 c) {
    Message m;
    m.target = target;
    m.kind = Message::Kind::Words;
    m.function = function;
    m.context = context;
    m.level = a;
    m.param = b;
    m.integer = i32(c);
    pending_.push_back(std::move(m));
}

void zd_MatAnimCommands::run() {
    // 0xB60CF0 runs the list up to its end as it was when it started (each message's target's
    // vt+8), so a message posted meanwhile waits for the next render. The list that ran is kept, emptied, for the
    // next one (a run reached from inside a message finds it taken and makes its own).
    std::vector<Message> messages = std::move(spare_);
    messages.clear();
    messages.swap(pending_);
    for (Message& m : messages) {
        switch (m.kind) {
            case Message::Kind::Call:
                m.command();
                break;
            case Message::Kind::SetFloat:
                m.instance->setFloat(m.level, m.param, m.floats[0]);
                break;
            case Message::Kind::SetFloat4:
                m.instance->setFloat4(m.level, m.param, m.floats);
                break;
            case Message::Kind::SetInt:
                m.instance->setInt(m.level, m.param, m.integer);
                break;
            case Message::Kind::Words:
                m.function(m.context, m.level, m.param, u32(m.integer));
                break;
        }
    }
    messages.clear();
    spare_ = std::move(messages);
}

void zd_MatAnimCommands::forget(const void* target) {
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const Message& m) { return m.target == target; }),
                   pending_.end());
}

}  // namespace k3d
