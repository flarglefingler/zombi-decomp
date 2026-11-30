// zd_scr: the SCR script tool. `zd_scr <Data dir> --check` reads every shipped SCR resource with the engine's reader
// (the rule lists .eru, models .mdl, instance graphs .ins, procedure libraries .efg / .efl and functions .efc) and
// checks the engine's natives on a world built from the shipped data: the sniper line effect and its modifier
// commands, the sector query, the object rotation scaled by the event cue, OBJ_MDFGet / MDF_* / the AI native method,
// object references, OBJ_DuplicatePosSet / OBJ_DestroyRequest, a selected modifier's globals, the Front Gates' init
// function, material animations, the shipped text library and the Front Gates' rules through the frame scheduler.
// `zd_scr [<Data dir>] --vm-check` runs the evaluator's opcode streams alone (ScrVmCheck.cpp, no data needed).
// Specified by docs/gameplay/flow/scripts.md.
// Was: scr.cpp.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "AiNative/AiNativeModifier.h"
#include "AiNative/Engine.h"
#include "BigFile/Archive.h"
#include "Events/TrackList.h"
#include "Gear/Logging/Log.h"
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
#include "Tools/ScrVmCheck.h"
#include "World/Objects.h"
#include "World/World.h"

using namespace Host::Tools;  // the stream words of ScrVmCheck.h (kOpLocalVar, kNativeObjMdfGet, ...)

namespace {

// Sizes of the variables and strings the streams work on.
constexpr u32 kScalarBytes = 4;          // a scalar: one 32-bit word
constexpr u32 kVectorBytes = 12;         // a vector: three adjacent 32-bit floats
constexpr size_t kCharsPerWord = 4;      // a string literal / a procedure's name is packed four characters to a word
constexpr size_t kBitsPerByte = 8;       // the shift of one character in a packed word
constexpr u32 kTextCreateNameWords = 4;  // "LD_Text_Create" (14 characters) in four words

// The shipped objects and resources the check loads (the big-file keys; the names are the files' own where known).
constexpr u32 kSniperLineResourceKey = 0x95D00CCEu;   // the sniper line effect's .gfx resource (EFF type 2)
constexpr u32 kSniperLineObjectKey = 0x95D00CCFu;     // the object that holds it (ultraobj's object in Snipe_Update)
constexpr u32 kSniperLineMaterialKey = 0xE4200F98u;   // [I] the line's material (VFX_Laser_Sniper.mat, scripts.md)
constexpr u32 kTowerSectorWorldKey = 0x91D00753u;     // MThaTower_SECTO.wor
constexpr u32 kProbeObjectKey = 0x60006592u;          // the shipped two-AI object the probes call
constexpr u32 kCloudSkyFoggyKey = 0x7DD06AA3u;        // CloudSkyFoggy's object (the init animates it)
constexpr u32 kFontObjectKey = 0xF6000BA2u;           // the font object the text library needs loaded
constexpr u32 kHelicopterGraphKey = 0xE4200579;       // the shipped helicopter script graph (an .ins)
constexpr u32 kFrontGatesGraphKey = 0x5F10C6AF;       // the Front Gates' shipped SCR graph (an .ins)
constexpr u32 kFrontGatesInitKey = 0x5F10C6B6u;       // its init function (0x5F10C6B6)
constexpr u32 kFrontGatesZoneObjectKey = 0x5F10BCE3;  // [I] the zone object its Start_Thunder test asks about

// What the Front Gates' instance globals are bound to (the placed objects and the curve).
constexpr u32 kThunder01Key = 0xADD18633u;      // c_thunder01
constexpr u32 kLightingCurveKey = 0x06D10275u;  // c_lighting_curve
constexpr u32 kDoorRotateKey = 0x5F10C1F9u;     // c_door_rotate

// The classes and methods the AI native probe is registered under (0x6688B0's class-69 search and raw-stock ABI).
constexpr u32 kTriggerTestClassHash = 0x71DDC7CAu;  // sharedLib::TriggerTest
constexpr u32 kActorPivotMethodHash = 0xED5A2056u;  // Test_ActorPivotInBV
constexpr u32 kStockClassHash = 0xA423B612u;        // the stock's class id in the method's parameters (scripts.md 2)
constexpr u32 kStockPivotOffset = 0x28;             // where Test_ActorPivotInBV's zone word sits in the stock
constexpr u32 kPivotMarker = 0x12345678u;           // the stock's marker word; also an unused object

// What the probes answer, to see which path ran.
constexpr i32 kMethodAnswer = 23;    // Test_ActorPivotInBV's answer when its arguments are right
constexpr i32 kMethodMismatch = -2;  // ... and when they are not
constexpr i32 kMethodMissing = -1;   // SCR_CallAINativeOperation's answer for a missing method or object
constexpr i32 kRunNotReturned = -3;  // callAI's own answer when the stream did not return

// Offsets of the Front Gates' and the helicopter's model globals.
constexpr u32 kHelicopterInitSpeedOffset = 20;  // the global that SCR_Helico_SetInitSpeed writes (a float)
constexpr u32 kScriptGlobalOffset = 4;          // global[4]: what the two scripts write in the selection check

// The kinds of SCR resource, by suffix (the kind indexes the counts).
constexpr int kKindRuleList = 0;          // .eru
constexpr int kKindModel = 1;             // .mdl
constexpr int kKindInstanceGraph = 2;     // .ins
constexpr int kKindProcedureLibrary = 3;  // .efg
constexpr int kKindProcedureList = 4;     // .efl
constexpr int kKindScriptFunction = 5;    // .efc

// The shipped data's totals the census must reach.
constexpr unsigned kExpectedGraphs = 23;      // instance graphs
constexpr size_t kExpectedLinkedCalls = 518;  // procedure calls linked across the graphs
constexpr size_t kExpectedLinkedRules = 88;   // rules linked across the graphs

// The fonts and the text layout the text-library check expects.
constexpr size_t kFontSourceCount = 17;         // the font sources (FONTS.mat)
constexpr ptrdiff_t kBuiltFontSourceCount = 4;  // of which four FOD sources are built
constexpr u32 kFontTextureSize = 512;           // the first font's texture, in pixels, both ways
constexpr size_t kLetterA = 65;                 // 'A': a glyph the first font must have a UV rectangle for
constexpr i32 kLayoutWidth = 1280;              // the screen the layout is checked on
constexpr i32 kLayoutHeight = 720;

// The keys of MDF_Setv on the sniper line effect (docs/gameplay/flow/scripts.md: Snipe_Update sets 100, 101, 150, 151).
constexpr u32 kEffectKeyPointA = 100;  // the line's point A
constexpr u32 kEffectKeyPointB = 101;  // the line's point B
constexpr u32 kEffectKeyBasis = 150;   // the basis (its first axis)

// Sector queries: the capacity of the previous-sector list, and the values two scripts write into their global[4].
constexpr u32 kSectorCapacity = 8;       // sectors the update reports
constexpr u32 kOtherGlobalValue = 0x31;  // the value written into the other script's global[4]
constexpr u32 kOwnGlobalValue = 0x32;    // the value written into the running script's global[4]

// A quarter turn in radians (the rotation natives' angle).
constexpr f32 kQuarterTurn = 1.5707964f;

// The sky layer's first RGBA colour, the parameter of MATANIM_SetFloat4 (0x80015 to 0x80018, docs/formats/material.md)
constexpr u32 kSkyLayerColorParameter = 0x80015;

// A literal float, vector, or narrow string's words in a compiled stream
std::vector<u32> floatWords(f32 value) { return {kOpFloatLiteral, std::bit_cast<u32>(value)}; }

std::vector<u32> vectorWords(f32 x, f32 y, f32 z) {
    return {kOpFloatLiteral, std::bit_cast<u32>(x), kOpFloatLiteral, std::bit_cast<u32>(y),
            kOpFloatLiteral, std::bit_cast<u32>(z), kOpCvector};
}

std::vector<u32> stringWords(std::string_view text) {
    std::vector<u32> words = {kOpNarrowString, u32(text.size() / kCharsPerWord + 1)};
    for (size_t at = 0; at <= text.size(); at += kCharsPerWord) {
        u32 packed = 0;
        for (size_t i = 0; i < kCharsPerWord && at + i < text.size(); ++i)
            packed |= u32(u8(text[at + i])) << (i * kBitsPerByte);
        words.push_back(packed);
    }

    return words;
}

// Runs words with the engine's natives on a world (the frame's object `baseObject`): the status and
// the scalar or vector left on the stack
struct WorldRun {
    LyN::Script::EvalResult result;
    std::optional<u32> value;
    std::array<f32, 3> vector{};
};

WorldRun runOnWorld(LyN::Script::Environment& environment, std::vector<std::vector<u32>> parts, u32 baseObject = 0,
                    std::span<const u8> stockBytes = {}) {
    // local 0: a vector the stream may assign; local 1: a 140-byte stock
    LyN::Script::Variables locals;
    locals.bufferSize = kVectorBytes + kStockBytes;
    locals.initial.assign(locals.bufferSize, 0);
    std::copy(stockBytes.begin(), stockBytes.end(), locals.initial.begin() + kVectorBytes);
    locals.entries.resize(2);
    locals.entries[0].size = kVectorBytes;
    locals.entries[1].index = 1;
    locals.entries[1].position = kVectorBytes;
    locals.entries[1].size = kStockBytes;
    LyN::Script::Evaluator evaluator(locals, nullptr, nullptr, &environment, baseObject);
    std::vector<u32> code;
    for (const auto& part : parts) code.insert(code.end(), part.begin(), part.end());
    code.push_back(0);
    WorldRun run{evaluator.run(code), evaluator.stackScalar()};
    std::memcpy(run.vector.data(), evaluator.locals().data(), kVectorBytes);

    return run;
}

}  // namespace

// main stays one function. Cutting the --check body into steps (the sniper line, the sectors, the natives, the text
// library, the census and the Front Gates' init / AI method / rules as file-local functions) was tried and undone:
// the compiler inlines the steps, but the lambdas and local types of main move into them and get other symbol names
// (27 symbols only on one side) and the compare / branch counts of main change by a few (the float instructions do
// not), which cleanup_asm_compare.py does not accept as the same code.
int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc == 2 && std::string(argv[1]) == "--vm-check") return Host::Tools::vmCheck();
    if (argc == 3 && std::string(argv[2]) == "--vm-check") return Host::Tools::vmCheck();  // the Data dir unused
    if (argc != 3 || std::string(argv[2]) != "--check") {
        std::fprintf(stderr, "usage: zd_scr [<Data dir>] --vm-check | zd_scr <Data dir> --check\n");
        return 2;
    }

    try {
        const LyN::BigFile::Library library{std::filesystem::path(argv[1])};

        // Both shipped .gfx resources use EFF type 2. Check the resource
        // serialization and 0x200C00/1's A/B/Z update on the actual sniper line.
        auto sniper = LyN::K3D::EffectModifier::load(library, kSniperLineResourceKey, kSniperLineObjectKey);
        const auto& line = sniper->effect();
        if (line.type != 2 || line.materialKey != kSniperLineMaterialKey || line.width < 0.019f ||
            line.width > 0.021f || line.vectors[0].x != -195.625f || line.vectors[0].y != -67.5f ||
            !sniper->setv(kEffectKeyPointA, {1, 2, 3}) || sniper->effect().vectors[0].x != 1 ||
            sniper->effect().vectors[1].x != line.vectors[1].x)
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
            kTriggerTestClassHash, "sharedLib::TriggerTest",
            [](const reflx::Resource*, const reflx::Resource*) -> ai::Model* { return new ai::Model; });
        static const reflx::Method method{
            "Test_ActorPivotInBV", kActorPivotMethodHash, 0, [](ai::Model*, const reflx::MethodParams* params) -> i32 {
                u32 first = 0;
                if (params && params->data && params->size >= kScalarBytes)
                    std::memcpy(&first, params->data, kScalarBytes);
                return params && params->size == kStockBytes && params->classHash == kStockClassHash && !params->flag &&
                               first == kPivotMarker
                           ? kMethodAnswer
                           : kMethodMismatch;
            }};
        classes.methodRegister(kTriggerTestClassHash, &method);
        LyN::World::Objects world(library, classes);

        // The shipped Tower sector graph exercises 0x602340's three-radius actor query and
        // 0x600E50's active links without fabricating a thunder-specific section state.
        const auto sectorBytes = library.read(kTowerSectorWorldKey);  // MThaTower_SECTO.wor
        if (!sectorBytes) throw std::runtime_error("SCR sector world missing");
        const LyN::World::World sectorWorld =
            LyN::World::parse(kTowerSectorWorldKey, LyN::Resource::Resource(*sectorBytes));
        LyN::K3D::SectorSystem sectors;

        sectors.build({sectorWorld});
        world.setSectors(&sectors);
        const auto* sectorBlock = sectorWorld.sectors ? &*sectorWorld.sectors : nullptr;
        if (!sectorBlock || sectorBlock->sectors.empty()) throw std::runtime_error("SCR shipped sector block missing");
        const LyN::World::Sector& firstSector = sectorBlock->sectors.front();
        const Gear::Vec3 centre = (firstSector.boxMin + firstSector.boxMax) * 0.5f;
        u32 previous[kSectorCapacity]{};
        u32 previousCount = world.sectorUpdateApply(centre, kSectorCapacity, previous, 0);

        if (!previousCount || world.sectorInactive(firstSector.index))
            throw std::runtime_error("SCR sector did not raise from player position");
        previousCount = world.sectorUpdateApply({100000, 100000, 100000}, kSectorCapacity, previous, previousCount);
        if (previousCount || !world.sectorInactive(firstSector.index))
            throw std::runtime_error("SCR sector did not lower after leaving it");
        if (!world.load(kProbeObjectKey)) throw std::runtime_error("SCR native probe object did not load");
        {
            // OBJ_RotateLocal (0x6D1A00) and OBJ_RotateGlobal (0x6D1500) scale their angles by the
            // event cue's fraction (DAT_00DAD3BC) while an event applies (DAT_00DAD3B8), and not
            // otherwise: a quarter turn at fraction 0.5 turns by an eighth
            LyN::Objects::GameObject* turned = world.loadedObject(kProbeObjectKey);
            const Gear::Mat4 before = turned->matrix;
            auto& scale = LyN::Events::eventCueScale();

            scale = {true, 0.5f};
            LyN::Objects::OBJ_RotateLocal(turned, 0, 0, kQuarterTurn);
            const f32 eventCos = turned->matrix.at(0, 0) * before.at(0, 0) + turned->matrix.at(1, 0) * before.at(1, 0) +
                                 turned->matrix.at(2, 0) * before.at(2, 0);
            turned->matrixSetM44(&before);
            scale = {false, 0.5f};
            LyN::Objects::OBJ_RotateGlobal(turned, 0, 0, kQuarterTurn);
            const f32 plainCos = turned->matrix.at(0, 0) * before.at(0, 0) + turned->matrix.at(1, 0) * before.at(1, 0) +
                                 turned->matrix.at(2, 0) * before.at(2, 0);
            turned->matrixSetM44(&before);
            scale = {};
            if (std::fabs(eventCos - 0.70710678f) > 1e-4f || std::fabs(plainCos) > 1e-4f)
                throw std::runtime_error("OBJ rotation event cue scale check failed");
        }

        // The engine's natives through the evaluator, on the world's objects (scr::Environment's
        // 32-bit words for the PC's pointers, T108)
        LyN::Script::Environment environment(world);
        auto wordLiteral = [](u32 value) { return std::vector<u32>{kOpWordLiteral, value}; };
        auto selectObject = [](u32 value) { return std::vector<u32>{kOpObjectLiteral, value, kOpUltraObj}; };
        auto selectModifier = [](u32 value) { return std::vector<u32>{kOpWordLiteral, value, kOpUltraMdf}; };

        if (!world.load(kSniperLineObjectKey)) throw std::runtime_error("EFF sniper object did not load");

        // OBJ_MDFGet(type, index) on ultraobj's object, then MDF_Setv(param, index, vector) on
        // ultramdf's modifier: the shipped Snipe_Update's calls
        const auto effectHandle = runOnWorld(environment, {wordLiteral(LyN::K3D::kComponentEffect),
                                                           wordLiteral(0),
                                                           selectObject(kSniperLineObjectKey),
                                                           {kNativeObjMdfGet}})
                                      .value;
        auto* effectObject = world.loadedObject(kSniperLineObjectKey);
        LyN::K3D::EffectModifier* effect = nullptr;

        if (effectObject)
            for (const auto& part : effectObject->modifiers())
                if (part->type() == LyN::K3D::kComponentEffect)
                    effect = dynamic_cast<LyN::K3D::EffectModifier*>(part.get());
        auto setv = [&](u32 param, std::array<f32, 3> vectorValue) {
            return runOnWorld(environment, {selectModifier(*effectHandle),
                                            wordLiteral(param),
                                            wordLiteral(0),
                                            vectorWords(vectorValue[0], vectorValue[1], vectorValue[2]),
                                            {kNativeMdfSetv}})
                       .result.status == LyN::Script::EvalResult::kReturned;
        };

        if (!effectHandle || !*effectHandle || !effect || !setv(kEffectKeyPointB, {7, 8, 9}) ||
            effect->effect().vectors[1].x != 7 || !setv(kEffectKeyBasis, {4, 5, 6}) || effect->effect().basis[0].z != 6)
            throw std::runtime_error("EFF sniper world modifier command failed");

        // SCR_CallAINativeOperation: the object's class-69 method by name, with the raw stock
        std::array<u8, kStockBytes> stock{};
        const u32 marker = kPivotMarker;
        std::memcpy(stock.data(), &marker, kScalarBytes);
        auto callAI = [&](u32 target, std::string_view name) {
            const WorldRun run = runOnWorld(
                environment,
                {stringWords(name), {kOpLocalVar, 1}, selectObject(target), {kNativeCallAiNativeOperation}}, 0, stock);

            return run.result.status == LyN::Script::EvalResult::kReturned && run.value ? i32(*run.value)
                                                                                        : kRunNotReturned;
        };

        if (callAI(kProbeObjectKey, "Test_ActorPivotInBV") != kMethodAnswer ||
            callAI(kProbeObjectKey, "MissingMethod") != kMethodMissing ||
            callAI(kPivotMarker, "Test_ActorPivotInBV") != kMethodMissing)
            throw std::runtime_error("SCR native world dispatch check failed");

        // MDF_ControlApplySet / RenderSet on a handle, and on ultramdf's packed reference to the
        // selected object's first AI modifier (0x66E140: type 69 << 17, ordinal 0, bit 0)
        const auto modifierHandle = runOnWorld(environment, {wordLiteral(LyN::AiNative::kComponent),
                                                             wordLiteral(0),
                                                             selectObject(kProbeObjectKey),
                                                             {kNativeObjMdfGet}})
                                        .value;

        auto control = [&](std::vector<u32> selection, u32 native, bool on) {
            return runOnWorld(environment, {selection, wordLiteral(on ? 1 : 0), {native}}).result.status ==
                   LyN::Script::EvalResult::kReturned;
        };

        LyN::Objects::GameObject* probeObject = world.loadedObject(kProbeObjectKey);
        if (!probeObject) throw std::runtime_error("SCR native probe object vanished");
        MDF* aiModifier = LyN::Objects::OBJ_MDFGet(probeObject, LyN::AiNative::kComponent, 0);
        if (!modifierHandle || !*modifierHandle || (*modifierHandle & 1u) || !aiModifier ||
            !control(selectModifier(*modifierHandle), kNativeMdfControlApplySet, false) ||
            LyN::Objects::MDF_IsApply(aiModifier) ||
            !control(selectModifier(*modifierHandle), kNativeMdfControlRenderSet, true))
            throw std::runtime_error("SCR 32-bit modifier handle check failed");
        std::vector<u32> packed = selectObject(kProbeObjectKey);
        const std::vector<u32> packedModifier = selectModifier(1u | (0u << 1) | (LyN::AiNative::kComponent << 17));
        packed.insert(packed.end(), packedModifier.begin(), packedModifier.end());
        if (!control(packed, kNativeMdfControlApplySet, true) || !LyN::Objects::MDF_IsApply(aiModifier))
            throw std::runtime_error("SCR packed modifier reference check failed");

        // SCR_ObjRefResolve: a live object's serial to its SCR word
        const u32 serial = probeObject->debugSerialGet();
        const auto objectHandle = runOnWorld(environment, {wordLiteral(serial), {kNativeObjRefResolve}}).value;
        if (!objectHandle || !*objectHandle || callAI(*objectHandle, "Test_ActorPivotInBV") != kMethodAnswer)
            throw std::runtime_error("SCR live object reference did not select its AI object");

        // OBJ_DuplicatePosSet, OBJ_PosGet, and OBJ_DestroyRequest on the frame's own object, which
        // returns status 3 (0x6CDDC0)
        const auto duplicate =
            runOnWorld(environment, {selectObject(kProbeObjectKey), vectorWords(1, 2, 3), {kNativeObjDuplicatePosSet}})
                .value;
        const WorldRun copyPosition =
            duplicate ? runOnWorld(environment,
                                   {{kOpLocalVar, 0}, selectObject(*duplicate), {kNativeObjPosGet, kOpVectorAssign}})
                      : WorldRun{};

        if (!duplicate || !*duplicate || copyPosition.vector != std::array<f32, 3>{1, 2, 3} ||
            runOnWorld(environment, {selectObject(*duplicate), {kNativeObjDestroyRequest}}, *duplicate).result.status !=
                LyN::Script::EvalResult::kAborted)
            throw std::runtime_error("SCR object duplication and destruction failed");

        // 0x6F7630 reads the variables of the SCR modifier ultramdf selected, then the selection
        // returns to the running one's (+0x24014): two of the Front Gates' instance on the sniper
        // object, the first running
        for (int i = 0; i < 2; ++i) {
            effectObject->modifierAdd(std::make_unique<LyN::Script::Modifier>(library, world, kFrontGatesGraphKey, 0u));
            effectObject->modifiers().back()->init();
        }

        auto* ownScript =
            dynamic_cast<LyN::Script::Modifier*>(effectObject->modifiers()[effectObject->modifiers().size() - 2].get());
        auto* otherScript = dynamic_cast<LyN::Script::Modifier*>(effectObject->modifiers().back().get());
        LyN::Script::Environment ownEnvironment(world, ownScript);
        const LyN::Script::Variables noLocals;
        LyN::Script::Evaluator globalsEvaluator(noLocals, &ownScript->program().globals, &ownScript->program(),
                                                &ownEnvironment, 0, nullptr, ownScript->globals());

        // clang-format off
        const std::vector<u32> globalsStream = {
            kOpWordLiteral, ownEnvironment.handle(otherScript),
            kOpUltraMdf,                                           // ultramdf(the other SCR)
            kOpGlobal,      kScriptGlobalOffset, kScalarBytes,
            kOpWordLiteral, kOtherGlobalValue, kOpAffect4,                      // its global[4] = 0x31
            kOpGlobal,      kScriptGlobalOffset, kScalarBytes,
            kOpWordLiteral, kOwnGlobalValue, kOpAffect4,                      // own global[4] = 0x32
            0,
        };
        // clang-format on
        const LyN::Script::EvalResult globalsResult = globalsEvaluator.run(globalsStream);
        u32 otherValue = 0, ownValue = 0;
        std::memcpy(&otherValue, otherScript->globals()->data() + kScriptGlobalOffset, kScalarBytes);
        std::memcpy(&ownValue, ownScript->globals()->data() + kScriptGlobalOffset, kScalarBytes);
        if (globalsResult.status != LyN::Script::EvalResult::kReturned || otherValue != kOtherGlobalValue ||
            ownValue != kOwnGlobalValue)
            throw std::runtime_error("SCR selected-modifier global check failed: " + globalsResult.reason);
        world.destroy(*probeObject);
        if (control(selectModifier(*modifierHandle), kNativeMdfControlApplySet, true))
            throw std::runtime_error("SCR destroyed modifier handle remained valid");
        if (callAI(*objectHandle, "Test_ActorPivotInBV") != kMethodMissing ||
            runOnWorld(environment, {wordLiteral(serial), {kNativeObjRefResolve}}).value != std::optional<u32>(0))
            throw std::runtime_error("SCR destroyed object reference remained valid");

        // 0x632A60(1), then the frame's tail (0x6014C0): the object waits out one visit of the deletion queue and is
        // deleted at the second
        const auto inWorld = [&] {
            for (const auto& object : world.all())
                if (object.get() == probeObject) return true;

            return false;
        };
        if (!inWorld()) throw std::runtime_error("SCR destroyed object was deleted at once");
        world.deletionRun();
        if (!inWorld()) throw std::runtime_error("SCR destroyed object was deleted at the first visit");
        world.deletionRun();
        if (inWorld()) throw std::runtime_error("SCR destroyed object was not deleted at the second visit");

        // Front Gates' shipped init (0x5F10C6B6) takes CloudSkyFoggy's visual
        // modifier and calls MATANIM_CreateInstanceAnim(sub 0). Exercise the
        // same asset and host handle rather than a fabricated animation.
        if (!world.load(kCloudSkyFoggyKey)) throw std::runtime_error("Front Gates SCR visual did not load");
        const auto visualHandle = runOnWorld(environment, {wordLiteral(LyN::K3D::kComponentVisual),
                                                           wordLiteral(0),
                                                           selectObject(kCloudSkyFoggyKey),
                                                           {kNativeObjMdfGet}})
                                      .value;

        if (!visualHandle || !*visualHandle) throw std::runtime_error("Front Gates SCR visual modifier missing");
        const auto animation =
            runOnWorld(environment, {selectModifier(*visualHandle), wordLiteral(0), {kNativeMatAnimCreateInstanceAnim}})
                .value;

        if (!animation || !*animation || (*animation & 1u) ||
            runOnWorld(environment, {wordLiteral(*animation),
                                     wordLiteral(0),
                                     wordLiteral(kSkyLayerColorParameter),
                                     floatWords(0.2f),
                                     floatWords(0.3f),
                                     floatWords(0.4f),
                                     floatWords(0.5f),
                                     {kNativeMatAnimSetFloat4}})
                    .result.status != LyN::Script::EvalResult::kReturned)
            throw std::runtime_error("Front Gates SCR material animation handle failed");
        world.matAnimCommands().run();
        LyN::Objects::GameObject* cloud = world.loadedObject(kCloudSkyFoggyKey);
        auto* visual = cloud ? dynamic_cast<LyN::K3D::VisualModifier*>(cloud->modifiers()[0].get()) : nullptr;
        const auto drawn = visual ? visual->item() : LyN::K3D::VisualItem{};

        if (drawn.matAnims.empty() || drawn.matAnims[0].layers.empty() || !drawn.matAnims[0].layers[0].sky ||
            drawn.matAnims[0].layers[0].sky->layers[0].color[0] != 0.2f ||
            drawn.matAnims[0].layers[0].sky->layers[0].color[3] != 0.5f)
            throw std::runtime_error("Front Gates SCR animated sky colour was not drawn");

        // Run the shipped text-library procedure through the same interpreter. Its
        // UTF-16 pointer passes through popproc to a local, then into STR_InsText_W;
        // the returned 140-byte stock crosses returnpp back to the caller.
        if (!world.load(kFontObjectKey)) throw std::runtime_error("SCR font object did not load");
        const u32 textLibraryKey = 0x08044959u;  // LD_Text_LIB.efg in _kit_fixe
        const auto textBytes = library.read(textLibraryKey);
        if (!textBytes) throw std::runtime_error("SCR text library resource missing");
        LyN::Script::Program textProgram;
        textProgram.libraries.emplace_back(textLibraryKey,
                                           LyN::Script::readProcedureList(LyN::Resource::Resource(*textBytes)));
        LyN::Script::Variables textCaller;
        textCaller.bufferSize = kStockBytes;
        LyN::Script::Variable textStock;
        textStock.size = kStockBytes;

        textCaller.entries.push_back(textStock);
        // clang-format off
        std::vector<u32> textCode = {
            kOpLocalVar,     0,
            kOpInProcStack,  kOpWideString, 2, 0x00490048, 0x00000021,  // UTF-16 "HI!"
            kOpFloatLiteral, std::bit_cast<u32>(0.4f),
            kOpFloatLiteral, std::bit_cast<u32>(0.6f),
            kOpCall,         kCallLibraryAny, kTextCreateNameWords,
        };
        // clang-format on
        const std::string textCall = "LD_Text_Create";
        for (size_t at = 0; at < kTextCreateNameWords * kCharsPerWord; at += kCharsPerWord) {
            u32 packed = 0;
            for (size_t i = 0; i < kCharsPerWord && at + i < textCall.size(); ++i)
                packed |= u32(u8(textCall[at + i])) << (i * kBitsPerByte);
            textCode.push_back(packed);
        }

        textCode.insert(textCode.end(), {kOpAffectBytes, kStockBytes, 0});
        LyN::Script::Evaluator textEvaluator(textCaller, nullptr, &textProgram, &environment);
        const LyN::Script::EvalResult textResult = textEvaluator.run(textCode);
        if (textResult.status != LyN::Script::EvalResult::kReturned)
            throw std::runtime_error("shipped LD_Text_Create stopped at word " + std::to_string(textResult.nextWord) +
                                     ": " + textResult.reason);
        u32 textIndex = ~0u;
        std::memcpy(&textIndex, textEvaluator.locals().data(), kScalarBytes);
        const auto displayedText = LyN::Strings::system().string(i32(textIndex));
        if (!displayedText || displayedText->find(u"HI!") == std::u16string_view::npos)
            throw std::runtime_error("shipped LD_Text_Create did not display its UTF-16 argument");
        const auto& fonts = LyN::Strings::system().sources();

        if (fonts.size() != kFontSourceCount ||
            std::count_if(fonts.begin(), fonts.end(), [](const auto& source) { return source.has_value(); }) !=
                kBuiltFontSourceCount ||
            !fonts[0] || fonts[0]->width != kFontTextureSize || fonts[0]->height != kFontTextureSize ||
            fonts[0]->uv[kLetterA][1] <= fonts[0]->uv[kLetterA][0])
            throw std::runtime_error("FONTS.mat did not build its four shipped FOD sources");
        const LyN::Strings::Entry* textEntry = LyN::Strings::system().entry(i32(textIndex));
        if (!textEntry) throw std::runtime_error("shipped LD_Text_Create lost its STR entry");
        const LyN::Strings::TextLayout textLayout =
            LyN::Strings::layout(*textEntry, fonts, kLayoutWidth, kLayoutHeight);
        if (textLayout.glyphs.size() != 3 || textLayout.glyphs[0].character != u'H' ||
            textLayout.glyphs[1].character != u'I' || textLayout.glyphs[2].character != u'!' ||
            textLayout.glyphs[0].textureKey != fonts[0]->textureKey || textLayout.glyphs[1].x <= textLayout.glyphs[0].x)
            throw std::runtime_error("shipped FOD glyph layout did not place HI!");
        LyN::Strings::system().erase(i32(textIndex));

        // This isolated fixture started with a Safe House object. The Front Gates
        // script's ao_thunder references are placed objects in that area's world,
        // so load their shipped object files before exercising its init track.
        // (the keys: the placed objects its ao_thunder references name; a braced list, because a named constant array
        // compiles to other code in main)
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
                if (suffix == ".eru") kind = kKindRuleList;
                if (suffix == ".mdl") kind = kKindModel;
                if (suffix == ".ins") kind = kKindInstanceGraph;
                if (suffix == ".efg") kind = kKindProcedureLibrary;
                if (suffix == ".efl") kind = kKindProcedureList;
                if (suffix == ".efc") kind = kKindScriptFunction;
                if (kind < 0) continue;
                const auto bytes = library.read(entry.key);
                if (!bytes) throw std::runtime_error("SCR resource not in an archive");
                const LyN::Resource::Resource resource(*bytes);
                try {
                    switch (kind) {
                        case kKindRuleList:
                            (void)LyN::Script::readRuleList(resource);
                            break;
                        case kKindModel:
                            (void)LyN::Script::readModel(resource);
                            break;
                        case kKindInstanceGraph: {
                            const LyN::Script::Program program = LyN::Script::Program::load(library, entry.key);
                            linkedCalls += program.linkedCalls;
                            linkedRules += program.linkedRules;
                            ++graphs;
                            if (entry.key == kHelicopterGraphKey) {  // shipped helicopter script graph
                                LyN::Script::Variables empty;
                                LyN::Script::Evaluator evaluator(empty, &program.globals, &program);
                                const std::string name = "SCR_Helico_SetInitSpeed";

                                const u32 nameWordCount = u32((name.size() + kCharsPerWord - 1) / kCharsPerWord);

                                // clang-format off
                                std::vector<u32> code = {
                                    kOpInProcStack,  kOpFloatLiteral, std::bit_cast<u32>(42.0f),
                                    kOpCall,         kCallLibraryAny,      nameWordCount,
                                };
                                // clang-format on
                                for (size_t at = 0; at < name.size(); at += kCharsPerWord) {
                                    u32 packed = 0;
                                    for (size_t byte = 0; byte < kCharsPerWord && at + byte < name.size(); ++byte)
                                        packed |= u32(u8(name[at + byte])) << (byte * kBitsPerByte);
                                    code.push_back(packed);
                                }

                                code.push_back(0);
                                const LyN::Script::EvalResult result = evaluator.run(code);
                                u32 actual = 0;
                                std::memcpy(&actual, evaluator.globals().data() + kHelicopterInitSpeedOffset,
                                            kScalarBytes);
                                if (result.status != LyN::Script::EvalResult::kReturned ||
                                    actual != std::bit_cast<u32>(42.0f))
                                    throw std::runtime_error("shipped SCR_Helico_SetInitSpeed call failed: " +
                                                             result.reason);
                            }

                            if (entry.key == kFrontGatesGraphKey) {  // Front Gates' shipped SCR graph
                                // Execute the entire shipped init function, including its first
                                // wait, visual modifier lookup, five material-animation creates,
                                // rule unpause and track stop. This is an isolated world fixture;
                                // no live world yet owns and ticks a SCR modifier.
                                bool initChecked = false;
                                for (const auto& [key, script] : program.functions) {
                                    if (key != kFrontGatesInitKey) continue;
                                    initChecked = true;
                                    LyN::Script::RuleStates traceRules(program);
                                    struct TrackProbe final : LyN::Script::TrackControl {
                                        bool stopped = false;
                                        void stopCurrentTrack() override { stopped = true; }
                                        void changeCurrentTrack(u32) override {}
                                    } trackProbe;
                                    LyN::Script::Evaluator trace(script.variables, &program.globals, &program,
                                                                 &environment, 0, &traceRules, nullptr, &trackProbe);
                                    LyN::Script::EvalResult step = trace.run(script.nodes);

                                    if (step.status != LyN::Script::EvalResult::kWaiting)
                                        throw std::runtime_error("Front Gates SCR init did not wait");
                                    step = trace.run(script.nodes, step.nextWord);
                                    if (step.status != LyN::Script::EvalResult::kReturned || !trackProbe.stopped)
                                        throw std::runtime_error("Front Gates SCR init failed at " +
                                                                 std::to_string(step.nextWord) + ": " + step.reason);

                                    // the model globals that hold the five material-animation instances
                                    for (u32 offset : {24u, 80u, 84u, 88u, 92u}) {
                                        u32 handle = 0;
                                        std::memcpy(&handle, trace.globals().data() + offset, kScalarBytes);
                                        if (!handle || (handle & 1u))
                                            throw std::runtime_error(
                                                "Front Gates SCR init material animation null at " +
                                                std::to_string(offset));
                                    }
                                }

                                if (!initChecked) throw std::runtime_error("Front Gates SCR init function missing");
                                auto boundKey = [&](std::string_view name) {
                                    for (const LyN::Script::Variable& variable : program.globals.entries) {
                                        if (variable.name != name) continue;
                                        u32 key = 0;
                                        std::memcpy(&key, program.globals.initial.data() + variable.position,
                                                    kScalarBytes);

                                        return key;
                                    }

                                    return 0u;
                                };

                                if (boundKey("c_thunder01") != kThunder01Key ||
                                    boundKey("c_lighting_curve") != kLightingCurveKey ||
                                    boundKey("c_door_rotate") != kDoorRotateKey)
                                    throw std::runtime_error("Front Gates SCR instance globals not bound");

                                // A probe of the AI method: the procedure's stock, name and object
                                struct Probe {
                                    bool seen = false;
                                } probe;
                                LyN::Script::Registry probeNatives = LyN::Script::natives();
                                probeNatives.add(kNativeCallAiNativeOperation, [&](LyN::Script::Evaluator& native) {
                                    const LyN::Script::Evaluator::Address stock = native.popAddress();
                                    const std::string_view name = native.popNarrowString();
                                    const u32 object = native.takeObject();
                                    u32 first = 0, pivot = 0;

                                    if (stock.size >= kStockBytes) {
                                        std::memcpy(&first, stock.bytes, kScalarBytes);
                                        std::memcpy(&pivot, stock.bytes + kStockPivotOffset, kScalarBytes);
                                    }

                                    probe.seen = object == kProbeObjectKey && name == "Test_ActorPivotInBV" &&
                                                 first == 0 && pivot == kPivotMarker;
                                    native.pushWord(probe.seen ? 1u : u32(-1));
                                    return LyN::Script::NativeResult{};
                                });

                                LyN::Script::Variables caller;
                                caller.bufferSize = kScalarBytes;
                                caller.entries.push_back(LyN::Script::Variable{});
                                caller.entries.back().size = kScalarBytes;
                                LyN::Script::Evaluator evaluator(caller, &program.globals, &program);
                                evaluator.setNatives(probeNatives);
                                const std::string name = "LD_Test_ActorPivotInBV";
                                const u32 nameWordCount = u32((name.size() + kCharsPerWord - 1) / kCharsPerWord);
                                // clang-format off
                                std::vector<u32> code = {
                                    kOpLocalVar,    0,
                                    kOpInProcStack, kOpObjectLiteral, kPivotMarker,
                                    kOpCall,        kCallLibraryAny,       nameWordCount,
                                };
                                // clang-format on
                                for (size_t at = 0; at < name.size(); at += kCharsPerWord) {
                                    u32 packed = 0;
                                    for (size_t byte = 0; byte < kCharsPerWord && at + byte < name.size(); ++byte)
                                        packed |= u32(u8(name[at + byte])) << (byte * kBitsPerByte);
                                    code.push_back(packed);
                                }

                                code.insert(code.end(), {kOpAffect4, 0});
                                const LyN::Script::EvalResult result = evaluator.run(code);
                                u32 actual = 0;
                                std::memcpy(&actual, evaluator.locals().data(), kScalarBytes);
                                if (result.status != LyN::Script::EvalResult::kReturned || actual != 1 || !probe.seen)
                                    throw std::runtime_error("shipped LD_Test_ActorPivotInBV call failed: " +
                                                             result.reason);
                                LyN::Script::RuleStates rules(program);

                                // The zone test's method answering "inside" for the shipped zone
                                LyN::Script::Registry zone = LyN::Script::natives();
                                zone.add(kNativeCallAiNativeOperation, [](LyN::Script::Evaluator& native) {
                                    const LyN::Script::Evaluator::Address stock = native.popAddress();
                                    const std::string_view name = native.popNarrowString();
                                    const u32 object = native.takeObject();

                                    native.pushWord(object == kFrontGatesZoneObjectKey &&
                                                            name == "Test_ActorPivotInBV" && stock.size >= kStockBytes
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
                                LyN::Script::Evaluator startEvaluator(start->variables, &program.globals, &program,
                                                                      nullptr, 0, &rules);
                                startEvaluator.setNatives(zone);
                                const LyN::Script::EvalResult startResult = startEvaluator.run(start->execution);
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
                        case kKindProcedureLibrary:
                        case kKindProcedureList:
                            (void)LyN::Script::readProcedureList(resource);
                            break;
                        case kKindScriptFunction:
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

        // the shipped counts: ERU 36, MDL 23, INS 23, EFG 15, EFL 3, EFC 6 (inline: a named array makes other code)
        return counts == std::array<unsigned, 6>{36, 23, 23, 15, 3, 6} && graphs == kExpectedGraphs &&
                       linkedCalls == kExpectedLinkedCalls && linkedRules == kExpectedLinkedRules
                   ? 0
                   : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "zd_scr: %s\n", e.what());
        return 1;
    }
}
