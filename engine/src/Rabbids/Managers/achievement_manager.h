#pragma once

#include <vector>
#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

namespace rabbids {

// 0x102B1770, vtable 0x1034AEF8, AIManager +0x6C.
class AchievementManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AchievementManager";
    explicit AchievementManager(const reflx::View& values);
    ~AchievementManager() override;
    static AchievementManager* instance();

    void worldInit();                       // vt+0x48, 0x102B1260
    void managerUpdate(f32 dt);                    // vt+0x4C, 0x102B14C0
    void structSet(const reflx::View& values); // 0x102428B0 / 0x10243520
    void award(u32 index);                  // 0x102B12E0
    void killsCheck(u32 kills);             // 0x102B13D0
    void itemCheck(i32 type);               // 0x102B1310
    u32 earned() const { return earned_; }
    void restore(u32 saved);                // 0x101BE4F0 -> 0x102B1610

private:
    struct Object {
        bool active = false;
        u32 key = 0;
    };

    struct Entry {
        bool active = false;
        u32 name = 0;
        i32 type = 0;
        u32 pounds = 0, currentCombos = 0, combos = 0, comboMultiplier = 0;
        i32 kills = 0;
        f32 fever = 0, lastFever = 0;
        std::vector<Object> objects;
    };

    std::vector<Entry> entries_;
    f32 displayDuration_ = 0;  // reflected +0x40; the PC notification uses literal 2 instead
    f32 displayTimer_ = -1;   // +0x4C
    u32 current_ = 0;         // +0x58
    u32 earned_ = 0;          // +0x5C, cleared by save restore, not worldInit
};

}  // namespace rabbids
