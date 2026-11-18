// zd_scr --vm-check: the script evaluator (LyN/Script/Evaluator) against hand-made opcode streams, no game data needed.
// Each block runs a few words of SCR bytecode and compares the result with the number worked out from the exe's
// handler (its address is in the comment of the word): scalar arithmetic and wait, branches and switch, vectors,
// casts, model globals and arrays, structure fields and the 140-byte stock, procedure calls (arguments, results,
// by-reference arguments, waits inside procedures), the natives' argument stacks (AI method, modifier, particle,
// event), the main-actor slots, the string system and the "destroy my own object" status. 0 when all hold.
// The words of the streams are named in ScrVmCheck.h; `zd_scr <Data dir> --check` (Scr.cpp) runs the engine's natives.
// Specified by docs/gameplay/flow/scripts.md.
// Was: scr.cpp (vmCheck).
#include "Tools/ScrVmCheck.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "AiNative/AiNativeModifier.h"
#include "AiNative/ClassRegistrator.h"
#include "BigFile/Archive.h"
#include "Events/TrackList.h"
#include "Gear/Logging/Fatal.h"
#include "K3D/EffectModifier.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/Visibility.h"
#include "K3D/Visual/VisualModifier.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectNatives.h"
#include "Script/Evaluator.h"
#include "Script/Format.h"
#include "Script/Registry.h"
#include "Script/ScriptModifier.h"
#include "Script/ScriptRuntime.h"
#include "Strings/Layout.h"
#include "Strings/StringSystem.h"
#include "World/Objects.h"
#include "World/World.h"

namespace Host::Tools {

namespace {

// Sizes of the variables the streams work on.
constexpr u32 kScalarBytes = 4;  // a scalar: one 32-bit word
constexpr u32 kVectorBytes = 12;  // a vector: three adjacent 32-bit floats

// The handles and tokens the probes expect (the engine's handles are even; these only have to match the stream).
constexpr u32 kProbeObjectHandle = 0x60006592;  // the object word of the AI native probes
constexpr u32 kArbitraryObjectHandle = 0x12345678;  // an object word that no real object has: the selected `me`
constexpr u32 kArbitraryToken = 0x2468;  // a token the probes pass around (a sub-FX, a main actor)
constexpr u32 kModifierHandle = 2;  // the modifier token that OBJ_MDFGet's probes answer with

// The component types that OBJ_MDFGet's probes are asked for.
constexpr u32 kVisualComponentType = 3;  // the visual component (interface number 3, 0x7D7630)
constexpr u32 kParticleComponentType = 10;  // the PAR component (interface ID 10, 0x7EEA90)

// The parameters the MDF_Setf / MDF_Setv / PAR_SubFX_Seti probes expect.
constexpr i32 kSetfParameter = 4;  // MDF_Setf's parameter
constexpr i32 kSetvParameter = 100;  // MDF_Setv's parameter
constexpr i32 kSubFxParameter = 0x3A;  // PAR_SubFX_Seti's parameter and index are both this

// Sizes and offsets inside the check's own buffers.
constexpr u32 kGlobalBufferBytes = 80;  // the global buffer of the array check
constexpr u32 kGlobalArrayOffset = 32;  // the array's first item (0x6F7970's first argument)
constexpr u32 kGlobalArrayBytes = 48;  // 0x6F7970's second argument: the array's bytes ...
constexpr u32 kGlobalArrayEntries = 12;  // ... and its entries, so 4 bytes each
constexpr u32 kStructureFieldOffset = 40;  // the field of the 140-byte structure that the field check reads
constexpr u32 kModelGlobalOffset = 20;  // the model global (offset 20) that the procedure calls write

}  // namespace

// The streams below are fenced with clang-format off / on: a bytecode listing is one instruction (a word and its
// arguments) per line, with its meaning after it, and the formatter would pack the words.
// vmCheck stays one function: its blocks (a block is one stream, its evaluator and its result check) share the
// fixtures above them and the probe lambdas inside them. The same cut in Scr.cpp's check moved the lambdas into the
// steps (other symbol names, other compare counts) and cleanup_asm_compare.py refused it, so it was not repeated here.
int vmCheck() {
    // A scalar variable (4 bytes at offset 0) that most of the streams work on
    LyN::Script::Variables scalarLocals;
    scalarLocals.bufferSize = kScalarBytes;
    LyN::Script::Variable scalarVariable;
    scalarVariable.position = 0;
    scalarVariable.size = kScalarBytes;
    scalarLocals.entries.push_back(scalarVariable);
    LyN::Script::Evaluator scalarEvaluator(scalarLocals);
    // clang-format off
    const u32 stream[] = {
        kOpLocalVar,     0,                           // localvar0, destination
        kOpLocalVar,     0,                           // localvar0, input
        kOpFloatLiteral, std::bit_cast<u32>(1.25f),   // float literal
        kOpFloatAdd,                                  // floatplus
        kOpAffect4,                                   // affect4
        kOpFloatLiteral, std::bit_cast<u32>(0.5f),    // wait duration
        kOpWait,         0,
    };
    // clang-format on

    const LyN::Script::EvalResult scalarResult = scalarEvaluator.run(stream);
    u32 bits = 0;
    std::memcpy(&bits, scalarEvaluator.locals().data(), sizeof(bits));
    if (scalarResult.status != LyN::Script::EvalResult::kWaiting || scalarResult.nextWord != 11 ||
        scalarResult.waitSeconds != 0.5f || std::bit_cast<f32>(bits) != 1.25f) {
        std::fprintf(stderr, "SCR VM scalar/wait check failed: status %u ip %zu wait %g value %g (%s)\n",
                     scalarResult.status, scalarResult.nextWord, scalarResult.waitSeconds, std::bit_cast<f32>(bits),
                     scalarResult.reason.c_str());
        return 1;
    }

    // clang-format off
    const u32 branch[] = {
        kOpLocalVar,    0,                // destination
        kOpWordLiteral, 0,                // false
        kOpJumpIfFalse, 5,                // jump to word 10 when false
        kOpWordLiteral, 9, kOpJump, 3,    // otherwise jump to affect4
        kOpWordLiteral, 2, kOpAffect4, 0,
    };
    // clang-format on
    LyN::Script::Evaluator branchEvaluator(scalarLocals);
    const LyN::Script::EvalResult branchResult = branchEvaluator.run(branch);
    std::memcpy(&bits, branchEvaluator.locals().data(), sizeof(bits));
    if (branchResult.status != LyN::Script::EvalResult::kReturned || bits != 2) {
        std::fprintf(stderr, "SCR VM branch check failed: status %u value %u (%s)\n", branchResult.status, bits,
                     branchResult.reason.c_str());
        return 1;
    }

    LyN::Script::Variables vectorLocals;
    vectorLocals.bufferSize = kVectorBytes;
    vectorLocals.entries.push_back(LyN::Script::Variable{});
    vectorLocals.entries.back().size = kVectorBytes;
    const std::array<f32, 3> start = {1.0f, 2.0f, 3.0f};
    vectorLocals.initial.resize(kVectorBytes);
    std::memcpy(vectorLocals.initial.data(), start.data(), kVectorBytes);
    LyN::Script::Evaluator vectorEvaluator(vectorLocals);
    // clang-format off
    const u32 vectorStream[] = {
        kOpLocalVar,          0,                          // vector destination
        kOpLocalVar,          0,                          // vector value
        kOpFloatLiteral,      std::bit_cast<u32>(2.0f),   // scalar
        kOpVectorTimesScalar,                             // vecmul1
        kOpVectorAddAssign,                               // vecplusaffect
        0,
    };
    // clang-format on
    const LyN::Script::EvalResult vectorResult = vectorEvaluator.run(vectorStream);
    std::array<f32, 3> transformed{};
    std::memcpy(transformed.data(), vectorEvaluator.locals().data(), kVectorBytes);
    if (vectorResult.status != LyN::Script::EvalResult::kReturned ||
        transformed != std::array<f32, 3>{3.0f, 6.0f, 9.0f}) {
        std::fprintf(stderr, "SCR VM vector check failed: status %u components %g,%g,%g (%s)\n", vectorResult.status,
                     transformed[0], transformed[1], transformed[2], vectorResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator constructedVector(vectorLocals);
    // clang-format off
    const u32 constructedStream[] = {
        kOpLocalVar,             0,                          // vector destination
        kOpFloatLiteral,         std::bit_cast<u32>(1.0f),   // x
        kOpFloatLiteral,         std::bit_cast<u32>(2.0f),   // y
        kOpFloatLiteral,         std::bit_cast<u32>(3.0f),   // z
        kOpCvector,                                          // cvector
        kOpVectorAssign,                                     // vecaffect
        kOpLocalVar,             0,                          // vector destination
        kOpFloatLiteral,         std::bit_cast<u32>(2.0f),   // scale
        kOpVectorMultiplyAssign,                             // vecmulaffect
        0,
    };
    // clang-format on
    const LyN::Script::EvalResult constructedResult = constructedVector.run(constructedStream);
    std::memcpy(transformed.data(), constructedVector.locals().data(), kVectorBytes);
    if (constructedResult.status != LyN::Script::EvalResult::kReturned ||
        transformed != std::array<f32, 3>{2.0f, 4.0f, 6.0f}) {
        std::fprintf(stderr, "SCR VM vector construction/scale failed: status %u components %g,%g,%g (%s)\n",
                     constructedResult.status, transformed[0], transformed[1], transformed[2],
                     constructedResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator castEvaluator(scalarLocals);
    // clang-format off
    const u32 castStream[] = {
        kOpLocalVar, 0, kOpWordLiteral, u32(-3),
        kOpCfloat,                                    // cfloat: signed integer to float
        kOpAffect4,  0,
    };
    // clang-format on
    const LyN::Script::EvalResult castResult = castEvaluator.run(castStream);
    std::memcpy(&bits, castEvaluator.locals().data(), sizeof(bits));
    if (castResult.status != LyN::Script::EvalResult::kReturned || std::bit_cast<f32>(bits) != -3.0f) {
        std::fprintf(stderr, "SCR VM signed cfloat failed: status %u value %g (%s)\n", castResult.status,
                     std::bit_cast<f32>(bits), castResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator metaEvaluator(scalarLocals);
    const u32 metaStream[] = {kOpWordLiteral, 0, kOpMetaWait, u32(-2), 0};
    const LyN::Script::EvalResult metaResult = metaEvaluator.run(metaStream);

    if (metaResult.status != LyN::Script::EvalResult::kWaiting || metaResult.nextWord != 0 ||
        metaEvaluator.metaResumeWord() != 0)
        throw std::runtime_error("SCR meta resume PC check failed");

    LyN::Script::Variables globals;
    globals.bufferSize = kGlobalBufferBytes;
    globals.initial.resize(kGlobalBufferBytes);
    const u32 itemValue = 7;
    std::memcpy(globals.initial.data() + kGlobalArrayOffset + 3 * kScalarBytes, &itemValue, kScalarBytes);
    LyN::Script::Evaluator globalEvaluator(scalarLocals, &globals);
    // clang-format off
    const u32 globalStream[] = {
        kOpLocalVar,        0,                             // local destination
        kOpWordLiteral,     3,                             // array index
        kOpGlobalArrayItem, kGlobalArrayOffset, kGlobalArrayBytes, kGlobalArrayEntries,
                                                           // 0x6F7970: 48 bytes / 12 entries = 4 bytes each
        kOpAffect4,         0,
    };
    // clang-format on
    const LyN::Script::EvalResult globalResult = globalEvaluator.run(globalStream);
    std::memcpy(&bits, globalEvaluator.locals().data(), sizeof(bits));
    if (globalResult.status != LyN::Script::EvalResult::kReturned || bits != 7) {
        std::fprintf(stderr, "SCR VM global array check failed: status %u value %u (%s)\n", globalResult.status, bits,
                     globalResult.reason.c_str());
        return 1;
    }

    std::vector<u8> sharedGlobals = globals.initial;
    LyN::Script::Evaluator sharedEvaluator(scalarLocals, &globals, nullptr, nullptr, 0, nullptr, &sharedGlobals);
    sharedEvaluator.setFrameDt(0.125f);

    // the model global at offset 0 (4 bytes) = TIME_GetDT's answer
    const u32 dtStream[] = {kOpGlobal, 0, kScalarBytes, kNativeTimeGetDt, kOpAffect4, 0};
    const LyN::Script::EvalResult frameDtResult = sharedEvaluator.run(dtStream);
    std::memcpy(&bits, sharedGlobals.data(), kScalarBytes);
    if (frameDtResult.status != LyN::Script::EvalResult::kReturned || std::bit_cast<f32>(bits) != 0.125f)
        throw std::runtime_error("SCR shared globals/TIME_GetDT check failed");

    // The locals of the structure checks: a scalar at 0, a 140-byte stock (variable index 1) at 4
    LyN::Script::Variables structureLocals;
    structureLocals.bufferSize = kScalarBytes + kStockBytes;
    structureLocals.initial.resize(kScalarBytes + kStockBytes);
    structureLocals.entries.resize(2);
    structureLocals.entries[0].position = 0;
    structureLocals.entries[0].size = kScalarBytes;
    structureLocals.entries[1].position = kScalarBytes;
    structureLocals.entries[1].index = 1;

    structureLocals.entries[1].size = kStockBytes;
    std::memcpy(structureLocals.initial.data() + kScalarBytes + kStructureFieldOffset, &itemValue, kScalarBytes);
    LyN::Script::Evaluator fieldEvaluator(structureLocals);
    // clang-format off
    const u32 fieldStream[] = {
        kOpLocalVar,    0,                           // scalar destination
        kOpLocalVar,    1,                           // structure
        kOpFieldOffset, kStructureFieldOffset,       // field offset
        kOpAffect4,     0,
    };
    // clang-format on
    const LyN::Script::EvalResult fieldResult = fieldEvaluator.run(fieldStream);
    std::memcpy(&bits, fieldEvaluator.locals().data(), sizeof(bits));
    if (fieldResult.status != LyN::Script::EvalResult::kReturned || bits != 7) {
        std::fprintf(stderr, "SCR VM field check failed: status %u value %u (%s)\n", fieldResult.status, bits,
                     fieldResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator stockEvaluator(structureLocals);
    const u32 stockStream[] = {kOpLocalVar, 1, kNativeResetStock, 0};
    const LyN::Script::EvalResult stockResult = stockEvaluator.run(stockStream);

    if (stockResult.status != LyN::Script::EvalResult::kReturned ||
        !std::all_of(stockEvaluator.locals().begin() + kScalarBytes, stockEvaluator.locals().end(),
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
    aiProbe.add(kNativeCallAiNativeOperation, [&](LyN::Script::Evaluator& evaluator) {  // SCR_CallAINativeOperation
        const LyN::Script::Evaluator::Address stock = evaluator.popAddress();
        const std::string_view name = evaluator.popNarrowString();
        const u32 object = evaluator.takeObject();

        nativeProbe.seen = object == kProbeObjectHandle && name == "Test" && stock.size >= kStockBytes &&
                           std::all_of(stock.bytes, stock.bytes + kStockBytes, [](u8 byte) { return byte == 0; });
        evaluator.pushWord(nativeProbe.seen ? 23u : u32(-1));
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator nativeEvaluator(structureLocals);
    nativeEvaluator.setNatives(aiProbe);
    // clang-format off
    const u32 nativeStream[] = {
        kOpLocalVar,       0,                                   // destination
        kOpLocalVar,       1, kNativeResetStock,                // reset stock
        kOpNarrowString,   2, 0x74736554, 0,                    // narrow string "Test"
        kOpLocalVar,       1,                                   // stock address
        kOpObjectLiteral,  kProbeObjectHandle, kOpUltraObj,     // ultraobj
        kNativeCallAiNativeOperation,                           // SCR_CallAINativeOperation
        kOpAffect4,        0,
    };
    // clang-format on
    const LyN::Script::EvalResult nativeResult = nativeEvaluator.run(nativeStream);
    std::memcpy(&bits, nativeEvaluator.locals().data(), kScalarBytes);
    if (nativeResult.status != LyN::Script::EvalResult::kReturned || bits != 23 || !nativeProbe.seen) {
        std::fprintf(stderr, "SCR VM AI native bridge check failed: status %u value %u (%s)\n", nativeResult.status,
                     bits, nativeResult.reason.c_str());
        return 1;
    }

    // 0x700120's narrow literal is a pointer: a four-byte copy of it (affect4 here, popproc in
    // the LD_ procedures) still names the method
    nativeProbe.seen = false;
    LyN::Script::Evaluator pointerEvaluator(structureLocals);
    pointerEvaluator.setNatives(aiProbe);
    // clang-format off
    const u32 pointerStream[] = {
        kOpLocalVar,       0, kOpNarrowString, 2, 0x74736554, 0, kOpAffect4,   // local0 = "Test"
        kOpLocalVar,       1, kNativeResetStock,                               // reset stock
        kOpLocalVar,       0,                                                  // the copied pointer
        kOpLocalVar,       1,                                                  // stock address
        kOpObjectLiteral,  kProbeObjectHandle, kOpUltraObj,                    // ultraobj
        kNativeCallAiNativeOperation,                                          // SCR_CallAINativeOperation
        0,
    };
    // clang-format on
    const LyN::Script::EvalResult pointerResult = pointerEvaluator.run(pointerStream);
    if (pointerResult.status != LyN::Script::EvalResult::kReturned || !nativeProbe.seen ||
        pointerEvaluator.stackScalar() != std::optional<u32>(23))
        throw std::runtime_error("SCR narrow string pointer copy check failed: " + pointerResult.reason);

    // cint (0x6F48E0) keeps _ftol2's low 32 bits: 3e9 -> 3000000000, -2.7 -> -2, NaN -> 0
    for (const auto& [input, expected] :
         {std::pair<f32, u32>{3.0e9f, 3000000000u}, {-2.7f, u32(-2)}, {std::numeric_limits<f32>::quiet_NaN(), 0u}}) {
        LyN::Script::Evaluator cintEvaluator(scalarLocals);
        const u32 cintStream[] = {kOpLocalVar, 0, kOpFloatLiteral, std::bit_cast<u32>(input), kOpCint, kOpAffect4, 0};
        const LyN::Script::EvalResult cintResult = cintEvaluator.run(cintStream);
        u32 cintValue = 0;

        std::memcpy(&cintValue, cintEvaluator.locals().data(), kScalarBytes);
        if (cintResult.status != LyN::Script::EvalResult::kReturned || cintValue != expected)
            throw std::runtime_error("SCR cint _ftol2 check failed: " + std::to_string(cintValue));
    }

    struct ModifierProbe {
        bool found = false, set = false;
    } modifierProbe;
    LyN::Script::Registry modifierNatives = LyN::Script::natives();
    modifierNatives.add(kNativeObjMdfGet, [&](LyN::Script::Evaluator& evaluator) {  // OBJ_MDFGet(type, index)
        const i32 index = i32(evaluator.popWord());
        const u32 type = evaluator.popWord();
        modifierProbe.found =
            evaluator.takeObject() == kArbitraryObjectHandle && type == kVisualComponentType && index == 0;
        evaluator.pushWord(modifierProbe.found ? kModifierHandle : 0);

        return LyN::Script::NativeResult{};
    });

    modifierNatives.add(kNativeMdfSetf, [&](LyN::Script::Evaluator& evaluator) {  // MDF_Setf(param, index, value)
        const f32 value = evaluator.popFloat();
        const i32 index = i32(evaluator.popWord());
        const i32 param = i32(evaluator.popWord());

        modifierProbe.set =
            evaluator.takeModifier() == kModifierHandle && param == kSetfParameter && index == 1 && value == 0.25f;
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator modifierEvaluator(scalarLocals);
    modifierEvaluator.setNatives(modifierNatives);
    // clang-format off
    const u32 modifierStream[] = {
        kOpWordLiteral,   kVisualComponentType,                      // OBJ_MDFGet's type
        kOpWordLiteral,   0,                                         // its index
        kOpObjectLiteral, kArbitraryObjectHandle, kOpUltraObj,       // ultraobj(me)
        kNativeObjMdfGet,                                            // pushes the modifier token
        kOpUltraMdf,                                                 // ultramdf: select it
        kOpWordLiteral,   kSetfParameter,                            // MDF_Setf's parameter
        kOpWordLiteral,   1,                                         // its index
        kOpFloatLiteral,  std::bit_cast<u32>(0.25f),                 // its value
        kNativeMdfSetf,   0,
    };
    // clang-format on
    const LyN::Script::EvalResult modifierResult = modifierEvaluator.run(modifierStream);
    if (modifierResult.status != LyN::Script::EvalResult::kReturned || !modifierProbe.found || !modifierProbe.set)
        throw std::runtime_error("SCR modifier native stack/selection check failed: " + modifierResult.reason);

    struct VectorSetterProbe {
        bool set = false;
    } vectorSetterProbe;
    LyN::Script::Registry vectorSetterNatives = LyN::Script::natives();
    vectorSetterNatives.add(kNativeMdfSetv, [&](LyN::Script::Evaluator& evaluator) {  // MDF_Setv(param, index, vector)
        const std::array<f32, 3> value = evaluator.popVector();
        const i32 index = i32(evaluator.popWord());
        const i32 param = i32(evaluator.popWord());

        vectorSetterProbe.set = evaluator.takeModifier() == 0 && param == kSetvParameter && index == 0 &&
                                value == std::array<f32, 3>{1, 2, 3};
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator vectorSetterEvaluator(scalarLocals);
    vectorSetterEvaluator.setNatives(vectorSetterNatives);
    // clang-format off
    const u32 vectorSetterStream[] = {
        kOpWordLiteral,  kSetvParameter,                // MDF_Setv's parameter
        kOpWordLiteral,  0,                             // its index
        kOpFloatLiteral, std::bit_cast<u32>(1.0f),      // x
        kOpFloatLiteral, std::bit_cast<u32>(2.0f),      // y
        kOpFloatLiteral, std::bit_cast<u32>(3.0f),      // z
        kOpCvector,      kNativeMdfSetv,                // the vector, then the native
        0,
    };
    // clang-format on
    const LyN::Script::EvalResult vectorSetterResult = vectorSetterEvaluator.run(vectorSetterStream);
    if (vectorSetterResult.status != LyN::Script::EvalResult::kReturned || !vectorSetterProbe.set)
        throw std::runtime_error("SCR MDF_Setv argument check failed: " + vectorSetterResult.reason);

    struct ParticleProbe {
        bool emitterSet = false, reset = false;
    } particleProbe;
    LyN::Script::Registry particleNatives = LyN::Script::natives();

    // PAR_SubFX_Seti(subFx, param, index, value)
    particleNatives.add(kNativeParSubFxSeti, [&](LyN::Script::Evaluator& evaluator) {
        const i32 value = i32(evaluator.popWord());
        const i32 index = i32(evaluator.popWord());
        const i32 param = i32(evaluator.popWord());

        particleProbe.emitterSet = evaluator.popWord() == kArbitraryToken && param == kSubFxParameter &&
                                   index == kSubFxParameter && value == 1;
        return LyN::Script::NativeResult{};
    });

    particleNatives.add(kNativeParResetOldMatrix, [&](LyN::Script::Evaluator& evaluator) {  // PAR_ResetOldMatrix
        particleProbe.reset = evaluator.takeModifier() == kModifierHandle;
        return LyN::Script::NativeResult{};
    });

    particleNatives.add(kNativeObjMdfGet, [&](LyN::Script::Evaluator& evaluator) {  // OBJ_MDFGet(type, index)
        const i32 index = i32(evaluator.popWord());
        const u32 type = evaluator.popWord();
        evaluator.pushWord(evaluator.takeObject() == kArbitraryObjectHandle && type == kParticleComponentType &&
                                   index == 0
                               ? kModifierHandle
                               : 0);

        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator particleEvaluator(scalarLocals);
    particleEvaluator.setNatives(particleNatives);
    // clang-format off
    const u32 particleStream[] = {
        kOpWordLiteral,   kArbitraryToken,                              // PAR_SubFX_Seti's sub-FX
        kOpWordLiteral,   kSubFxParameter,                              // its parameter
        kOpWordLiteral,   kSubFxParameter,                              // its index
        kOpWordLiteral,   1,                                            // its value
        kNativeParSubFxSeti,
        kOpWordLiteral,   kParticleComponentType,                       // OBJ_MDFGet's type
        kOpWordLiteral,   0,                                            // its index
        kOpObjectLiteral, kArbitraryObjectHandle, kOpUltraObj,          // ultraobj(me)
        kNativeObjMdfGet, kOpUltraMdf,                                  // ultramdf(the emitter's modifier)
        kNativeParResetOldMatrix,
        0,
    };
    // clang-format on
    const LyN::Script::EvalResult particleResult = particleEvaluator.run(particleStream);
    if (particleResult.status != LyN::Script::EvalResult::kReturned || !particleProbe.emitterSet ||
        !particleProbe.reset)
        throw std::runtime_error("SCR PAR native stack/selection check failed: " + particleResult.reason);

    // SCR_MainActorSet / Get on the engine's slots (DAT_00DA7338), which need no world
    LyN::Script::Evaluator actorEvaluator(scalarLocals);
    // clang-format off
    const u32 actorStream[] = {
        kOpWordLiteral, 0,                                              // SCR_MainActorSet's slot
        kOpWordLiteral, kArbitraryToken,                                // its actor
        kNativeMainActorSet,
        kOpLocalVar,    0,                                              // destination
        kOpWordLiteral, 0,                                              // SCR_MainActorGet's slot
        kNativeMainActorGet,
        kOpAffect4,     0,
    };
    // clang-format on
    const LyN::Script::EvalResult actorResult = actorEvaluator.run(actorStream);
    u32 actorValue = 0;
    std::memcpy(&actorValue, actorEvaluator.locals().data(), kScalarBytes);
    LyN::Script::mainActorsClear();
    if (actorResult.status != LyN::Script::EvalResult::kReturned || actorValue != kArbitraryToken)
        throw std::runtime_error("SCR main actor native stack check failed: " + actorResult.reason);

    // Two 140-byte stocks side by side: the second one (filled with 0, 1, 2, ...) is copied over the first
    LyN::Script::Variables copyLocals;
    copyLocals.bufferSize = 2 * kStockBytes;
    copyLocals.initial.resize(2 * kStockBytes);
    copyLocals.entries.resize(2);
    for (u32 i = 0; i < 2; ++i) {
        copyLocals.entries[i].index = i;
        copyLocals.entries[i].position = i * kStockBytes;
        copyLocals.entries[i].size = kStockBytes;
    }

    for (u32 i = 0; i < kStockBytes; ++i) copyLocals.initial[kStockBytes + i] = u8(i);
    LyN::Script::Evaluator copyEvaluator(copyLocals);
    const u32 copyStream[] = {kOpLocalVar, 0, kOpLocalVar, 1, kOpAffectBytes, kStockBytes, 0};
    const LyN::Script::EvalResult copyResult = copyEvaluator.run(copyStream);

    if (copyResult.status != LyN::Script::EvalResult::kReturned ||
        !std::equal(copyEvaluator.locals().begin(), copyEvaluator.locals().begin() + kStockBytes,
                    copyEvaluator.locals().begin() + kStockBytes)) {
        std::fprintf(stderr, "SCR VM 140-byte copy check failed: status %u (%s)\n", copyResult.status,
                     copyResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator switchEvaluator(scalarLocals);
    // clang-format off
    const u32 switchStream[] = {
        kOpLocalVar,    0,                  // assignment target
        kOpWordLiteral, 1,                  // switch value
        kOpSwitch,      3,                  // default pair, then cases 0 and 1
        0,              0, 0, 6,            // table starts at 6; case 0 points to word 12
        1,              9,                  // case 1 points to word 15
        kOpWordLiteral, 4, 0, kOpWordLiteral, 9, kOpAffect4, 0,
    };
    // clang-format on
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
    setter.variables.bufferSize = kScalarBytes;
    setter.variables.entries.push_back(scalarVariable);
    // clang-format off
    setter.nodes = {
        kOpPopProc,  4, 0,                              // popproc 4 bytes to local offset 0
        kOpGlobal,   kModelGlobalOffset, 4,             // model global offset 20
        kOpLocalVar, 0,                                 // procedure local argument
        kOpAffect4,                                     // affect4
        0,
    };
    // clang-format on
    callProgram.libraries.back().second.procedures.push_back(std::move(setter));
    LyN::Script::Procedure echo;
    echo.name = "Echo";
    echo.variables.bufferSize = kScalarBytes;
    echo.variables.entries.push_back(scalarVariable);
    // clang-format off
    echo.nodes = {
        kOpPopProc,      4, 0,                          // popproc
        kOpOutProcStack,                                // outprocstack
        kOpLocalVar,     0,                             // local return value
        kOpReturnPP,     4, 0,                          // returnpp
    };
    // clang-format on

    callProgram.libraries.back().second.procedures.push_back(std::move(echo));
    LyN::Script::Procedure byReference;
    byReference.name = "ByRef";
    byReference.variables.bufferSize = kScalarBytes;
    byReference.variables.entries.push_back(scalarVariable);
    // clang-format off
    byReference.nodes = {
        kOpPopPProc,    4, 0,                           // 0x6FB1F0: bind the caller's scalar address
        kOpLocalVar,    0,                              // write through that address
        kOpWordLiteral, 31, kOpAffect4, 0,
    };
    // clang-format on
    callProgram.libraries.back().second.procedures.push_back(std::move(byReference));
    LyN::Script::Variables callGlobals;
    callGlobals.bufferSize = 24;
    LyN::Script::Evaluator callEvaluator(scalarLocals, &callGlobals, &callProgram);

    // clang-format off
    const u32 callStream[] = {
        kOpInProcStack,                                                  // inprocstack
        kOpWordLiteral, 42,                                              // argument
        kOpCall,        kCallLibraryAny, 2, 0x56746553, 0x65756C61,           // call "SetValue"
        0,
    };
    // clang-format on
    const LyN::Script::EvalResult callResult = callEvaluator.run(callStream);
    std::memcpy(&bits, callEvaluator.globals().data() + kModelGlobalOffset, kScalarBytes);
    if (callResult.status != LyN::Script::EvalResult::kReturned || bits != 42) {
        std::fprintf(stderr, "SCR VM procedure argument/global check failed: status %u value %u (%s)\n",
                     callResult.status, bits, callResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator returnEvaluator(scalarLocals, &callGlobals, &callProgram);
    // clang-format off
    const u32 returnStream[] = {
        kOpLocalVar,    0,                              // caller's assignment destination stays on its stack
        kOpInProcStack,                                 // inprocstack records that stack depth
        kOpWordLiteral, 17, kOpCall, kCallLibraryAny, 2, 0x6F686345, 0,   // call "Echo"
        kOpAffect4,     0,
    };
    // clang-format on
    const LyN::Script::EvalResult returnResult = returnEvaluator.run(returnStream);
    std::memcpy(&bits, returnEvaluator.locals().data(), kScalarBytes);
    if (returnResult.status != LyN::Script::EvalResult::kReturned || bits != 17) {
        std::fprintf(stderr, "SCR VM procedure return check failed: status %u value %u (%s)\n", returnResult.status,
                     bits, returnResult.reason.c_str());
        return 1;
    }

    LyN::Script::Evaluator byReferenceEvaluator(scalarLocals, &callGlobals, &callProgram);
    // clang-format off
    const u32 byRefStream[] = {
        kOpInProcStack, kOpLocalVar, 0,
        kOpCall,        kCallLibraryAny, 2, 0x65527942, 0x00000066,           // call "ByRef"
        0,
    };
    // clang-format on
    const LyN::Script::EvalResult byReferenceResult = byReferenceEvaluator.run(byRefStream);
    std::memcpy(&bits, byReferenceEvaluator.locals().data(), kScalarBytes);
    if (byReferenceResult.status != LyN::Script::EvalResult::kReturned || bits != 31)
        throw std::runtime_error("SCR by-reference procedure argument did not write caller");

    LyN::Script::Procedure waitEcho;
    waitEcho.name = "WaitEcho";
    waitEcho.variables.bufferSize = kScalarBytes;
    waitEcho.variables.entries.push_back(scalarVariable);

    // clang-format off
    waitEcho.nodes = {
        kOpPopProc,      4, 0,                          // popproc: retain caller's value
        kOpFloatLiteral, std::bit_cast<u32>(0.5f),
        kOpWait,                                        // wait inside the procedure
        kOpOutProcStack,                                // outprocstack
        kOpLocalVar,     0,
        kOpReturnPP,     4, 0,                          // returnpp the retained local
    };
    // clang-format on
    callProgram.libraries.back().second.procedures.push_back(std::move(waitEcho));
    LyN::Script::Evaluator waitCallEvaluator(scalarLocals, &callGlobals, &callProgram);
    // clang-format off
    const u32 waitCallStream[] = {
        kOpLocalVar,    0,                                               // destination survives the yield
        kOpInProcStack, kOpWordLiteral, 77,
        kOpCall,        kCallLibraryAny, 2, 0x74696157, 0x6F686345,          // call "WaitEcho"
        kOpAffect4,     0,
    };
    // clang-format on

    const auto waitingCall = waitCallEvaluator.run(waitCallStream);
    if (waitingCall.status != LyN::Script::EvalResult::kWaiting || waitingCall.nextWord != 5 ||
        waitingCall.waitSeconds != 0.5f)
        throw std::runtime_error("SCR procedure wait did not yield to the parent");
    const auto resumedCall = waitCallEvaluator.run(waitCallStream, waitingCall.nextWord);
    std::memcpy(&bits, waitCallEvaluator.locals().data(), kScalarBytes);
    if (resumedCall.status != LyN::Script::EvalResult::kReturned || bits != 77)
        throw std::runtime_error("SCR procedure wait did not preserve its local and caller stack");

    LyN::Script::Procedure outerWait;
    outerWait.name = "OuterWait";
    outerWait.variables.bufferSize = kScalarBytes;
    outerWait.variables.entries.push_back(scalarVariable);
    // clang-format off
    outerWait.nodes = {
        kOpPopProc,     4, 0,                                            // caller's argument
        kOpInProcStack,                                                  // preserve outer call frame
        kOpLocalVar,    0,
        kOpCall,        kCallLibraryAny, 2, 0x74696157, 0x6F686345,          // call "WaitEcho"
        kOpReturnPP,    4, 0,                                            // return WaitEcho's result
    };
    // clang-format on

    callProgram.libraries.back().second.procedures.push_back(std::move(outerWait));
    LyN::Script::Evaluator nestedWaitEvaluator(scalarLocals, &callGlobals, &callProgram);
    // clang-format off
    const u32 nestedWaitStream[] = {
        kOpLocalVar,    0,
        kOpInProcStack, kOpWordLiteral, 83,
        kOpCall,        kCallLibraryAny, 3, 0x6574754F, 0x69615772, 0x00000074,   // call "OuterWait"
        kOpAffect4,     0,
    };
    // clang-format on
    const auto nestedWaiting = nestedWaitEvaluator.run(nestedWaitStream);
    const auto nestedResumed = nestedWaitEvaluator.run(nestedWaitStream, nestedWaiting.nextWord);
    std::memcpy(&bits, nestedWaitEvaluator.locals().data(), kScalarBytes);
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
    eventNatives.add(kNativeObjResurrect, [&](LyN::Script::Evaluator& evaluator) {  // OBJ_Resurrect
        eventProbe.resurrected = evaluator.takeObject() == kArbitraryObjectHandle;
        return LyN::Script::NativeResult{};
    });

    eventNatives.add(kNativeObjRotateLocalY, [&](LyN::Script::Evaluator& evaluator) {  // OBJ_RotateLocalY(angle)
        const f32 y = evaluator.popFloat();
        eventProbe.rotated = evaluator.takeObject() == kArbitraryObjectHandle && y == 0.5f;
        return LyN::Script::NativeResult{};
    });

    eventNatives.add(kNativeCamViewFocalSet, [&](LyN::Script::Evaluator& evaluator) {  // CAM_ViewFocalSet(view, focal)
        const f32 value = evaluator.popFloat();
        eventProbe.focal = evaluator.popWord() == 0 && value == 0.6f;
        return LyN::Script::NativeResult{};
    });

    LyN::Script::Evaluator eventEvaluator(scalarLocals);
    eventEvaluator.setNatives(eventNatives);
    // clang-format off
    const u32 eventStream[] = {
        kOpObjectLiteral, kArbitraryObjectHandle, kOpUltraObj,           // ultraobj(me)
        kNativeObjResurrect,
        kOpObjectLiteral, kArbitraryObjectHandle, kOpUltraObj,           // ultraobj(me)
        kOpFloatLiteral,  std::bit_cast<u32>(0.5f),                      // the angle
        kNativeObjRotateLocalY,
        kOpWordLiteral,   0,                                             // the view
        kOpFloatLiteral,  std::bit_cast<u32>(0.6f),                      // the focal
        kNativeCamViewFocalSet,
        0,
    };
    // clang-format on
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
    destroyNatives.add(kNativeObjDestroyRequest, [&](LyN::Script::Evaluator& evaluator) {  // OBJ_DestroyRequest
        destroyProbe.destroyed = evaluator.takeObject();
        return destroyProbe.destroyed == evaluator.baseObject()
                   ? LyN::Script::NativeResult{LyN::Script::NativeResult::kAborted, {}}
                   : LyN::Script::NativeResult{};
    });

    LyN::Script::Program destroyProgram;
    destroyProgram.globals.bufferSize = 8;
    destroyProgram.globals.initial.assign(8, 0);
    destroyProgram.libraries.emplace_back();
    LyN::Script::Procedure destroyMe;
    destroyMe.name = "Destroy";
    // clang-format off
    destroyMe.nodes = {
        kOpObjectLiteral, kArbitraryObjectHandle, kOpUltraObj,           // ultraobj(me)
        kNativeObjDestroyRequest,                                        // OBJ_DestroyRequest: status 3
        kOpGlobal, 0, 4, kOpWordLiteral, 9, kOpAffect4,                  // global[0] = 9, never reached
        kOpReturn,
    };
    // clang-format on
    destroyProgram.libraries.back().second.procedures.push_back(std::move(destroyMe));
    destroyProgram.rules.emplace_back();
    LyN::Script::Rule laterRule;

    laterRule.name = "Later";  // file order 0: runs after "Destroyer" (0x639A40)
    laterRule.sectionApply = 0xFFFF;
    laterRule.execution = {kOpGlobal, 0, 4, kOpWordLiteral, 7, kOpAffect4, 0};
    LyN::Script::Rule destroyer;
    destroyer.name = "Destroyer";
    destroyer.sectionApply = 0xFFFF;
    // clang-format off
    destroyer.execution = {
        kOpInProcStack, kOpCall, kCallLibraryAny, 2, 0x74736544, 0x00796F72,  // call "Destroy"
        kOpGlobal, 4, 4, kOpWordLiteral, 5, kOpAffect4,                  // global[4] = 5
        0,
    };
    // clang-format on
    destroyProgram.rules.back().second.rules = {std::move(laterRule), std::move(destroyer)};
    LyN::Script::Runtime destroyRuntime(destroyProgram, nullptr, kArbitraryObjectHandle, &destroyNatives);
    const LyN::Script::TickResult destroyTick = destroyRuntime.tick(1.0f / 60.0f);
    u32 laterValue = 0, callerValue = 0;

    std::memcpy(&laterValue, destroyRuntime.globals().data(), kScalarBytes);
    std::memcpy(&callerValue, destroyRuntime.globals().data() + 4, kScalarBytes);
    const auto& destroyStates = destroyRuntime.rules().entries();
    if (!destroyTick.ok() || !destroyTick.aborted() || destroyProbe.destroyed != kArbitraryObjectHandle || laterValue ||
        callerValue || destroyStates[1].resumeWord != 0 || !(destroyStates[1].flags & 1u))
        throw std::runtime_error("SCR OBJ_DestroyRequest status 3 check failed: " + destroyTick.evaluation.reason);
    std::printf(
        "SCR VM scalar/wait/branch/vector/global/field/copy/switch/call/native check: 1.25, 0.5 s, 2, 3/6/9, array[3]=7, field=7, copy=140, switch=9, cast=-3, constructed=2/4/6, call=42, return=17, byref=31, wait-return=77/83, native=23, string pointer copy=23, cint=3000000000/-2/0, own destroy=status 3\n");

    return 0;
}

}  // namespace Host::Tools
