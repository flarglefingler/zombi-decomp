#include "Strings/StringNatives.h"

#include <cstdio>
#include <string>
#include <vector>

#include "K3D/Visual/VisualModifier.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "Strings/FontData.h"
#include "Strings/StringSystem.h"
#include "World/WorldNatives.h"
#include "World/Objects.h"

namespace LyN::Strings {

i64 STR_DisplayViewport_W(const char16_t* text, const Gear::Vec3* position, i64 option, i64 viewport) {
    // 0x6758F0 -> 0x517C30(-1, text, position, -1, option, 0, -1, viewport): a numbered entry, its time
    // the option's float; −1 without a text
    if (!text || !position) return -1;
    return system().display(text, {position->x, position->y, position->z}, u32(viewport), u32(option));
}

void STR_InsText_W(i64 index, i64 position, const char16_t* text) {
    // 0x6764D0 -> 0x517690
    if (!text) return;
    system().insert(i32(index), i32(position), text);
}

void STR_MaterialSet(MAT* material) {
    LyN::World::Objects* world = LyN::World::nativesWorld();
    if (!world || !material) return;

    // VIS_MaterialGet returns the PC .mat's loaded submaterial list, as it
    // does for the scripts' STR_MaterialSet (0x7DB960 -> 0x517890).
    const auto& submaterials = *reinterpret_cast<const std::vector<u32>*>(material);
    system().selectMaterial(material, materialSources(world->library(), submaterials));
}

void scrRegister(LyN::Script::Registry& r) {
    // STR_Display_W / STR_DisplayViewport_W (0x6759B0 / 0x675880 -> 0x517C30): text, vector and
    // option, the latter with a fourth viewport byte; both pass the option as 0x517C30's param_5
    // and only the latter supplies param_8
    for (const u32 word : {0x17CC0000u, 0x17CE0000u}) {
        r.add(word, [word](LyN::Script::Evaluator& e) {
            if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
            const u32 viewport = word == 0x17CE0000u ? e.popWord() : 0;
            const u32 option = e.popWord();
            const auto position = e.popVector();
            const std::u16string value = e.popWideString();

            e.pushWord(u32(system().display(value, position, viewport, option)));
            return LyN::Script::NativeResult{};
        });
    }

    r.add(0x17C30000, [](LyN::Script::Evaluator& e) {  // 0x675110 -> 0x517540: STR_Del
        if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        system().erase(i32(e.popWord()));
        return LyN::Script::NativeResult{};
    });

    // STR_InsText_W (0x6764D0 -> 0x517690), STR_InsInt (0x6761F0), STR_InsHexa (0x6760F0),
    // STR_InsFloat (0x675D70): the text or number, its position and the slot
    for (const u32 word : {0x17CF0000u, 0x17BA0000u, 0x17BB0000u, 0x17BC0000u}) {
        r.add(word, [word](LyN::Script::Evaluator& e) {
            if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
            std::u16string value;
            if (word == 0x17CF0000u)
                value = e.popWideString();
            else {
                const i32 number = i32(e.popWord());
                char buffer[256] = {};
                if (word == 0x17BA0000u)
                    std::snprintf(buffer, sizeof(buffer), "%d", number);
                else if (word == 0x17BB0000u)
                    std::snprintf(buffer, sizeof(buffer), "%X", u32(number));
                else {
                    // 0x675D70: "%f" for precision -1 (0x675C60 sign-extends it to 64 bits), else
                    // "%.<precision>f" (0x45DC80's L"%%.%df"), formatted into 64 wide characters
                    // by vswprintf_s. [I] A text that doesn't fit, or a precision below -1, fails
                    // vswprintf_s; its handler's result isn't traced and the engine inserts
                    // nothing then.
                    const i32 precision = number;
                    const f32 scalar = e.popFloat();
                    int written = -1;

                    if (precision == -1)
                        written = std::snprintf(buffer, sizeof(buffer), "%f", double(scalar));
                    else if (precision >= 0)
                        written = std::snprintf(buffer, sizeof(buffer), "%.*f", precision, double(scalar));
                    if (written < 0 || written >= 64) buffer[0] = 0;
                }

                for (const char* c = buffer; *c; ++c) value.push_back(char16_t(u8(*c)));
            }

            const i32 position = i32(e.popWord());
            const i32 index = i32(e.popWord());
            system().insert(index, position, value);
            return LyN::Script::NativeResult{};
        });
    }

    r.add(0x17D00000, [](LyN::Script::Evaluator& e) {  // 0x676C40 -> 0x517650: STR_StringGet_W
        if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        const i32 index = i32(e.popWord());
        if (!system().string(index)) return LyN::Script::NativeResult::stop("SCR STR string handle is invalid");
        e.pushWord(e.textPointer(index));  // a pointer into the slot's text

        return LyN::Script::NativeResult{};
    });

    r.add(0x17C00000, [](LyN::Script::Evaluator& e) {  // 0x6767A0: STR_Set3D(slot, object, option)
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        const u8 option = u8(e.popWord());
        const u32 object = e.popWord();
        const i32 index = i32(e.popWord());
        LyN::Objects::GameObject* target = object ? env->object(object) : nullptr;

        system().set3D(index, target ? target->debugSerialGet() : 0, option);
        return LyN::Script::NativeResult{};
    });

    r.add(0x17C50000, [](LyN::Script::Evaluator& e) {  // 0x676930: STR_SetOrder(slot, order)
        if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        const u8 order = u8(e.popWord());
        system().setOrder(i32(e.popWord()), order);
        return LyN::Script::NativeResult{};
    });

    r.add(0x17AC0000, [](LyN::Script::Evaluator& e) {  // 0x6766C0 -> 0x517890: STR_MaterialSet
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR STR material has no world host");

        // VIS_MaterialGet's token for the visual's .mat (0x7DB960 returns the pointer)
        const auto visual = env->materialVisual(e.popWord());
        LyN::Objects::Modifier* selected = visual ? env->modifier(*visual) : nullptr;
        MAT* mat = selected ? LyN::K3D::VIS_MaterialGet(selected->handle()) : nullptr;

        if (!mat) return LyN::Script::NativeResult::stop("SCR STR material is unresolved");
        const auto& submaterials = *reinterpret_cast<const std::vector<u32>*>(mat);
        e.pushWord(u32(system().selectMaterial(mat, materialSources(env->world().library(), submaterials))));
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::Strings
