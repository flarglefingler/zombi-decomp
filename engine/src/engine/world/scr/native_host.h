#pragma once

#include "scr/evaluator.h"

namespace ai { class ClassRegistrator; }
namespace obj { class GameObject; }
namespace wor { class Objects; }

namespace scr {

// The object and modifier half of ZOMBI.exe 0x6688B0. This accepts the actual SCR stock, not an
// ai::Trigger reflection view. Unregistered methods return -1 as the PC dispatcher does.
class WorldNativeHost final : public NativeHost {
public:
    explicit WorldNativeHost(wor::Objects& world) : world_(world) {}
    i32 callAINative(u32 object, std::string_view name, std::span<u8> stock) override;

    // The same dispatcher with an already-resolved object, for checks and object references.
    static i32 callOnObject(obj::GameObject& object, const ai::ClassRegistrator& classes,
                            std::string_view name, std::span<u8> stock);

private:
    wor::Objects& world_;
};

}  // namespace scr
