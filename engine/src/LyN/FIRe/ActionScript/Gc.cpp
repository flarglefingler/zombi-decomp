#include "FIRe/ActionScript/Gc.h"

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Value.h"

namespace LyN::FIRe::ActionScript {

void Tracer::mark(const Value& v) {
    if (Object* o = v.object()) mark(o);
}

Heap::~Heap() {
    for (GcCell* c : cells_) delete c;
}

void Heap::drain(Tracer& t) {
    while (!t.work_.empty()) {
        GcCell* c = t.work_.back();
        t.work_.pop_back();
        c->trace(t);
    }
}

size_t Heap::sweep() {
    size_t freed = 0;
    std::vector<GcCell*> live;
    live.reserve(cells_.size());
    for (GcCell* c : cells_) {
        if (c->marked_) {
            c->marked_ = false;
            live.push_back(c);
        } else {
            delete c;
            freed++;
        }
    }

    cells_ = std::move(live);
    return freed;
}

}  // namespace LyN::FIRe::ActionScript
