#pragma once

#include <memory>
#include <utility>
#include <vector>

#include "Gear/Types.h"

// The script heap (docs/formats/fire.md 8.5): objects, functions and scopes reference each other in
// cycles (a prototype and its constructor, a closure and the scope that holds it), so they're
// collected by marking from the roots and sweeping the rest. The player collects between frames
// only, when no script runs, so the roots are the runtime's globals, the display list's objects and
// the queued actions.
// [I] FIRe's own collector isn't traced; collection is unobservable to the scripts (AVM1 has no
// finalisers or weak references).
//
// GcCell: anything that lives on the heap (Object, Function, Scope ...), with the mark bit and the
//   `trace` that marks what it references. Tracer: the mark pass's work list. Heap: owns every
//   cell, `make` allocates one, `collect` marks from the roots and frees the rest.
namespace LyN::FIRe::ActionScript {

class Value;
class Tracer;

class GcCell {
public:
    virtual ~GcCell() = default;

    // Marks what this cell references
    virtual void trace(Tracer& tracer) = 0;

private:
    friend class Heap;
    friend class Tracer;
    bool marked_ = false;
};

class Tracer {
public:
    void mark(GcCell* cell) {
        if (cell && !cell->marked_) {
            cell->marked_ = true;
            work_.push_back(cell);
        }
    }

    void mark(const Value& value);

private:
    friend class Heap;
    std::vector<GcCell*> work_;
};

class Heap {
public:
    Heap() = default;
    ~Heap();
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    template <typename T, typename... Args>
    T* make(Args&&... args) {
        T* cell = new T(std::forward<Args>(args)...);
        cells_.push_back(cell);
        return cell;
    }

    // Marks from `roots` (which marks its roots on the tracer), then frees the rest
    template <typename Roots>
    size_t collect(Roots&& roots) {
        Tracer tracer;
        roots(tracer);
        drain(tracer);
        return sweep();
    }

    size_t size() const { return cells_.size(); }

private:
    void drain(Tracer& tracer);
    size_t sweep();

    std::vector<GcCell*> cells_;
};

}  // namespace LyN::FIRe::ActionScript
