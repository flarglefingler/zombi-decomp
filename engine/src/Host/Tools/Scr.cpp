// Inspect every shipped SCR resource with the engine's reader. The evaluator is checked separately.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>

#include "Gear/Logging/Fatal.h"
#include "BigFile/Archive.h"
#include "AiNative/ClassRegistrator.h"
#include "AiNative/AiNativeModifier.h"
#include "K3D/MaterialAnimation/material_anim_commands.h"
#include "K3D/EffectModifier.h"
#include "K3D/Visibility.h"
#include "K3D/Visual/visual_modifier.h"
#include "Script/Format.h"
#include "Script/Evaluator.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/modifier.h"
#include "Script/ScriptNatives.h"
#include "Script/Registry.h"
#include "Script/Program.h"
#include "Script/RuleStates.h"
#include "Script/ScriptRuntime.h"
#include "Strings/StringSystem.h"
#include "Strings/Layout.h"
#include "Objects/ObjectNatives.h"
#include "Events/TrackList.h"
#include "World/Objects.h"
#include "World/World.h"

namespace {

// A literal float, vector, or narrow string's words in a compiled stream
std::vector<u32> floatWords(f32 value) { return {0x00150000, std::bit_cast<u32>(value)}; }

std::vector<u32> vectorWords(f32 x, f32 y, f32 z) {
    return {0x00150000, std::bit_cast<u32>(x), 0x00150000, std::bit_cast<u32>(y),
            0x00150000, std::bit_cast<u32>(z), 0x08200000};
}

std::vector<u32> stringWords(std::string_view text) {
    std::vector<u32> words = {0x00170000, u32(text.size() / 4 + 1)};
    for (size_t at = 0; at <= text.size(); at += 4) {
        u32 packed = 0;
        for (size_t i = 0; i < 4 && at + i < text.size(); ++i) packed |= u32(u8(text[at + i])) << (i * 8);
        words.push_back(packed);
    }

    return words;
}

// Runs words with the engine's natives on a world (the frame's object `base`): the status and
// the scalar or vector left on the stack
struct WorldRun {
    LyN::Script::EvalResult result;
    std::optional<u32> value;
    std::array<f32, 3> vector{};
};

WorldRun runOnWorld(LyN::Script::Environment& env, std::vector<std::vector<u32>> parts, u32 base = 0,
                    std::span<const u8> stock = {}) {
    // local 0: a vector the stream may assign; local 1: a 140-byte stock
    LyN::Script::Variables locals;
    locals.bufferSize = 12 + 140;
    locals.initial.assign(locals.bufferSize, 0);
    std::copy(stock.begin(), stock.end(), locals.initial.begin() + 12);
    locals.entries.resize(2);
    locals.entries[0].size = 12;
    locals.entries[1].index = 1;
    locals.entries[1].position = 12;
    locals.entries[1].size = 140;
    LyN::Script::Evaluator vm(locals, nullptr, nullptr, &env, base);
    std::vector<u32> code;
    for (const auto& part : parts) code.insert(code.end(), part.begin(), part.end());
    code.push_back(0);
    WorldRun run{vm.run(code), vm.stackScalar()};
    std::memcpy(run.vector.data(), vm.locals().data(), 12);

    return run;
}

int vmCheck() {
    LyN::Script::Variables variables;
    variables.bufferSize = 4;
    LyN::Script::Variable value;
    value.position = 0;
    value.size = 4;
    variables.entries.push_back(value);
    LyN::Script::Evaluator evaluator(variables);
    const u32 stream[] = {
        0x0BBA0000, 0,                         // localvar0, destination
        0x0BBA0000, 0,                         // localvar0, input
        0x00150000, std::bit_cast<u32>(1.25f), // float literal
        0x0A8D0000,                            // floatplus
        0x09F60000,                            // affect4
        0x00150000, std::bit_cast<u32>(0.5f),  // wait duration
        0x081C0000, 0,
    };

    const LyN::Script::EvalResult result = evaluator.run(stream);
    u32 bits = 0;
    std::memcpy(&bits, evaluator.locals().data(), sizeof(bits));
    if (result.status != LyN::Script::EvalResult::kWaiting || result.nextWord != 11 || result.waitSeconds != 0.5f ||
        std::bit_cast<f32>(bits) != 1.25f) {
        std::fprintf(stderr, "SCR VM scalar/wait check failed: status %u ip %zu wait %g value %g (%s)\n", result.status,
                     result.nextWord, result.waitSeconds, std::bit_cast<f32>(bits), result.reason.c_str());
        return 1;
    }

    const u32 branch[] = {
        0x0BBA0000, 0,            // destination
        0x00140000, 0,            // false
        0x08340000, 5,            // jump to word 10 when false
        0x00140000, 9, 0x08350000, 3,            // otherwise jump to affect4
        0x00140000, 2, 0x09F60000, 0,
    };
    LyN::Script::Evaluator branchEvaluator(variables);
    const LyN::Script::EvalResult branchResult = branchEvaluator.run(branch);
    std::memcpy(&bits, branchEvaluator.locals().data(), sizeof(bits));
    if (branchResult.status != LyN::Script::EvalResult::kReturned || bits != 2) {
        std::fprintf(stderr, "SCR VM branch check failed: status %u value %u (%s)\n", branchResult.status, bits,
                     branchResult.reason.c_str());
        return 1;
    }

    LyN::Script::Variables vectorVariables;
    vectorVariables.bufferSize = 12;
    vectorVariables.entries.push_back(LyN::Script::Variable{});
    vectorVariables.entries.back().size = 12;
    const std::array<f32, 3> start = {1.0f, 2.0f, 3.0f};
    vectorVariables.initial.resize(12);
    std::memcpy(vectorVariables.initial.data(), start.data(), 12);
    LyN::Script::Evaluator vectorEvaluator(vectorVariables);
    const u32 vectorStream[] = {
        0x0BBA0000, 0,                         // vector destination
        0x0BBA0000, 0,                         // vector value
        0x00150000, std::bit_cast<u32>(2.0f), // scalar
        0x0AF40000,                            // vecmul1
        0x0AF90000,                            // vecplusaffect
        0,
    };
    const LyN::Script::EvalResult vectorResult = vectorEvaluator.run(vectorStream);
    std::array<f32, 3> transformed{};
    std::memcpy(transformed.data(), vectorEvaluator.locals().data(), 12);
    if (vectorResult.status != LyN::Script::EvalResult::kReturned ||
        transformed != std::array<f32, 3>{3.0f, 6.0f, 9.0f}) {
        std::fprintf(stderr, "SCR VM vector check failed: status %u components %g,%g,%g (%s)\n", vectorResult.status,
                     transformed[0], transformed[1], transformed[2], vectorResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator constructedVector(vectorVariables);
    const u32 constructedStream[] = {
        0x0BBA0000, 0,                         // vector destination
        0x00150000, std::bit_cast<u32>(1.0f), // x
        0x00150000, std::bit_cast<u32>(2.0f), // y
        0x00150000, std::bit_cast<u32>(3.0f), // z
        0x08200000,                            // cvector
        0x0AF80000,                            // vecaffect
        0x0BBA0000, 0,                         // vector destination
        0x00150000, std::bit_cast<u32>(2.0f), // scale
        0x0AFB0000,                            // vecmulaffect
        0,
    };
    const LyN::Script::EvalResult constructedResult = constructedVector.run(constructedStream);
    std::memcpy(transformed.data(), constructedVector.locals().data(), 12);
    if (constructedResult.status != LyN::Script::EvalResult::kReturned ||
        transformed != std::array<f32, 3>{2.0f, 4.0f, 6.0f}) {
        std::fprintf(stderr, "SCR VM vector construction/scale failed: status %u components %g,%g,%g (%s)\n",
                     constructedResult.status, transformed[0], transformed[1], transformed[2],
                     constructedResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator castEvaluator(variables);
    const u32 castStream[] = {
        0x0BBA0000, 0, 0x00140000, u32(-3),
        0x081D0000, // cfloat: signed integer to float
        0x09F60000, 0,
    };
    const LyN::Script::EvalResult castResult = castEvaluator.run(castStream);
    std::memcpy(&bits, castEvaluator.locals().data(), sizeof(bits));
    if (castResult.status != LyN::Script::EvalResult::kReturned || std::bit_cast<f32>(bits) != -3.0f) {
        std::fprintf(stderr, "SCR VM signed cfloat failed: status %u value %g (%s)\n", castResult.status,
                     std::bit_cast<f32>(bits), castResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator metaEvaluator(variables);
    const u32 metaStream[] = {0x00140000, 0, 0x08190000, u32(-2), 0};
    const LyN::Script::EvalResult metaResult = metaEvaluator.run(metaStream);

    if (metaResult.status != LyN::Script::EvalResult::kWaiting || metaResult.nextWord != 0 ||
        metaEvaluator.metaResumeWord() != 0)
        throw std::runtime_error("SCR meta resume PC check failed");
    LyN::Script::Variables globals;
    globals.bufferSize = 80;
    globals.initial.resize(80);
    const u32 itemValue = 7;
    std::memcpy(globals.initial.data() + 32 + 3 * 4, &itemValue, 4);
    LyN::Script::Evaluator globalEvaluator(variables, &globals);
    const u32 globalStream[] = {
        0x0BBA0000, 0, // local destination
        0x00140000, 3, // array index
        0x0C1F0000, 32, 48, 12, // 0x6F7970: 48 bytes / 12 entries = 4 bytes each
        0x09F60000, 0,
    };
    const LyN::Script::EvalResult globalResult = globalEvaluator.run(globalStream);
    std::memcpy(&bits, globalEvaluator.locals().data(), sizeof(bits));
    if (globalResult.status != LyN::Script::EvalResult::kReturned || bits != 7) {
        std::fprintf(stderr, "SCR VM global array check failed: status %u value %u (%s)\n", globalResult.status, bits,
                     globalResult.reason.c_str());
        return 1;
    }

    std::vector<u8> shared = globals.initial;
    LyN::Script::Evaluator sharedEvaluator(variables, &globals, nullptr, nullptr, 0, nullptr, &shared);
    sharedEvaluator.setFrameDt(0.125f);
    const u32 dtStream[] = {0x0C1E0000, 0, 4, 0x1BEF0000, 0x09F60000, 0};
    const LyN::Script::EvalResult dtResult = sharedEvaluator.run(dtStream);
    std::memcpy(&bits, shared.data(), 4);
    if (dtResult.status != LyN::Script::EvalResult::kReturned || std::bit_cast<f32>(bits) != 0.125f)
        throw std::runtime_error("SCR shared globals/TIME_GetDT check failed");
    LyN::Script::Variables structVars;
    structVars.bufferSize = 144;
    structVars.initial.resize(144);
    structVars.entries.resize(2);
    structVars.entries[0].position = 0;
    structVars.entries[0].size = 4;
    structVars.entries[1].position = 4;
    structVars.entries[1].index = 1;

    structVars.entries[1].size = 140;
    std::memcpy(structVars.initial.data() + 4 + 40, &itemValue, 4);
    LyN::Script::Evaluator fieldEvaluator(structVars);
    const u32 fieldStream[] = {
        0x0BBA0000, 0, // scalar destination
        0x0BBA0000, 1, // structure
        0x08280000, 40, // field offset
        0x09F60000, 0,
    };
    const LyN::Script::EvalResult fieldResult = fieldEvaluator.run(fieldStream);
    std::memcpy(&bits, fieldEvaluator.locals().data(), sizeof(bits));
    if (fieldResult.status != LyN::Script::EvalResult::kReturned || bits != 7) {
        std::fprintf(stderr, "SCR VM field check failed: status %u value %u (%s)\n", fieldResult.status, bits,
                     fieldResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator stockEvaluator(structVars);
    const u32 stockStream[] = {0x0BBA0000, 1, 0x1BE80000, 0};
    const LyN::Script::EvalResult stockResult = stockEvaluator.run(stockStream);

    if (stockResult.status != LyN::Script::EvalResult::kReturned ||
        !std::all_of(stockEvaluator.locals().begin() + 4, stockEvaluator.locals().end(),
                     [](u8 byte) { return byte == 0; })) {
        std::fprintf(stderr, "SCR VM 140-byte stock reset failed: status %u (%s)\n", stockResult.status,
                     stockResult.reason.c_str());
        return 1;
    }

    // The checks' probes over the engine's natives (scr::natives()): each pops its arguments as
    // the native does, to see what the evaluator hands it (ultraobj's and ultramdf's selections,
    // a string pointer's text) and the status it returns; --check runs the engine's on a world
    struct NativeProbe {
        bool seen = false;
    } nativeProbe;
    LyN::Script::Registry aiProbe = LyN::Script::natives();
    aiProbe.add(0x1C050000, [&](LyN::Script::Evaluator& e) {  // SCR_CallAINativeOperation
        const LyN::Script::Evaluator::Address stock = e.popAddress();
        const std::string_view name = e.popNarrowString();
        const u32 object = e.takeObject();

        nativeProbe.seen = object == 0x60006592 && name == "Test" && stock.size >= 140 &&
                           std::all_of(stock.bytes, stock.bytes + 140, [](u8 byte) { return byte == 0; });
        e.pushWord(nativeProbe.seen ? 23u : u32(-1));
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator nativeEvaluator(structVars);
    nativeEvaluator.setNatives(aiProbe);
    const u32 nativeStream[] = {
        0x0BBA0000, 0,                         // destination
        0x0BBA0000, 1,          0x1BE80000,            // reset stock
        0x00170000, 2,          0x74736554, 0,       // narrow string "Test"
        0x0BBA0000, 1,                         // stock address
        0x00190000, 0x60006592, 0x080C0000, // ultraobj
        0x1C050000,                            // SCR_CallAINativeOperation
        0x09F60000, 0,
    };
    const LyN::Script::EvalResult nativeResult = nativeEvaluator.run(nativeStream);
    std::memcpy(&bits, nativeEvaluator.locals().data(), 4);
    if (nativeResult.status != LyN::Script::EvalResult::kReturned || bits != 23 || !nativeProbe.seen) {
        std::fprintf(stderr, "SCR VM AI native bridge check failed: status %u value %u (%s)\n", nativeResult.status,
                     bits, nativeResult.reason.c_str());
        return 1;
    }

    // 0x700120's narrow literal is a pointer: a four-byte copy of it (affect4 here, popproc in
    // the LD_ procedures) still names the method
    nativeProbe.seen = false;
    LyN::Script::Evaluator pointerEvaluator(structVars);
    pointerEvaluator.setNatives(aiProbe);
    const u32 pointerStream[] = {
        0x0BBA0000, 0,          0x00170000, 2, 0x74736554, 0, 0x09F60000,  // local0 = "Test"
        0x0BBA0000, 1,          0x1BE80000,            // reset stock
        0x0BBA0000, 0,                         // the copied pointer
        0x0BBA0000, 1,                         // stock address
        0x00190000, 0x60006592, 0x080C0000, // ultraobj
        0x1C050000,                            // SCR_CallAINativeOperation
        0,
    };
    const LyN::Script::EvalResult pointerResult = pointerEvaluator.run(pointerStream);
    if (pointerResult.status != LyN::Script::EvalResult::kReturned || !nativeProbe.seen ||
        pointerEvaluator.stackScalar() != std::optional<u32>(23))
        throw std::runtime_error("SCR narrow string pointer copy check failed: " + pointerResult.reason);

    // cint (0x6F48E0) keeps _ftol2's low 32 bits: 3e9 -> 3000000000, -2.7 -> -2, NaN -> 0
    for (const auto& [input, expected] :
         {std::pair<f32, u32>{3.0e9f, 3000000000u}, {-2.7f, u32(-2)}, {std::numeric_limits<f32>::quiet_NaN(), 0u}}) {
        LyN::Script::Evaluator cintEvaluator(variables);
        const u32 cintStream[] = {0x0BBA0000, 0, 0x00150000, std::bit_cast<u32>(input), 0x081E0000, 0x09F60000, 0};
        const LyN::Script::EvalResult cintResult = cintEvaluator.run(cintStream);
        u32 cintValue = 0;

        std::memcpy(&cintValue, cintEvaluator.locals().data(), 4);
        if (cintResult.status != LyN::Script::EvalResult::kReturned || cintValue != expected)
            throw std::runtime_error("SCR cint _ftol2 check failed: " + std::to_string(cintValue));
    }

    struct ModifierProbe {
        bool found = false, set = false;
    } modifierProbe;
    LyN::Script::Registry modifierNatives = LyN::Script::natives();
    modifierNatives.add(0x3AADFFFF, [&](LyN::Script::Evaluator& e) {  // OBJ_MDFGet(type, index)
        const i32 index = i32(e.popWord());
        const u32 type = e.popWord();
        modifierProbe.found = e.takeObject() == 0x12345678 && type == 3 && index == 0;
        e.pushWord(modifierProbe.found ? 2 : 0);

        return LyN::Script::NativeResult{};
    });

    modifierNatives.add(0x3A9EFFFF, [&](LyN::Script::Evaluator& e) {  // MDF_Setf(param, index, value)
        const f32 value = e.popFloat();
        const i32 index = i32(e.popWord());
        const i32 param = i32(e.popWord());

        modifierProbe.set = e.takeModifier() == 2 && param == 4 && index == 1 && value == 0.25f;
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator modifierEvaluator(variables);
    modifierEvaluator.setNatives(modifierNatives);
    const u32 modifierStream[] = {
        0x00140000, 3,          0x00140000, 0,          0x00190000,
        0x12345678, 0x080C0000, 0x3AADFFFF, 0x080D0000, 0x00140000,
        4,          0x00140000, 1,          0x00150000, std::bit_cast<u32>(0.25f),
        0x3A9EFFFF, 0,
    };
    const LyN::Script::EvalResult modifierResult = modifierEvaluator.run(modifierStream);
    if (modifierResult.status != LyN::Script::EvalResult::kReturned || !modifierProbe.found || !modifierProbe.set)
        throw std::runtime_error("SCR modifier native stack/selection check failed: " + modifierResult.reason);
    struct VectorSetterProbe {
        bool set = false;
    } vectorSetterProbe;
    LyN::Script::Registry vectorSetterNatives = LyN::Script::natives();
    vectorSetterNatives.add(0x3AA0FFFF, [&](LyN::Script::Evaluator& e) {  // MDF_Setv(param, index, vector)
        const std::array<f32, 3> value = e.popVector();
        const i32 index = i32(e.popWord());
        const i32 param = i32(e.popWord());

        vectorSetterProbe.set =
            e.takeModifier() == 0 && param == 100 && index == 0 && value == std::array<f32, 3>{1, 2, 3};
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator vectorSetterEvaluator(variables);
    vectorSetterEvaluator.setNatives(vectorSetterNatives);
    const u32 vectorSetterStream[] = {
        0x00140000, 100,
        0x00140000, 0,
        0x00150000, std::bit_cast<u32>(1.0f),
        0x00150000, std::bit_cast<u32>(2.0f),
        0x00150000, std::bit_cast<u32>(3.0f),
        0x08200000, 0x3AA0FFFF,
        0,
    };
    const LyN::Script::EvalResult vectorSetterResult = vectorSetterEvaluator.run(vectorSetterStream);
    if (vectorSetterResult.status != LyN::Script::EvalResult::kReturned || !vectorSetterProbe.set)
        throw std::runtime_error("SCR MDF_Setv argument check failed: " + vectorSetterResult.reason);
    struct ParticleProbe {
        bool emitterSet = false, reset = false;
    } particleProbe;
    LyN::Script::Registry particleNatives = LyN::Script::natives();
    particleNatives.add(0x0064000A, [&](LyN::Script::Evaluator& e) {  // PAR_SubFX_Seti(subFx, param, index, value)
        const i32 value = i32(e.popWord());
        const i32 index = i32(e.popWord());
        const i32 param = i32(e.popWord());

        particleProbe.emitterSet = e.popWord() == 0x2468 && param == 0x3A && index == 0x3A && value == 1;
        return LyN::Script::NativeResult{};
    });

    particleNatives.add(0x0010000A, [&](LyN::Script::Evaluator& e) {  // PAR_ResetOldMatrix
        particleProbe.reset = e.takeModifier() == 2;
        return LyN::Script::NativeResult{};
    });

    particleNatives.add(0x3AADFFFF, [&](LyN::Script::Evaluator& e) {  // OBJ_MDFGet(type, index)
        const i32 index = i32(e.popWord());
        const u32 type = e.popWord();
        e.pushWord(e.takeObject() == 0x12345678 && type == 10 && index == 0 ? 2 : 0);
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator particleEvaluator(variables);
    particleEvaluator.setNatives(particleNatives);
    const u32 particleStream[] = {
        0x00140000, 0x2468,     0x00140000, 0x3A,       0x00140000, 0x3A, 0x00140000,
        1,          0x0064000A, 0x00140000, 10,         0x00140000, 0,    0x00190000,
        0x12345678, 0x080C0000, 0x3AADFFFF, 0x080D0000, 0x0010000A, 0,
    };
    const LyN::Script::EvalResult particleResult = particleEvaluator.run(particleStream);
    if (particleResult.status != LyN::Script::EvalResult::kReturned || !particleProbe.emitterSet ||
        !particleProbe.reset)
        throw std::runtime_error("SCR PAR native stack/selection check failed: " + particleResult.reason);

    // SCR_MainActorSet / Get on the engine's slots (DAT_00DA7338), which need no world
    LyN::Script::Evaluator actorEvaluator(variables);
    const u32 actorStream[] = {
        0x00140000, 0, 0x00140000, 0x2468, 0x1BC50000, 0x0BBA0000, 0, 0x00140000, 0, 0x1BC70000, 0x09F60000, 0,
    };
    const LyN::Script::EvalResult actorResult = actorEvaluator.run(actorStream);
    u32 actorValue = 0;
    std::memcpy(&actorValue, actorEvaluator.locals().data(), 4);
    LyN::Script::mainActorsClear();
    if (actorResult.status != LyN::Script::EvalResult::kReturned || actorValue != 0x2468)
        throw std::runtime_error("SCR main actor native stack check failed: " + actorResult.reason);
    LyN::Script::Variables copyVars;
    copyVars.bufferSize = 280;
    copyVars.initial.resize(280);
    copyVars.entries.resize(2);
    for (u32 i = 0; i < 2; ++i) {
        copyVars.entries[i].index = i;
        copyVars.entries[i].position = i * 140;
        copyVars.entries[i].size = 140;
    }

    for (u32 i = 0; i < 140; ++i) copyVars.initial[140 + i] = u8(i);
    LyN::Script::Evaluator copyEvaluator(copyVars);
    const u32 copyStream[] = {0x0BBA0000, 0, 0x0BBA0000, 1, 0x09F70000, 140, 0};
    const LyN::Script::EvalResult copyResult = copyEvaluator.run(copyStream);

    if (copyResult.status != LyN::Script::EvalResult::kReturned ||
        !std::equal(copyEvaluator.locals().begin(), copyEvaluator.locals().begin() + 140,
                    copyEvaluator.locals().begin() + 140)) {
        std::fprintf(stderr, "SCR VM 140-byte copy check failed: status %u (%s)\n", copyResult.status,
                     copyResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator switchEvaluator(variables);
    const u32 switchStream[] = {
        0x0BBA0000, 0,    // assignment target
        0x00140000, 1,    // switch value
        0x07D30000, 3,    // default pair, then cases 0 and 1
        0,          0, 0, 6,             // table starts at 6; case 0 points to word 12
        1,          9,             // case 1 points to word 15
        0x00140000, 4, 0, 0x00140000, 9, 0x09F60000, 0,
    };
    const LyN::Script::EvalResult switchResult = switchEvaluator.run(switchStream);
    std::memcpy(&bits, switchEvaluator.locals().data(), sizeof(bits));
    if (switchResult.status != LyN::Script::EvalResult::kReturned || bits != 9) {
        std::fprintf(stderr, "SCR VM switch check failed: status %u value %u (%s)\n", switchResult.status, bits,
                     switchResult.reason.c_str());
        return 1;
    }

    LyN::Script::Program callProgram;
    callProgram.libraries.emplace_back();
    LyN::Script::Procedure setter;
    setter.name = "SetValue";
    setter.variables.bufferSize = 4;
    setter.variables.entries.push_back(value);
    setter.nodes = {
        0x08210000, 4,  0,        // popproc 4 bytes to local offset 0
        0x0C1E0000, 20, 4,      // model global offset 20
        0x0BBA0000, 0,          // procedure local argument
        0x09F60000,             // affect4
        0,
    };
    callProgram.libraries.back().second.procedures.push_back(std::move(setter));
    LyN::Script::Procedure echo;
    echo.name = "Echo";
    echo.variables.bufferSize = 4;
    echo.variables.entries.push_back(value);
    echo.nodes = {
        0x08210000, 4, 0, // popproc
        0x08240000,       // outprocstack
        0x0BBA0000, 0,   // local return value
        0x0C300000, 4, 0, // returnpp
    };

    callProgram.libraries.back().second.procedures.push_back(std::move(echo));
    LyN::Script::Procedure byRef;
    byRef.name = "ByRef";
    byRef.variables.bufferSize = 4;
    byRef.variables.entries.push_back(value);
    byRef.nodes = {
        0x082C0000, 4,  0,        // 0x6FB1F0: bind the caller's scalar address
        0x0BBA0000, 0,           // write through that address
        0x00140000, 31, 0x09F60000, 0,
    };
    callProgram.libraries.back().second.procedures.push_back(std::move(byRef));
    LyN::Script::Variables callGlobals;
    callGlobals.bufferSize = 24;
    LyN::Script::Evaluator callEvaluator(variables, &callGlobals, &callProgram);

    const u32 callStream[] = {
        0x08230000,             // inprocstack
        0x00140000, 42,         // argument
        0x08220000, 0xFFFFFFFF, 2, 0x56746553, 0x65756C61, // call "SetValue"
        0,
    };
    const LyN::Script::EvalResult callResult = callEvaluator.run(callStream);
    std::memcpy(&bits, callEvaluator.globals().data() + 20, 4);
    if (callResult.status != LyN::Script::EvalResult::kReturned || bits != 42) {
        std::fprintf(stderr, "SCR VM procedure argument/global check failed: status %u value %u (%s)\n",
                     callResult.status, bits, callResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator returnEvaluator(variables, &callGlobals, &callProgram);
    const u32 returnStream[] = {
        0x0BBA0000, 0,         // caller's assignment destination stays on its stack
        0x08230000,            // inprocstack records that stack depth
        0x00140000, 17, 0x08220000, 0xFFFFFFFF, 2, 0x6F686345, 0, // call "Echo"
        0x09F60000, 0,
    };
    const LyN::Script::EvalResult returnResult = returnEvaluator.run(returnStream);
    std::memcpy(&bits, returnEvaluator.locals().data(), 4);
    if (returnResult.status != LyN::Script::EvalResult::kReturned || bits != 17) {
        std::fprintf(stderr, "SCR VM procedure return check failed: status %u value %u (%s)\n", returnResult.status,
                     bits, returnResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator byRefEvaluator(variables, &callGlobals, &callProgram);
    const u32 byRefStream[] = {
        0x08230000, 0x0BBA0000, 0, 0x08220000, 0xFFFFFFFF, 2, 0x65527942, 0x00000066, // call "ByRef"
        0,
    };
    const LyN::Script::EvalResult byRefResult = byRefEvaluator.run(byRefStream);
    std::memcpy(&bits, byRefEvaluator.locals().data(), 4);
    if (byRefResult.status != LyN::Script::EvalResult::kReturned || bits != 31)
        throw std::runtime_error("SCR by-reference procedure argument did not write caller");
    LyN::Script::Procedure waitEcho;
    waitEcho.name = "WaitEcho";
    waitEcho.variables.bufferSize = 4;
    waitEcho.variables.entries.push_back(value);

    waitEcho.nodes = {
        0x08210000, 4,
        0,                         // popproc: retain caller's value
        0x00150000, std::bit_cast<u32>(0.5f),
        0x081C0000,                               // wait inside the procedure
        0x08240000,                               // outprocstack
        0x0BBA0000, 0,
        0x0C300000, 4,
        0,                         // returnpp the retained local
    };
    callProgram.libraries.back().second.procedures.push_back(std::move(waitEcho));
    LyN::Script::Evaluator waitCallEvaluator(variables, &callGlobals, &callProgram);
    const u32 waitCallStream[] = {
        0x0BBA0000, 0,                            // destination survives the yield
        0x08230000, 0x00140000, 77, 0x08220000, 0xFFFFFFFF, 2, 0x74696157, 0x6F686345, // WaitEcho
        0x09F60000, 0,
    };

    const auto waitingCall = waitCallEvaluator.run(waitCallStream);
    if (waitingCall.status != LyN::Script::EvalResult::kWaiting || waitingCall.nextWord != 5 ||
        waitingCall.waitSeconds != 0.5f)
        throw std::runtime_error("SCR procedure wait did not yield to the parent");
    const auto resumedCall = waitCallEvaluator.run(waitCallStream, waitingCall.nextWord);
    std::memcpy(&bits, waitCallEvaluator.locals().data(), 4);
    if (resumedCall.status != LyN::Script::EvalResult::kReturned || bits != 77)
        throw std::runtime_error("SCR procedure wait did not preserve its local and caller stack");
    LyN::Script::Procedure outerWait;
    outerWait.name = "OuterWait";
    outerWait.variables.bufferSize = 4;
    outerWait.variables.entries.push_back(value);
    outerWait.nodes = {
        0x08210000, 4, 0,                         // caller's argument
        0x08230000,                               // preserve outer call frame
        0x0BBA0000, 0, 0x08220000, 0xFFFFFFFF, 2, 0x74696157, 0x6F686345, 0x0C300000, 4, 0,  // return WaitEcho's result
    };

    callProgram.libraries.back().second.procedures.push_back(std::move(outerWait));
    LyN::Script::Evaluator nestedWaitEvaluator(variables, &callGlobals, &callProgram);
    const u32 nestedWaitStream[] = {
        0x0BBA0000, 0,          0x08230000, 0x00140000, 83,         0x08220000, 0xFFFFFFFF,
        3,          0x6574754F, 0x69615772, 0x00000074, 0x09F60000, 0,
    };
    const auto nestedWaiting = nestedWaitEvaluator.run(nestedWaitStream);
    const auto nestedResumed = nestedWaitEvaluator.run(nestedWaitStream, nestedWaiting.nextWord);
    std::memcpy(&bits, nestedWaitEvaluator.locals().data(), 4);
    if (nestedWaiting.status != LyN::Script::EvalResult::kWaiting || nestedWaiting.nextWord != 5 ||
        nestedResumed.status != LyN::Script::EvalResult::kReturned || bits != 83)
        throw std::runtime_error("SCR two-level procedure wait did not retain both frames");

    // 0x517C30/0x517690/0x517540: a text handle is recycled after deletion, and
    // inserting after the first visible character skips a leading STR escape.
    LyN::Strings::System strings;
    const i32 first = strings.display(u"/CFF0000/AB", {0.5f, 0.5f, 0}, 0, 0);
    if (first != 0 || !strings.insert(first, 1, u"X") ||
        strings.string(first) != std::optional<std::u16string_view>(u"/CFF0000/AXB"))
        throw std::runtime_error("SCR STR insertion/display check failed");
    strings.erase(first);
    if (strings.display(u"again", {0, 0, 0}, 0, 0) != first)
        throw std::runtime_error("SCR STR deleted handle was not reused");
    struct EventProbe {
        bool resurrected = false, rotated = false, focal = false;
    } eventProbe;
    LyN::Script::Registry eventNatives = LyN::Script::natives();
    eventNatives.add(0x1BEFFFFF, [&](LyN::Script::Evaluator& e) {  // OBJ_Resurrect
        eventProbe.resurrected = e.takeObject() == 0x12345678;
        return LyN::Script::NativeResult{};
    });

    eventNatives.add(0x1BC3FFFF, [&](LyN::Script::Evaluator& e) {  // OBJ_RotateLocalY(angle)
        const f32 y = e.popFloat();
        eventProbe.rotated = e.takeObject() == 0x12345678 && y == 0.5f;
        return LyN::Script::NativeResult{};
    });

    eventNatives.add(0x1C850000, [&](LyN::Script::Evaluator& e) {  // CAM_ViewFocalSet(view, focal)
        const f32 value = e.popFloat();
        eventProbe.focal = e.popWord() == 0 && value == 0.6f;
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator eventEvaluator(variables);
    eventEvaluator.setNatives(eventNatives);
    const u32 eventStream[] = {
        0x00190000,
        0x12345678,
        0x080C0000,
        0x1BEFFFFF,
        0x00190000,
        0x12345678,
        0x080C0000,
        0x00150000,
        std::bit_cast<u32>(0.5f),
        0x1BC3FFFF,
        0x00140000,
        0,
        0x00150000,
        std::bit_cast<u32>(0.6f),
        0x1C850000,
        0,
    };
    const LyN::Script::EvalResult eventResult = eventEvaluator.run(eventStream);
    if (eventResult.status != LyN::Script::EvalResult::kReturned || !eventProbe.resurrected || !eventProbe.rotated ||
        !eventProbe.focal)
        throw std::runtime_error("EVE script opcode bridge check failed: " + eventResult.reason);

    // 0x6CDDC0 returns status 3 when the frame's own object asks for its destruction; 0x6F46C0
    // hands it up from the procedure and 0x638EC0 ends the tick: neither the procedure's nor
    // the rule's next words run, nor the rule after it, and the rule restarts from its start.
    // (The probe returns status 3 for the frame's own object as OBJ_DestroyRequest does; --check
    // runs the engine's on a world object.)
    struct DestroyProbe {
        u32 destroyed = 0;
    } destroyProbe;
    LyN::Script::Registry destroyNatives = LyN::Script::natives();
    destroyNatives.add(0x19D2FFFF, [&](LyN::Script::Evaluator& e) {  // OBJ_DestroyRequest
        destroyProbe.destroyed = e.takeObject();
        return destroyProbe.destroyed == e.baseObject()
                   ? LyN::Script::NativeResult{LyN::Script::NativeResult::kAborted, {}}
                   : LyN::Script::NativeResult{};
    });

    LyN::Script::Program destroyProgram;
    destroyProgram.globals.bufferSize = 8;
    destroyProgram.globals.initial.assign(8, 0);
    destroyProgram.libraries.emplace_back();
    LyN::Script::Procedure destroyMe;
    destroyMe.name = "Destroy";
    destroyMe.nodes = {
        0x00190000, 0x12345678, 0x080C0000,  // ultraobj(me)
        0x19D2FFFF,  // OBJ_DestroyRequest: status 3
        0x0C1E0000, 0,          4,          0x00140000, 9, 0x09F60000,  // global[0] = 9, never reached
        0x08160000,
    };
    destroyProgram.libraries.back().second.procedures.push_back(std::move(destroyMe));
    destroyProgram.rules.emplace_back();
    LyN::Script::Rule laterRule;

    laterRule.name = "Later";  // file order 0: runs after "Destroyer" (0x639A40)
    laterRule.sectionApply = 0xFFFF;
    laterRule.execution = {0x0C1E0000, 0, 4, 0x00140000, 7, 0x09F60000, 0};
    LyN::Script::Rule destroyer;
    destroyer.name = "Destroyer";
    destroyer.sectionApply = 0xFFFF;
    destroyer.execution = {
        0x08230000, 0x08220000, 0xFFFFFFFF, 2,          0x74736544, 0x00796F72,  // call "Destroy"
        0x0C1E0000, 4,          4,          0x00140000, 5,          0x09F60000,  // global[4] = 5
        0,
    };
    destroyProgram.rules.back().second.rules = {std::move(laterRule), std::move(destroyer)};
    LyN::Script::Runtime destroyRuntime(destroyProgram, nullptr, 0x12345678, &destroyNatives);
    const LyN::Script::TickResult destroyTick = destroyRuntime.tick(1.0f / 60.0f);
    u32 laterValue = 0, callerValue = 0;

    std::memcpy(&laterValue, destroyRuntime.globals().data(), 4);
    std::memcpy(&callerValue, destroyRuntime.globals().data() + 4, 4);
    const auto& destroyStates = destroyRuntime.rules().entries();
    if (!destroyTick.ok() || !destroyTick.aborted() || destroyProbe.destroyed != 0x12345678 || laterValue ||
        callerValue || destroyStates[1].resumeWord != 0 || !(destroyStates[1].flags & 1u))
        throw std::runtime_error("SCR OBJ_DestroyRequest status 3 check failed: " + destroyTick.evaluation.reason);
    std::printf(
        "SCR VM scalar/wait/branch/vector/global/field/copy/switch/call/native check: 1.25, 0.5 s, 2, 3/6/9, array[3]=7, field=7, copy=140, switch=9, cast=-3, constructed=2/4/6, call=42, return=17, byref=31, wait-return=77/83, native=23, string pointer copy=23, cint=3000000000/-2/0, own destroy=status 3\n");

    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc == 2 && std::string(argv[1]) == "--vm-check") return vmCheck();
    if (argc == 3 && std::string(argv[2]) == "--vm-check") return vmCheck();  // the Data dir unused
    if (argc != 3 || std::string(argv[2]) != "--check") {
        std::fprintf(stderr, "usage: zd_scr [<Data dir>] --vm-check | zd_scr <Data dir> --check\n");
        return 2;
    }

    try {
        const LyN::BigFile::Library library{std::filesystem::path(argv[1])};

        // Both shipped .gfx resources use EFF type 2. Check the resource
        // serialization and 0x200C00/1's A/B/Z update on the actual sniper line.
        auto sniper = LyN::K3D::EffectModifier::load(library, 0x95D00CCEu, 0x95D00CCFu);
        const auto& line = sniper->effect();
        if (line.type != 2 || line.materialKey != 0xE4200F98u || line.width < 0.019f || line.width > 0.021f ||
            line.vectors[0].x != -195.625f || line.vectors[0].y != -67.5f || !sniper->setv(100, {1, 2, 3}) ||
            sniper->effect().vectors[0].x != 1 || sniper->effect().vectors[1].x != line.vectors[1].x)
            throw std::runtime_error("EFF sniper line parse or vector command failed");
        LyN::K3D::LineEffect geometry = line;
        geometry.vectors = {{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}};
        const auto corners = LyN::K3D::lineEffectCorners(geometry, {0.5f, 1, 0});
        if (corners[0].z != -geometry.width || corners[1].z != geometry.width || corners[2].x != 1 ||
            corners[3].z != -geometry.width)
            throw std::runtime_error("EFF sniper line billboard geometry failed");

        // Use a shipped two-AI object to exercise 0x6688B0's class-69 search and raw-stock
        // method ABI. The method itself is a probe, not a claim that the gamecode's body runs.
        LyN::AiNative::ClassRegistrator classes;
        classes.classRegister(
            0x71DDC7CAu, "sharedLib::TriggerTest",
            [](const reflx::Resource*, const reflx::Resource*) -> ai::Model* { return new ai::Model; });
        static const reflx::Method method{
            "Test_ActorPivotInBV", 0xED5A2056u, 0, [](ai::Model*, const reflx::MethodParams* p) -> i32 {
                u32 first = 0;
                if (p && p->data && p->size >= 4) std::memcpy(&first, p->data, 4);
                return p && p->size == 0x8c && p->classHash == 0xA423B612u && !p->flag && first == 0x12345678u ? 23
                                                                                                               : -2;
            }};
        classes.methodRegister(0x71DDC7CAu, &method);
        LyN::World::Objects world(library, classes);

        // The shipped Tower sector graph exercises 0x602340's three-radius actor query and
        // 0x600E50's active links without fabricating a thunder-specific section state.
        const auto sectorBytes = library.read(0x91D00753u);  // MThaTower_SECTO.wor
        if (!sectorBytes) throw std::runtime_error("SCR sector world missing");
        const LyN::World::World sectorWorld = LyN::World::parse(0x91D00753u, LyN::Resource::Resource(*sectorBytes));
        LyN::K3D::SectorSystem sectors;
        sectors.build({sectorWorld});
        world.setSectors(&sectors);
        const auto* sectorBlock = sectorWorld.sectors ? &*sectorWorld.sectors : nullptr;
        if (!sectorBlock || sectorBlock->sectors.empty()) throw std::runtime_error("SCR shipped sector block missing");
        const LyN::World::Sector& firstSector = sectorBlock->sectors.front();
        const Gear::Vec3 centre = (firstSector.boxMin + firstSector.boxMax) * 0.5f;
        u32 previous[8]{};
        u32 previousCount = world.sectorUpdateApply(centre, 8, previous, 0);

        if (!previousCount || world.sectorInactive(firstSector.index))
            throw std::runtime_error("SCR sector did not raise from player position");
        previousCount = world.sectorUpdateApply({100000, 100000, 100000}, 8, previous, previousCount);
        if (previousCount || !world.sectorInactive(firstSector.index))
            throw std::runtime_error("SCR sector did not lower after leaving it");
        if (!world.load(0x60006592u)) throw std::runtime_error("SCR native probe object did not load");
        {
            // OBJ_RotateLocal (0x6D1A00) and OBJ_RotateGlobal (0x6D1500) scale their angles by the
            // event cue's fraction (DAT_00DAD3BC) while an event applies (DAT_00DAD3B8), and not
            // otherwise: a quarter turn at fraction 0.5 turns by an eighth
            LyN::Objects::GameObject* turned = world.loadedObject(0x60006592u);
            const Gear::Mat4 before = turned->matrix;
            auto& scale = LyN::Events::eventCueScale();

            scale = {true, 0.5f};
            LyN::Objects::OBJ_RotateLocal(turned, 0, 0, 1.5707964f);
            const f32 eventCos = turned->matrix.at(0, 0) * before.at(0, 0) + turned->matrix.at(1, 0) * before.at(1, 0) +
                                 turned->matrix.at(2, 0) * before.at(2, 0);
            turned->matrixSetM44(&before);
            scale = {false, 0.5f};
            LyN::Objects::OBJ_RotateGlobal(turned, 0, 0, 1.5707964f);
            const f32 plainCos = turned->matrix.at(0, 0) * before.at(0, 0) + turned->matrix.at(1, 0) * before.at(1, 0) +
                                 turned->matrix.at(2, 0) * before.at(2, 0);
            turned->matrixSetM44(&before);
            scale = {};
            if (std::fabs(eventCos - 0.70710678f) > 1e-4f || std::fabs(plainCos) > 1e-4f)
                throw std::runtime_error("OBJ rotation event cue scale check failed");
        }

        // The engine's natives through the evaluator, on the world's objects (scr::Environment's
        // 32-bit words for the PC's pointers, T108)
        LyN::Script::Environment env(world);
        auto word = [](u32 value) { return std::vector<u32>{0x00140000, value}; };
        auto object = [](u32 value) { return std::vector<u32>{0x00190000, value, 0x080C0000}; };
        auto modifier = [](u32 value) { return std::vector<u32>{0x00140000, value, 0x080D0000}; };

        if (!world.load(0x95D00CCFu)) throw std::runtime_error("EFF sniper object did not load");

        // OBJ_MDFGet(type, index) on ultraobj's object, then MDF_Setv(param, index, vector) on
        // ultramdf's modifier: the shipped Snipe_Update's calls
        const auto effectHandle =
            runOnWorld(env, {word(LyN::K3D::kComponentEffect), word(0), object(0x95D00CCFu), {0x3AADFFFF}}).value;
        auto* effectObject = world.loadedObject(0x95D00CCFu);
        LyN::K3D::EffectModifier* effect = nullptr;

        if (effectObject)
            for (const auto& part : effectObject->modifiers())
                if (part->type() == LyN::K3D::kComponentEffect)
                    effect = dynamic_cast<LyN::K3D::EffectModifier*>(part.get());
        auto setv = [&](u32 param, std::array<f32, 3> v) {
            return runOnWorld(
                       env,
                       {modifier(*effectHandle), word(param), word(0), vectorWords(v[0], v[1], v[2]), {0x3AA0FFFF}})
                       .result.status == LyN::Script::EvalResult::kReturned;
        };

        if (!effectHandle || !*effectHandle || !effect || !setv(101, {7, 8, 9}) || effect->effect().vectors[1].x != 7 ||
            !setv(150, {4, 5, 6}) || effect->effect().basis[0].z != 6)
            throw std::runtime_error("EFF sniper world modifier command failed");

        // SCR_CallAINativeOperation: the object's class-69 method by name, with the raw stock
        std::array<u8, 0x8c> stock{};
        const u32 marker = 0x12345678u;
        std::memcpy(stock.data(), &marker, 4);
        auto callAI = [&](u32 target, std::string_view name) {
            const WorldRun run =
                runOnWorld(env, {stringWords(name), {0x0BBA0000, 1}, object(target), {0x1C050000}}, 0, stock);
            return run.result.status == LyN::Script::EvalResult::kReturned && run.value ? i32(*run.value) : -3;
        };

        if (callAI(0x60006592u, "Test_ActorPivotInBV") != 23 || callAI(0x60006592u, "MissingMethod") != -1 ||
            callAI(0x12345678u, "Test_ActorPivotInBV") != -1)
            throw std::runtime_error("SCR native world dispatch check failed");

        // MDF_ControlApplySet / RenderSet on a handle, and on ultramdf's packed reference to the
        // selected object's first AI modifier (0x66E140: type 69 << 17, ordinal 0, bit 0)
        const auto modifierHandle =
            runOnWorld(env, {word(LyN::AiNative::kComponent), word(0), object(0x60006592u), {0x3AADFFFF}}).value;
        auto control = [&](std::vector<u32> selection, u32 native, bool on) {
            return runOnWorld(env, {selection, word(on ? 1 : 0), {native}}).result.status ==
                   LyN::Script::EvalResult::kReturned;
        };

        LyN::Objects::GameObject* probeObject = world.loadedObject(0x60006592u);
        if (!probeObject) throw std::runtime_error("SCR native probe object vanished");
        MDF* aiModifier = LyN::Objects::OBJ_MDFGet(probeObject, LyN::AiNative::kComponent, 0);
        if (!modifierHandle || !*modifierHandle || (*modifierHandle & 1u) || !aiModifier ||
            !control(modifier(*modifierHandle), 0x3A9AFFFF, false) || LyN::Objects::MDF_IsApply(aiModifier) ||
            !control(modifier(*modifierHandle), 0x3A9BFFFF, true))
            throw std::runtime_error("SCR 32-bit modifier handle check failed");
        std::vector<u32> packed = object(0x60006592u);
        const std::vector<u32> packedModifier = modifier(1u | (0u << 1) | (LyN::AiNative::kComponent << 17));
        packed.insert(packed.end(), packedModifier.begin(), packedModifier.end());
        if (!control(packed, 0x3A9AFFFF, true) || !LyN::Objects::MDF_IsApply(aiModifier))
            throw std::runtime_error("SCR packed modifier reference check failed");

        // SCR_ObjRefResolve: a live object's serial to its SCR word
        const u32 serial = probeObject->debugSerialGet();
        const auto objectHandle = runOnWorld(env, {word(serial), {0x222E0000}}).value;
        if (!objectHandle || !*objectHandle || callAI(*objectHandle, "Test_ActorPivotInBV") != 23)
            throw std::runtime_error("SCR live object reference did not select its AI object");

        // OBJ_DuplicatePosSet, OBJ_PosGet, and OBJ_DestroyRequest on the frame's own object, which
        // returns status 3 (0x6CDDC0)
        const auto duplicate = runOnWorld(env, {object(0x60006592u), vectorWords(1, 2, 3), {0x1C23FFFF}}).value;
        const WorldRun copyPosition =
            duplicate ? runOnWorld(env, {{0x0BBA0000, 0}, object(*duplicate), {0x189CFFFF, 0x0AF80000}}) : WorldRun{};

        if (!duplicate || !*duplicate || copyPosition.vector != std::array<f32, 3>{1, 2, 3} ||
            runOnWorld(env, {object(*duplicate), {0x19D2FFFF}}, *duplicate).result.status !=
                LyN::Script::EvalResult::kAborted)
            throw std::runtime_error("SCR object duplication and destruction failed");

        // 0x6F7630 reads the variables of the SCR modifier ultramdf selected, then the selection
        // returns to the running one's (+0x24014): two of the Front Gates' instance on the sniper
        // object, the first running
        for (int i = 0; i < 2; ++i) {
            effectObject->modifierAdd(std::make_unique<LyN::Script::Modifier>(library, world, 0x5F10C6AFu, 0u));
            effectObject->modifiers().back()->init();
        }

        auto* own =
            dynamic_cast<LyN::Script::Modifier*>(effectObject->modifiers()[effectObject->modifiers().size() - 2].get());
        auto* other = dynamic_cast<LyN::Script::Modifier*>(effectObject->modifiers().back().get());
        LyN::Script::Environment ownEnv(world, own);
        const LyN::Script::Variables noLocals;
        LyN::Script::Evaluator globalsVm(noLocals, &own->program().globals, &own->program(), &ownEnv, 0, nullptr,
                                         own->globals());

        const std::vector<u32> globalsStream = {
            0x00140000, ownEnv.handle(other),
            0x080D0000,  // ultramdf(the other SCR)
            0x0C1E0000, 4,
            4,          0x00140000,
            0x31,       0x09F60000,  // its global[4] = 0x31
            0x0C1E0000, 4,
            4,          0x00140000,
            0x32,       0x09F60000,  // own global[4] = 0x32
            0,
        };
        const LyN::Script::EvalResult globalsResult = globalsVm.run(globalsStream);
        u32 otherValue = 0, ownValue = 0;
        std::memcpy(&otherValue, other->globals()->data() + 4, 4);
        std::memcpy(&ownValue, own->globals()->data() + 4, 4);
        if (globalsResult.status != LyN::Script::EvalResult::kReturned || otherValue != 0x31 || ownValue != 0x32)
            throw std::runtime_error("SCR selected-modifier global check failed: " + globalsResult.reason);
        world.destroy(*probeObject);
        if (control(modifier(*modifierHandle), 0x3A9AFFFF, true))
            throw std::runtime_error("SCR destroyed modifier handle remained valid");
        if (callAI(*objectHandle, "Test_ActorPivotInBV") != -1 ||
            runOnWorld(env, {word(serial), {0x222E0000}}).value != std::optional<u32>(0))
            throw std::runtime_error("SCR destroyed object reference remained valid");

        // Front Gates' shipped init (0x5F10C6B6) takes CloudSkyFoggy's visual
        // modifier and calls MATANIM_CreateInstanceAnim(sub 0). Exercise the
        // same asset and host handle rather than a fabricated animation.
        if (!world.load(0x7DD06AA3u)) throw std::runtime_error("Front Gates SCR visual did not load");
        const auto visualHandle = runOnWorld(env, {word(3), word(0), object(0x7DD06AA3u), {0x3AADFFFF}}).value;
        if (!visualHandle || !*visualHandle) throw std::runtime_error("Front Gates SCR visual modifier missing");
        const auto animation = runOnWorld(env, {modifier(*visualHandle), word(0), {0x00AB0003}}).value;
        if (!animation || !*animation || (*animation & 1u) ||
            runOnWorld(env, {word(*animation),
                             word(0),
                             word(0x80015),
                             floatWords(0.2f),
                             floatWords(0.3f),
                             floatWords(0.4f),
                             floatWords(0.5f),
                             {0x00B00003}})
                    .result.status != LyN::Script::EvalResult::kReturned)
            throw std::runtime_error("Front Gates SCR material animation handle failed");
        world.matAnimCommands().run();
        LyN::Objects::GameObject* cloud = world.loadedObject(0x7DD06AA3u);
        auto* visual = cloud ? dynamic_cast<LyN::K3D::VisualModifier*>(cloud->modifiers()[0].get()) : nullptr;
        const auto drawn = visual ? visual->item() : LyN::K3D::VisualItem{};

        if (drawn.matAnims.empty() || drawn.matAnims[0].layers.empty() || !drawn.matAnims[0].layers[0].sky ||
            drawn.matAnims[0].layers[0].sky->layers[0].color[0] != 0.2f ||
            drawn.matAnims[0].layers[0].sky->layers[0].color[3] != 0.5f)
            throw std::runtime_error("Front Gates SCR animated sky colour was not drawn");

        // Run the shipped text-library procedure through the same interpreter. Its
        // UTF-16 pointer passes through popproc to a local, then into STR_InsText_W;
        // the returned 140-byte stock crosses returnpp back to the caller.
        if (!world.load(0xF6000BA2u)) throw std::runtime_error("SCR font object did not load");
        const u32 textLibraryKey = 0x08044959u;  // LD_Text_LIB.efg in _kit_fixe
        const auto textBytes = library.read(textLibraryKey);
        if (!textBytes) throw std::runtime_error("SCR text library resource missing");
        LyN::Script::Program textProgram;
        textProgram.libraries.emplace_back(textLibraryKey,
                                           LyN::Script::readProcedureList(LyN::Resource::Resource(*textBytes)));
        LyN::Script::Variables textCaller;
        textCaller.bufferSize = 140;
        LyN::Script::Variable textStock;
        textStock.size = 140;

        textCaller.entries.push_back(textStock);
        std::vector<u32> textCode = {
            0x0BBA0000, 0,
            0x08230000, 0x005F0000,
            2,          0x00490048,
            0x00000021,  // UTF-16 "HI!"
            0x00150000, std::bit_cast<u32>(0.4f),
            0x00150000, std::bit_cast<u32>(0.6f),
            0x08220000, 0xFFFFFFFF,
            4,
        };
        const std::string textCall = "LD_Text_Create";
        for (size_t at = 0; at < 16; at += 4) {
            u32 packed = 0;
            for (size_t i = 0; i < 4 && at + i < textCall.size(); ++i) packed |= u32(u8(textCall[at + i])) << (i * 8);
            textCode.push_back(packed);
        }

        textCode.insert(textCode.end(), {0x09F70000, 140, 0});
        LyN::Script::Evaluator textVm(textCaller, nullptr, &textProgram, &env);
        const LyN::Script::EvalResult textResult = textVm.run(textCode);
        if (textResult.status != LyN::Script::EvalResult::kReturned)
            throw std::runtime_error("shipped LD_Text_Create stopped at word " + std::to_string(textResult.nextWord) +
                                     ": " + textResult.reason);
        u32 textIndex = ~0u;
        std::memcpy(&textIndex, textVm.locals().data(), 4);
        const auto displayedText = LyN::Strings::system().string(i32(textIndex));
        if (!displayedText || displayedText->find(u"HI!") == std::u16string_view::npos)
            throw std::runtime_error("shipped LD_Text_Create did not display its UTF-16 argument");
        const auto& fonts = LyN::Strings::system().sources();
        if (fonts.size() != 17 ||
            std::count_if(fonts.begin(), fonts.end(), [](const auto& source) { return source.has_value(); }) != 4 ||
            !fonts[0] || fonts[0]->width != 512 || fonts[0]->height != 512 ||
            fonts[0]->uv[65][1] <= fonts[0]->uv[65][0])
            throw std::runtime_error("FONTS.mat did not build its four shipped FOD sources");
        const LyN::Strings::Entry* textEntry = LyN::Strings::system().entry(i32(textIndex));
        if (!textEntry) throw std::runtime_error("shipped LD_Text_Create lost its STR entry");
        const LyN::Strings::TextLayout textLayout = LyN::Strings::layout(*textEntry, fonts, 1280, 720);
        if (textLayout.glyphs.size() != 3 || textLayout.glyphs[0].character != u'H' ||
            textLayout.glyphs[1].character != u'I' || textLayout.glyphs[2].character != u'!' ||
            textLayout.glyphs[0].textureKey != fonts[0]->textureKey || textLayout.glyphs[1].x <= textLayout.glyphs[0].x)
            throw std::runtime_error("shipped FOD glyph layout did not place HI!");
        LyN::Strings::system().erase(i32(textIndex));

        // This isolated fixture started with a Safe House object. The Front Gates
        // script's ao_thunder references are placed objects in that area's world,
        // so load their shipped object files before exercising its init track.
        for (u32 key : {0x06D10277u, 0x06D1027Du, 0x06D10279u, 0x06D1027Fu, 0x06D10287u, 0x06D1027Bu, 0x06D10281u,
                        0x06D10285u, 0x06D10289u}) {
            if (!world.load(key)) throw std::runtime_error("Front Gates SCR background did not load");
        }

        std::array<unsigned, 6> counts{};
        unsigned graphs = 0;
        size_t linkedCalls = 0;
        size_t linkedRules = 0;

        for (const auto& archive : library.archives()) {
            for (const LyN::BigFile::Entry& entry : archive->entries()) {
                if (library.find(entry.key)->entry != &entry) continue;
                const auto dot = entry.name.rfind('.');
                if (dot == std::string::npos) continue;
                const std::string suffix = entry.name.substr(dot);
                int kind = -1;
                if (suffix == ".eru") kind = 0;
                if (suffix == ".mdl") kind = 1;
                if (suffix == ".ins") kind = 2;
                if (suffix == ".efg") kind = 3;
                if (suffix == ".efl") kind = 4;
                if (suffix == ".efc") kind = 5;
                if (kind < 0) continue;
                const auto bytes = library.read(entry.key);
                if (!bytes) throw std::runtime_error("SCR resource not in an archive");
                const LyN::Resource::Resource resource(*bytes);
                try {
                    switch (kind) {
                        case 0:
                            (void)LyN::Script::readRuleList(resource);
                            break;
                        case 1:
                            (void)LyN::Script::readModel(resource);
                            break;
                        case 2: {
                            const LyN::Script::Program program = LyN::Script::Program::load(library, entry.key);
                            linkedCalls += program.linkedCalls;
                            linkedRules += program.linkedRules;
                            ++graphs;
                            if (entry.key == 0xE4200579) {  // shipped helicopter script graph
                                LyN::Script::Variables empty;
                                LyN::Script::Evaluator vm(empty, &program.globals, &program);
                                const std::string name = "SCR_Helico_SetInitSpeed";

                                std::vector<u32> code = {
                                    0x08230000, 0x00150000, std::bit_cast<u32>(42.0f),
                                    0x08220000, 0xFFFFFFFF, u32((name.size() + 3) / 4),
                                };
                                for (size_t at = 0; at < name.size(); at += 4) {
                                    u32 packed = 0;
                                    for (size_t byte = 0; byte < 4 && at + byte < name.size(); ++byte)
                                        packed |= u32(u8(name[at + byte])) << (byte * 8);
                                    code.push_back(packed);
                                }

                                code.push_back(0);
                                const LyN::Script::EvalResult result = vm.run(code);
                                u32 actual = 0;
                                std::memcpy(&actual, vm.globals().data() + 20, 4);
                                if (result.status != LyN::Script::EvalResult::kReturned ||
                                    actual != std::bit_cast<u32>(42.0f))
                                    throw std::runtime_error("shipped SCR_Helico_SetInitSpeed call failed: " +
                                                             result.reason);
                            }

                            if (entry.key == 0x5F10C6AF) {  // Front Gates' shipped SCR graph
                                // Execute the entire shipped init function, including its first
                                // wait, visual modifier lookup, five material-animation creates,
                                // rule unpause and track stop. This is an isolated world fixture;
                                // no live world yet owns and ticks a SCR modifier.
                                bool initChecked = false;
                                for (const auto& [key, script] : program.functions) {
                                    if (key != 0x5F10C6B6u) continue;
                                    initChecked = true;
                                    LyN::Script::RuleStates traceRules(program);
                                    struct TrackProbe final : LyN::Script::TrackControl {
                                        bool stopped = false;
                                        void stopCurrentTrack() override { stopped = true; }
                                        void changeCurrentTrack(u32) override {}
                                    } trackProbe;
                                    LyN::Script::Evaluator trace(script.variables, &program.globals, &program, &env, 0,
                                                                 &traceRules, nullptr, &trackProbe);
                                    LyN::Script::EvalResult step = trace.run(script.nodes);

                                    if (step.status != LyN::Script::EvalResult::kWaiting)
                                        throw std::runtime_error("Front Gates SCR init did not wait");
                                    step = trace.run(script.nodes, step.nextWord);
                                    if (step.status != LyN::Script::EvalResult::kReturned || !trackProbe.stopped)
                                        throw std::runtime_error("Front Gates SCR init failed at " +
                                                                 std::to_string(step.nextWord) + ": " + step.reason);
                                    for (u32 offset : {24u, 80u, 84u, 88u, 92u}) {
                                        u32 handle = 0;
                                        std::memcpy(&handle, trace.globals().data() + offset, 4);
                                        if (!handle || (handle & 1u))
                                            throw std::runtime_error(
                                                "Front Gates SCR init material animation null at " +
                                                std::to_string(offset));
                                    }
                                }

                                if (!initChecked) throw std::runtime_error("Front Gates SCR init function missing");
                                auto boundKey = [&](std::string_view name) {
                                    for (const LyN::Script::Variable& v : program.globals.entries) {
                                        if (v.name != name) continue;
                                        u32 key = 0;
                                        std::memcpy(&key, program.globals.initial.data() + v.position, 4);
                                        return key;
                                    }

                                    return 0u;
                                };

                                if (boundKey("c_thunder01") != 0xADD18633u ||
                                    boundKey("c_lighting_curve") != 0x06D10275u ||
                                    boundKey("c_door_rotate") != 0x5F10C1F9u)
                                    throw std::runtime_error("Front Gates SCR instance globals not bound");

                                // A probe of the AI method: the procedure's stock, name and object
                                struct Probe {
                                    bool seen = false;
                                } probe;
                                LyN::Script::Registry probeNatives = LyN::Script::natives();
                                probeNatives.add(0x1C050000, [&](LyN::Script::Evaluator& e) {
                                    const LyN::Script::Evaluator::Address stock = e.popAddress();
                                    const std::string_view name = e.popNarrowString();
                                    const u32 object = e.takeObject();
                                    u32 first = 0, pivot = 0;

                                    if (stock.size >= 140) {
                                        std::memcpy(&first, stock.bytes, 4);
                                        std::memcpy(&pivot, stock.bytes + 0x28, 4);
                                    }

                                    probe.seen = object == 0x60006592 && name == "Test_ActorPivotInBV" && first == 0 &&
                                                 pivot == 0x12345678;
                                    e.pushWord(probe.seen ? 1u : u32(-1));
                                    return LyN::Script::NativeResult{};
                                });

                                LyN::Script::Variables caller;
                                caller.bufferSize = 4;
                                caller.entries.push_back(LyN::Script::Variable{});
                                caller.entries.back().size = 4;
                                LyN::Script::Evaluator vm(caller, &program.globals, &program);
                                vm.setNatives(probeNatives);
                                const std::string name = "LD_Test_ActorPivotInBV";
                                std::vector<u32> code = {
                                    0x0BBA0000, 0,          0x08230000, 0x00190000,
                                    0x12345678, 0x08220000, 0xFFFFFFFF, u32((name.size() + 3) / 4),
                                };
                                for (size_t at = 0; at < name.size(); at += 4) {
                                    u32 packed = 0;
                                    for (size_t byte = 0; byte < 4 && at + byte < name.size(); ++byte)
                                        packed |= u32(u8(name[at + byte])) << (byte * 8);
                                    code.push_back(packed);
                                }

                                code.insert(code.end(), {0x09F60000, 0});
                                const LyN::Script::EvalResult result = vm.run(code);
                                u32 actual = 0;
                                std::memcpy(&actual, vm.locals().data(), 4);
                                if (result.status != LyN::Script::EvalResult::kReturned || actual != 1 || !probe.seen)
                                    throw std::runtime_error("shipped LD_Test_ActorPivotInBV call failed: " +
                                                             result.reason);
                                LyN::Script::RuleStates rules(program);

                                // The zone test's method answering "inside" for the shipped zone
                                LyN::Script::Registry zone = LyN::Script::natives();
                                zone.add(0x1C050000, [](LyN::Script::Evaluator& e) {
                                    const LyN::Script::Evaluator::Address stock = e.popAddress();
                                    const std::string_view name = e.popNarrowString();
                                    const u32 object = e.takeObject();

                                    e.pushWord(object == 0x5F10BCE3 && name == "Test_ActorPivotInBV" &&
                                                       stock.size >= 0x8c
                                                   ? 1u
                                                   : u32(-1));

                                    return LyN::Script::NativeResult{};
                                });

                                const LyN::Script::Rule* start = program.rule("start_thunder");
                                const LyN::Script::Rule* sun = program.rule("SUN_THUNDER");
                                if (!start || !sun) throw std::runtime_error("shipped thunder rules not linked");
                                auto flagsFor = [&](const LyN::Script::Rule* rule) {
                                    for (const auto& state : rules.entries())
                                        if (state.rule == rule) return state.flags;
                                    throw std::runtime_error("shipped rule missing from rule states");
                                };

                                if (flagsFor(start) != 0 || flagsFor(sun) != 2)
                                    throw std::runtime_error("shipped rule initial flags mismatch");
                                rules.setCurrent(start);
                                LyN::Script::Evaluator startVm(start->variables, &program.globals, &program, nullptr, 0,
                                                               &rules);
                                startVm.setNatives(zone);
                                const LyN::Script::EvalResult startResult = startVm.run(start->execution);
                                if (startResult.status != LyN::Script::EvalResult::kReturned || flagsFor(sun) != 0 ||
                                    flagsFor(start) != 2)
                                    throw std::runtime_error("shipped Start_Thunder rule control failed: " +
                                                             startResult.reason);
                                rules.reset();
                                if (flagsFor(start) != 0 || flagsFor(sun) != 2)
                                    throw std::runtime_error("SCR rule-state reset failed");

                                // Run the two shipped rules through the frame scheduler, with
                                // the real rule bytecode and linked library method. The other
                                // Front Gates rules and its init track need the world.
                                LyN::Script::Program subset = program;
                                subset.model.initFunctions.clear();
                                subset.rules.clear();
                                LyN::Script::RuleList selected;
                                selected.rules.push_back(*start);
                                selected.rules.push_back(*sun);
                                subset.rules.emplace_back(0, std::move(selected));
                                LyN::Script::Runtime runtime(subset, nullptr, 0, &zone);
                                const LyN::Script::TickResult frame = runtime.tick(1.0f / 60.0f);
                                const auto& states = runtime.rules().entries();

                                if (!frame.ok() || states.size() != 2 || (states[0].flags & 3u) != 2 ||
                                    (states[1].flags & 3u) != 0)
                                    throw std::runtime_error("shipped SCR rule scheduler failed: " + frame.context +
                                                             ": " + frame.evaluation.reason + " flags " +
                                                             std::to_string(states[0].flags) + "/" +
                                                             std::to_string(states[1].flags));
                                const auto globalsBeforeReinit = runtime.globals();
                                const u32 startBeforeReinit = states[0].flags;
                                const u32 sunBeforeReinit = states[1].flags;

                                runtime.reinitWorld();
                                if (runtime.globals() != globalsBeforeReinit || states[0].flags != startBeforeReinit ||
                                    states[1].flags != sunBeforeReinit)
                                    throw std::runtime_error(
                                        "retained SCR world lost its rule or global state on reinit");
                            }

                            break;
                        }
                        case 3:
                        case 4:
                            (void)LyN::Script::readProcedureList(resource);
                            break;
                        case 5:
                            (void)LyN::Script::readScriptFunction(resource);
                            break;
                    }
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "%08X %s: %s\n", entry.key, entry.name.c_str(), e.what());
                    return 1;
                }

                ++counts[kind];
            }
        }

        std::printf("SCR resources: ERU %u MDL %u INS %u EFG %u EFL %u EFC %u; %u instance graphs, %zu linked calls\n",
                    counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], graphs, linkedCalls);
        return counts == std::array<unsigned, 6>{36, 23, 23, 15, 3, 6} && graphs == 23 && linkedCalls == 518 &&
                       linkedRules == 88
                   ? 0
                   : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "zd_scr: %s\n", e.what());
        return 1;
    }
}
