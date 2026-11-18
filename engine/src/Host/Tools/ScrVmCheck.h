#pragma once

#include "Gear/Types.h"

namespace Host::Tools {

// zd_scr --vm-check: the script evaluator's opcodes against numbers worked out from the exe's code (0 when all hold; needs
// no data).
int vmCheck();

// The words of the SCR bytecode that the check streams of zd_scr (--vm-check in ScrVmCheck.cpp, --check in Scr.cpp) are
// made of. The evaluator (LyN/Script/Evaluator.cpp) names the same words in its own file; the exe handler's address
// follows each one. A word's upper half is the opcode, its lower half is zero; the words after it are its arguments.

// Literals: the opcode, then its value (a string literal: the count of words, then the packed characters).
inline constexpr u32 kOpWordLiteral = 0x00140000;    // 0x746EA0 a four-byte scalar (an integer, a handle, a flag)
inline constexpr u32 kOpFloatLiteral = 0x00150000;   // 0x746EA0 a four-byte scalar read as a float
inline constexpr u32 kOpNarrowString = 0x00170000;   // 0x700120 a narrow string literal (a pointer on the stack)
inline constexpr u32 kOpObjectLiteral = 0x00190000;  // 0x746EA0 a scalar read as an object handle
inline constexpr u32 kOpWideString = 0x005F0000;     // 0x700120 a UTF-16LE string literal (0x6EDD90)

// The evaluator's own opcodes.
inline constexpr u32 kOpReturn = 0x08160000;       // 0x6FB360 end of a stream, status "returned"
inline constexpr u32 kOpMetaWait = 0x08190000;     // 0x6FA660 save the resume word and yield this frame
inline constexpr u32 kOpWait = 0x081C0000;         // 0x6FCE50 SCR_eval_KEYWORD_wait (the duration is on the stack)
inline constexpr u32 kOpCfloat = 0x081D0000;       // 0x6F4890 signed integer to float
inline constexpr u32 kOpCint = 0x081E0000;         // 0x6F48E0 float to integer (_ftol2's low 32 bits)
inline constexpr u32 kOpCvector = 0x08200000;      // 0x6F4C10 three scalars to one vector
inline constexpr u32 kOpPopProc = 0x08210000;      // 0x6FB2A0 copy one argument into the procedure's locals
inline constexpr u32 kOpCall = 0x08220000;         // 0x6F4680 call a linked procedure by name
inline constexpr u32 kOpInProcStack = 0x08230000;  // 0x6F8740 inprocstack: start of a call's arguments

// The words after kOpCall: the library (kCallLibraryAny), the count of name words, the packed name.
inline constexpr u32 kCallLibraryAny = 0xFFFFFFFF;  // [I] -1: any library; the evaluator reads only the count

// More of the evaluator's own opcodes.
inline constexpr u32 kOpOutProcStack = 0x08240000;          // 0x6FABD0 outprocstack
inline constexpr u32 kOpFieldOffset = 0x08280000;           // 0x6F61D0 a structure's field by byte offset
inline constexpr u32 kOpPopPProc = 0x082C0000;              // 0x6FB1F0 poppproc: bind the caller's address
inline constexpr u32 kOpJumpIfFalse = 0x08340000;           // 0x6F9890 jumpfalsesp
inline constexpr u32 kOpJump = 0x08350000;                  // 0x6F9750
inline constexpr u32 kOpSwitch = 0x07D30000;                // 0x6FB8E0 case table; pair zero is the default
inline constexpr u32 kOpUltraObj = 0x080C0000;              // 0x6FBD40 ultraobj: select the next native's object
inline constexpr u32 kOpUltraMdf = 0x080D0000;              // 0x6FBA80 ultramdf: select the next native's modifier
inline constexpr u32 kOpAffect4 = 0x09F60000;               // 0x6F4340 four-byte assignment
inline constexpr u32 kOpAffectBytes = 0x09F70000;           // 0x6F43B0 size-delimited copy (the count follows)
inline constexpr u32 kOpFloatAdd = 0x0A8D0000;              // 0x6F73B0 floatplus
inline constexpr u32 kOpVectorTimesScalar = 0x0AF40000;     // 0x6FC8F0 vecmul1
inline constexpr u32 kOpVectorAssign = 0x0AF80000;          // 0x6FC300 vecaffect
inline constexpr u32 kOpVectorAddAssign = 0x0AF90000;       // 0x6FCDE0 vecplusaffect
inline constexpr u32 kOpVectorMultiplyAssign = 0x0AFB0000;  // 0x6FCB90 vecmulaffect
inline constexpr u32 kOpLocalVar = 0x0BBA0000;              // 0x6F9BB0 localvar: the address of a local variable
inline constexpr u32 kOpGlobal = 0x0C1E0000;                // 0x6F7630 a model global by byte offset
inline constexpr u32 kOpGlobalArrayItem = 0x0C1F0000;       // 0x6F7970 an item of a model-global array
inline constexpr u32 kOpReturnPP = 0x0C300000;              // 0x6FB380 returnpp: copy a result and return

// The natives that the check streams call (the engine's registry, LyN/Script/Registry.cpp and the modules' natives).
// The script's own: the AI method, the stock, the main actor, the frame time, object references.
inline constexpr u32 kNativeCallAiNativeOperation = 0x1C050000;  // SCR_CallAINativeOperation (0x6688B0)
inline constexpr u32 kNativeResetStock = 0x1BE80000;             // SCR_ResetStock: zeroes a 140-byte stock
inline constexpr u32 kNativeMainActorSet = 0x1BC50000;           // SCR_MainActorSet (0x66DB30)
inline constexpr u32 kNativeMainActorGet = 0x1BC70000;           // SCR_MainActorGet (0x66DA00)
inline constexpr u32 kNativeTimeGetDt = 0x1BEF0000;              // TIME_GetDT (0x6773F0)
inline constexpr u32 kNativeObjRefResolve = 0x222E0000;          // SCR_ObjRefResolve: serial to word

// The objects' and modifiers' (ultraobj / ultramdf select what they act on).
inline constexpr u32 kNativeObjMdfGet = 0x3AADFFFF;            // OBJ_MDFGet(type, index) (0x754610 -> 0x754850)
inline constexpr u32 kNativeMdfControlApplySet = 0x3A9AFFFF;   // MDF_ControlApplySet (0x7527D0)
inline constexpr u32 kNativeMdfControlRenderSet = 0x3A9BFFFF;  // MDF_ControlRenderSet (0x752AE0)
inline constexpr u32 kNativeMdfSetf = 0x3A9EFFFF;              // MDF_Setf(param, index, value) (0x753F70)
inline constexpr u32 kNativeMdfSetv = 0x3AA0FFFF;              // MDF_Setv(param, index, vector) (0x754470)
inline constexpr u32 kNativeObjDuplicatePosSet = 0x1C23FFFF;   // OBJ_DuplicatePosSet (0x6CE260)
inline constexpr u32 kNativeObjPosGet = 0x189CFFFF;            // OBJ_PosGet (0x6D04B0)
inline constexpr u32 kNativeObjDestroyRequest = 0x19D2FFFF;    // OBJ_DestroyRequest (0x6CDDC0)
inline constexpr u32 kNativeObjResurrect = 0x1BEFFFFF;         // OBJ_Resurrect (0x6D0EF0)
inline constexpr u32 kNativeObjRotateLocalY = 0x1BC3FFFF;      // OBJ_RotateLocalY(angle) (0x6D1860)
inline constexpr u32 kNativeCamViewFocalSet = 0x1C850000;      // CAM_ViewFocalSet(view, focal) (0x64A190)

// The components': the visual's material animation (interface 3), the particle component (interface 10).
inline constexpr u32 kNativeMatAnimCreateInstanceAnim = 0x00AB0003;  // MATANIM_CreateInstanceAnim (0x7D50C0)
inline constexpr u32 kNativeMatAnimSetFloat4 = 0x00B00003;           // MATANIM_SetFloat4 (0x7D6A10)
inline constexpr u32 kNativeParSubFxSeti = 0x0064000A;               // PAR_SubFX_Seti(subFx, param, index, value)
inline constexpr u32 kNativeParResetOldMatrix = 0x0010000A;          // PAR_ResetOldMatrix (0x7EDD30)

// The size of the "stock" structure that the AI natives take (SCR_CallAINativeOperation's raw argument block).
inline constexpr u32 kStockBytes = 140;

}  // namespace Host::Tools
