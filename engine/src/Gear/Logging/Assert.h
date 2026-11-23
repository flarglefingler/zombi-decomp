#pragma once

#include <string>

// Assert: Gear's assert, the failure path of an invariant the code states (one concept of Gear/Logging).
//
// ZOMBI.exe has one dispatcher, 0x555240(expression, message, file, line) (621 call sites, every one in Gear; no LyN
// module and no gamecode has one): it calls the handler in DAT_00D9A63C, or the default 0x56D780 when there is none.
// 0x5552A0 sets the handler. The handler Gear's start-up installs (0x580AB0 from 0x56AFA9) is 0x580DB0: it writes
//     "\n\n%s(%u) : ASSERT FAILURE: %s(%s)\n"      (file, line, expression, message)
// to the sink list (Sink.h, level 0x10) and executes an `int3`. The default 0x56D780 formats the same text into 512 bytes,
// prints it, sends it to OutputDebugString and calls DebugBreak. A failed assert in the retail game is a crash.
// [V] 2026-11-23, wave 8a.
//
// Ours (docs/deviations.md, Fatal errors): after the text, a windowed run shows a box (FatalBox.h) and traps, as the
// `int3` does (a crash report); an offline run (the headless mode, the tools, a screenshot) calls abort(), whose exit
// status the checks read. GEAR_ASSERT is the one macro of the code base besides the compiler's (docs/conventions.md,
// section 4): the expression's text, the file and the line come from the preprocessor, as in the exe's own macro.
namespace Gear {

// The handler's signature (0x555240's, without `this`): returns what the dispatcher returns (the exe's handlers return 0
// or 2 and nothing reads it)
using AssertHandler = int (*)(const char* expression, const char* message, const char* file, unsigned line);

// "\n\n%s(%u) : ASSERT FAILURE: %s(%s)\n" with the file, the line, the expression and the message: 0x56D780 and 0x580DB0
constexpr const char* kAssertFormat = "\n\n%s(%u) : ASSERT FAILURE: %s(%s)\n";

// The dispatcher (0x555240): the installed handler, or the default one when there is none
int assertFailed(const char* expression, const char* message, const char* file, unsigned line);

// Installs `handler` (0x5552A0) and returns the one it replaced (the default handler for none). With `onlyIfDefault`
// it replaces only a missing or the default handler (Gear's start-up installs its own that way, 0x580AB0) and returns the
// current one otherwise. The start is what Gear's start-up leaves: assertHandlerSinks installed.
AssertHandler setAssertHandler(AssertHandler handler, bool onlyIfDefault);

// 0x580DB0: the text to the sink list at level 0x10, then the end (assertEnd). The handler a run starts with.
int assertHandlerSinks(const char* expression, const char* message, const char* file, unsigned line);

// 0x56D780, what the dispatcher calls with no handler set: the text (cut at 512 bytes) to stderr, then the end
int assertHandlerDefault(const char* expression, const char* message, const char* file, unsigned line);

// The text of one failure as the exe formats it (kAssertFormat)
std::string assertText(const char* expression, const char* message, const char* file, unsigned line);

// What follows the text of a failed assert: a windowed run's box and then a trap (`int3`); any other run's abort()
[[noreturn]] void assertEnd(const char* expression, const char* message, const char* file, unsigned line);

}  // namespace Gear

// Asserts `condition` (an invariant: it holds in a correct run, and what it protects is undefined when it does not).
// A failure goes to Gear::assertFailed with the condition's text, `message`, the file and the line. Not for data that
// can be wrong (a loader throws Gear::LoadError for that, and its callers catch it).
#define GEAR_ASSERT(condition, message)                                                                                \
    ((condition) ? static_cast<void>(0)                                                                                \
                 : static_cast<void>(::Gear::assertFailed(#condition, (message), __FILE__, __LINE__)))
