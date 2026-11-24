#include "Gear/Logging/Assert.h"

#include <cstdio>
#include <cstdlib>

#include "Gear/Logging/FatalBox.h"
#include "Gear/Logging/LogSink.h"
#include "Gear/Logging/Sink.h"
#include "Gear/Types.h"

// Assert.h's dispatcher, its two handlers and the end of a failed assert.

namespace Gear {
namespace {

// The buffer 0x56D780 formats into
constexpr size_t kDefaultHandlerTextCapacity = 512;

// What Gear's start-up leaves installed (0x580AB0 sets 0x580DB0 from 0x56AFA9)
AssertHandler currentHandler = &assertHandlerSinks;

}  // namespace

std::string assertText(const char* expression, const char* message, const char* file, unsigned line) {
    return Gear::format(kAssertFormat, file, line, expression, message);
}

void assertEnd(const char* expression, const char* message, const char* file, unsigned line) {
    // A windowed run: a box with the failure, then the trap that `int3` is (the crash report)
    if (fatalBoxInstalled()) {
        const std::string text = Gear::format("%s(%u) : ASSERT FAILURE: %s(%s)", file, line, expression, message);
        fatalBox(kFatalBoxTitle, text.c_str());
        __builtin_trap();
    }

    std::abort();
}

int assertHandlerSinks(const char* expression, const char* message, const char* file, unsigned line) {
    startLogSinks();  // ours: the file of ZD_LOG_FILE is a sink of this list too, and may not be open yet
    sinkWrite(kSinkLevelAssert, kAssertFormat, file, line, expression, message);  // 0x580490
    assertEnd(expression, message, file, line);
}

int assertHandlerDefault(const char* expression, const char* message, const char* file, unsigned line) {
    char text[kDefaultHandlerTextCapacity];
    std::snprintf(text, sizeof(text), kAssertFormat, file, line, expression, message);
    std::fputs(text, stderr);
    std::fflush(stderr);
    assertEnd(expression, message, file, line);
}

AssertHandler setAssertHandler(AssertHandler handler, bool onlyIfDefault) {
    const bool isDefault = currentHandler == nullptr || currentHandler == &assertHandlerDefault;
    if (onlyIfDefault && !isDefault) return currentHandler;

    AssertHandler previous = currentHandler ? currentHandler : &assertHandlerDefault;
    currentHandler = handler;
    return previous;
}

int assertFailed(const char* expression, const char* message, const char* file, unsigned line) {
    AssertHandler handler = currentHandler ? currentHandler : &assertHandlerDefault;  // 0x555240
    return handler(expression, message, file, line);
}

}  // namespace Gear
