#include "CRuntime/Qsort.h"

namespace LyN::CRuntime {

namespace {

constexpr size_t kCutoff = 8;  // partitions of up to this many elements use the selection sort

void swapBytes(char* a, char* b, size_t width) {
    if (a == b) return;
    while (width--) {
        const char t = *a;
        *a++ = *b;
        *b++ = t;
    }
}

// The short sort: the largest element of [lo, hi] moved to hi, hi stepped down; ties keep the first
// largest (an element replaces the running maximum only when it compares greater)
void shortSort(char* lo, char* hi, size_t width, int (*compare)(const void*, const void*)) {
    while (hi > lo) {
        char* max = lo;
        for (char* p = lo + width; p <= hi; p += width)
            if (compare(p, max) > 0) max = p;
        swapBytes(max, hi, width);
        hi -= width;
    }
}

}  // namespace

void qsort(void* base, size_t num, size_t width, int (*compare)(const void*, const void*)) {
    if (num < 2) return;

    // The pending partitions (8 * sizeof(void*) - 2 deep in the CRT; a 32-bit size never needs more)
    char* loStack[62];
    char* hiStack[62];
    int depth = 0;
    char* lo = static_cast<char*>(base);
    char* hi = lo + width * (num - 1);

    for (;;) {
        const size_t size = size_t(hi - lo) / width + 1;
        if (size <= kCutoff) {
            shortSort(lo, hi, width, compare);
        } else {
            // The median of the first, middle and last elements, left at the middle
            char* mid = lo + (size / 2) * width;
            if (compare(lo, mid) > 0) swapBytes(lo, mid, width);
            if (compare(lo, hi) > 0) swapBytes(lo, hi, width);
            if (compare(mid, hi) > 0) swapBytes(mid, hi, width);
            char* loGuy = lo;
            char* hiGuy = hi;

            // Partition round the element at mid (which moves when it's swapped)
            for (;;) {
                if (mid > loGuy) {
                    do {
                        loGuy += width;
                    } while (loGuy < mid && compare(loGuy, mid) <= 0);
                }

                if (mid <= loGuy) {
                    do {
                        loGuy += width;
                    } while (loGuy <= hi && compare(loGuy, mid) <= 0);
                }

                do {
                    hiGuy -= width;
                } while (hiGuy > mid && compare(hiGuy, mid) > 0);
                if (hiGuy < loGuy) break;
                swapBytes(loGuy, hiGuy, width);
                if (mid == hiGuy) mid = loGuy;
            }

            // The elements equal to the pivot next to it are left out of both halves
            hiGuy += width;
            if (mid < hiGuy) {
                do {
                    hiGuy -= width;
                } while (hiGuy > mid && compare(hiGuy, mid) == 0);
            }

            if (mid >= hiGuy) {
                do {
                    hiGuy -= width;
                } while (hiGuy > lo && compare(hiGuy, mid) == 0);
            }

            // The smaller half next, the larger one pushed
            if (hiGuy - lo >= hi - loGuy) {
                if (lo < hiGuy) {
                    loStack[depth] = lo;
                    hiStack[depth] = hiGuy;
                    ++depth;
                }

                if (loGuy < hi) {
                    lo = loGuy;
                    continue;
                }
            } else {
                if (loGuy < hi) {
                    loStack[depth] = loGuy;
                    hiStack[depth] = hi;
                    ++depth;
                }

                if (lo < hiGuy) {
                    hi = hiGuy;
                    continue;
                }
            }
        }

        if (--depth < 0) return;
        lo = loStack[depth];
        hi = hiStack[depth];
    }
}

}  // namespace LyN::CRuntime
