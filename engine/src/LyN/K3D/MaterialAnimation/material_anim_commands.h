#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "Gear/Core/Types.h"

// The render command list (DAT_00D93CB0) as the material animations use it: the MATANIM natives post
// their messages to [0xD304BC] (the object at 0xD945E8, vtable 0xC6CEF0) through 0x477AF0 -> 0xB60BA0,
// and the render runs them in order at its next start (0xB60CF0 -> vt+4, 0x4EB250 by command), before
// it collects the views, so in the frame that posted them (as the texture projectors' commands,
// docs/gameplay/gore.md 6.3): 1 an instance registered with its render instance (0x4D1180),
// 4 SetFloat (0x4EAF10), 7 SetInt (0x4EAF40), 12 MATANIM_AddProjDesc (0x4EAF80). A get reads the
// instance at once, so a set and a get in the same frame read the value from before the set.
// docs/formats/material.md, Material animation instances. (The exe's other commands, 0 a material made
// again, 2, 3, 5, 6, 10 and 13, aren't mirrored.)
namespace LyN::K3D {

class MatAnimInstance;

class MatAnimCommands {
public:
    // A message for the next render's start; `target` is the render instance it names, so a render
    // instance that goes before then takes its messages with it (forget)
    void post(const void* target, std::function<void()> command) {
        Message m;
        m.target = target;
        m.command = std::move(command);
        pending_.push_back(std::move(m));
    }

    // The sets the scripts and the AI make every frame (4 SetFloat, 7 SetInt, and SetFloat4), as messages of their own
    // that hold the instance and the values (a std::function would allocate for each); `instance` is the target.
    void postSetFloat(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, f32 value);
    void postSetFloat4(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, const f32 value[4]);
    void postSetInt(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, i32 value);

    // A message to a function with three words, for the generators' (the shape sprite generator's rate and switch)
    using WordsFunction = void (*)(void* context, u32 a, u32 b, u32 c);
    void postWords(const void* target, WordsFunction function, void* context, u32 a, u32 b, u32 c);

    // 0xB60CF0: every message, in the order they were posted
    void run();
    void forget(const void* target);
    bool empty() const { return pending_.empty(); }

private:
    struct Message {
        enum class Kind : u8 { Call, SetFloat, SetFloat4, SetInt, Words };
        const void* target = nullptr;
        Kind kind = Kind::Call;
        std::function<void()> command;               // Call
        std::shared_ptr<MatAnimInstance> instance;   // the sets: kept until the message has run
        u32 level = 0, param = 0;
        f32 floats[4] = {};
        i32 integer = 0;
        WordsFunction function = nullptr;  // Words: function(context, level, param, integer as words)
        void* context = nullptr;
    };

    std::vector<Message> pending_;
    std::vector<Message> spare_;  // run()'s list, emptied: its storage is the next frame's pending_
};

}  // namespace LyN::K3D
