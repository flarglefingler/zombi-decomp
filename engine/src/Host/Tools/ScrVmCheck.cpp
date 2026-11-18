#include "Tools/ScrVmCheck.h"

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
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/EffectModifier.h"
#include "K3D/Visibility.h"
#include "K3D/Visual/VisualModifier.h"
#include "Script/Format.h"
#include "Script/Evaluator.h"
#include "Objects/GameObject.h"
#include "Script/Registry.h"
#include "Script/ScriptModifier.h"
#include "Script/ScriptRuntime.h"
#include "Strings/StringSystem.h"
#include "Strings/Layout.h"
#include "Objects/ObjectNatives.h"
#include "Events/TrackList.h"
#include "World/Objects.h"
#include "World/World.h"

namespace Host::Tools {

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

}  // namespace Host::Tools
