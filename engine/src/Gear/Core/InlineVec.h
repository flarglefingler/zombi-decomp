#pragma once

// A short list that lives on the stack and moves to the heap only past `N` entries, for the
// per-frame lists whose length is small and bounded in practice (the callbacks a modifier runs,
// the sectors a query finds): the same entries in the same order as a std::vector would hold, with
// no allocation in the common case. Only for trivially copyable entries.

#include <cstddef>
#include <cstring>
#include <type_traits>
#include <vector>

namespace Gear {

template <class T, size_t N>
class InlineVec {
    static_assert(std::is_trivially_copyable_v<T>, "InlineVec holds trivially copyable entries");

public:
    using iterator = T*;
    using const_iterator = const T*;

    size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    T* data() { return heap_.empty() ? inline_ : heap_.data(); }
    const T* data() const { return heap_.empty() ? inline_ : heap_.data(); }
    T* begin() { return data(); }
    T* end() { return data() + size_; }
    const T* begin() const { return data(); }
    const T* end() const { return data() + size_; }
    T& operator[](size_t i) { return data()[i]; }
    const T& operator[](size_t i) const { return data()[i]; }

    void clear() {
        size_ = 0;
        heap_.clear();
    }

    void push_back(const T& value) {
        if (heap_.empty()) {
            if (size_ < N) {
                inline_[size_++] = value;
                return;
            }

            heap_.reserve(2 * N);
            heap_.assign(inline_, inline_ + size_);
        }

        heap_.push_back(value);
        size_++;
    }

    // Keeps the first `n` entries (n <= size()).
    void resize(size_t n) {
        if (!heap_.empty()) heap_.resize(n);
        size_ = n;
    }

    // Removes the entry at `it` and keeps the order of the others.
    void erase(const T* it) {
        T* first = const_cast<T*>(it);
        std::memmove(first, first + 1, size_t(end() - first - 1) * sizeof(T));
        if (!heap_.empty()) heap_.pop_back();
        size_--;
    }

private:
    T inline_[N]{};
    std::vector<T> heap_;  // used (non-empty) once the list outgrew `inline_`
    size_t size_ = 0;
};

}  // namespace Gear
