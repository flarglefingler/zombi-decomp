// The script heap's mark and sweep (Gc.h; docs/formats/fire.md 8.5). `drain` follows the cells the
// roots marked, `sweep` deletes every cell left unmarked and clears the mark of the others.
// [I] FIRe's own collector isn't traced (see Gc.h).

#include "FIRe/ActionScript/Gc.h"

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Value.h"

namespace LyN::FIRe::ActionScript {

void Tracer::mark(const Value& value) {
    if (Object* object = value.object()) mark(object);
}

Heap::~Heap() {
    for (GcCell* cell : cells_) delete cell;
}

void Heap::drain(Tracer& tracer) {
    while (!tracer.work_.empty()) {
        GcCell* cell = tracer.work_.back();
        tracer.work_.pop_back();

        cell->trace(tracer);
    }
}

size_t Heap::sweep() {
    size_t freed = 0;
    std::vector<GcCell*> live;
    live.reserve(cells_.size());

    for (GcCell* cell : cells_) {
        if (cell->marked_) {
            cell->marked_ = false;
            live.push_back(cell);
        } else {
            delete cell;
            freed++;
        }
    }

    cells_ = std::move(live);
    return freed;
}

}  // namespace LyN::FIRe::ActionScript
