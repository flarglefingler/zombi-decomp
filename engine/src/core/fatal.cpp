#include "core/fatal.h"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <unistd.h>

namespace core {

void installFatalHandler() {
    std::set_terminate([] {
        try {
            if (std::exception_ptr e = std::current_exception()) std::rethrow_exception(e);
            std::fprintf(stderr, "fatal: terminate called\n");
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "fatal: %s\n", ex.what());
        } catch (...) {
            std::fprintf(stderr, "fatal: unknown exception\n");
        }
        std::fflush(stderr);
        _exit(3);
    });
}

}  // namespace core
