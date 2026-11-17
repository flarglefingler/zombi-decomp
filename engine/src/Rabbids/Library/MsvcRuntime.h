#pragma once

#include <bit>
#include <utility>

#include "Gear/Types.h"
#include "Gear/Math/Random.h"
#include "Rabbids/Library/Library.h"

// What the gamecode takes from the C and C++ runtimes of its compiler (Visual C++ 2010), so that the
// numbers and the orders it produces come out the same: the local clock's second (localSecond), the
// DLL's own random generator with its table of floats (g_zd_Random, RandomTable, randomRange), the C
// runtime's rand() and the algorithms built on it (CrtRand, randBelow, randomShuffle) and MSVC's std::sort
// (msvcSort). The resources manager's lists use the last two (docs/gameplay/loot.md 8); the clock
// reseeds the generator (the characters manager's reset). docs/deviations.md T335 for the CRT's rand.
// Was: LocalTime.h, Random.h, MsvcAlgorithm.h

namespace Rabbids {

// The local time as the DLL reads it from the C runtime (0x103019D0: _time64, _localtime64), which
// the characters manager's reset reseeds the gamecode's random generator with (its tm_sec). The tools
// can fix the second (RabbidsTools::localSecondSet, Abi/Inspection.h) so a run is reproducible;
// otherwise it's the clock's (docs/deviations.md, tools only).
// tm_sec of the local time now, or the second the tools set
i32 localSecond();

// The tools' second (-1: the clock's)
void localSecondSet(i32 second);

// The gamecode's random numbers: the DLL links the base code's generator in, with its own state
// (DAT_1035C010, 0x2A in .data; stepped inline at 185 sites: the actions' variation pick
// 0x10272CB0, the generic-action map 0x100D14C0, the category's random child 0x100865C0, the
// characters manager's family pick 0x102BCAB0, 0x10046D90's ranges...), and a table of 2,048 floats
// of it (DAT_10397CA0, read at a shared cursor DAT_10399CA0: the steering's init 0x102827D0, the
// weighted picks 0x102C78B0 / 0x102C6850, the shape pick 0x1027B110...). Nothing reseeds them.
extern Gear::Rand17 g_zd_Random;  // DAT_1035C010

// DAT_10397CA0 and its cursor DAT_10399CA0 (in .bss: 0 at start)
struct RandomTable {
    static constexpr u32 kEntryCount = 2048;        // the table's floats (2,048 steps of the generator)
    static constexpr u32 kIndexMask = 0x7FF;        // the cursor wraps at the entry count (DAT_10399CA0++ & 0x7FF)
    static constexpr u32 kScaleBits = 0x37000040u;  // 1 / 131071 as float bits (the fill's mulss constant)

    f32 values[kEntryCount] = {};
    u32 cursor = 0;

    // 0x102FDE30: 2,048 steps of the generator, each (s >> 8 ^ s) as a float times 1 / 131071
    // (the constant 0x37000040, mulss). rabbids_Library_start calls it, then 0x102FDE80, which
    // calls it again at its end: the table holds the second fill, the generator 4,096 steps on.
    void fill(Gear::Rand17& generator) {
        const f32 scale = std::bit_cast<f32>(kScaleBits);

        for (f32& value : values) value = f32(i32(generator.step())) * scale;
    }

    // An entry, the cursor moved on (DAT_10397CA0[DAT_10399CA0++ & 0x7FF])
    f32 next() { return values[cursor++ & kIndexMask]; }
};

extern RandomTable g_zd_RandomTable;

// 0x10046D90(a, b): a + the generator's next value modulo |b − a|
inline i32 randomRange(i32 a, i32 b) {
    const i32 span = b - a;

    return i32(g_zd_Random.step()) % (span < 0 ? -span : span) + a;
}

// The C runtime's rand() and the two standard algorithms the DLL's resources manager runs on its
// lists, as the DLL's compiler (Visual C++ 2010) builds them, so an equal key or a draw comes out
// in the same order. docs/gameplay/loot.md 8.
// rand(), the C runtime's (imported from MSVCR110.DLL like the exe's, its state the calling thread's):
// holdrand × 214013 + 2531011, bits 16..30, from the engine's one game-thread state, so the exe's
// draws before the DLL's (the post chain's table, 0x520DF0: 0x24C2 words at the start) count
// (Gear/Math/CrtRand.h, Abi/Msvcr110.h, docs/deviations.md T335)
struct CrtRand {
    i32 next() { return g_msvcr110_Interface->rand(); }
};

extern CrtRand g_zd_CrtRand;

// 0x102C2FE0: a number below `n` from rand()'s 15 bits (the random_shuffle's generator: 15 bits a
// draw, RAND_MAX 0x7FFF; chunks gathered while their span is below n − 1, the draw done again
// while it falls in the span's last incomplete bucket)
inline u32 randBelow(u32 n) {
    constexpr u32 kRandBits = 15;       // the bits one rand() draw gives
    constexpr u32 kRandMax = 0x7FFFu;   // RAND_MAX of the C runtime (the draws above it are not taken)

    for (;;) {
        u32 value = 0;
        u32 span = 0;

        if (n != 1) {
            do {
                u32 chunk;
                do {
                    chunk = u32(g_zd_CrtRand.next());
                } while (kRandMax < chunk);

                value = (value << kRandBits) | chunk;
                span = (span << kRandBits) | kRandMax;
            } while (span < n - 1);
        }

        if (!(span / n <= value / n && span % n != n - 1)) return value % n;
    }
}

// 0x102C2180 (std::random_shuffle): each element from the second on swapped with one at a draw
// below its index + 1
template <class It>
void randomShuffle(It first, It last) {
    if (first == last) return;

    u32 count = 2;  // the index of the element being placed, plus one
    for (It it = first + 1; it != last; ++it, ++count) {
        const u32 partner = randBelow(count);
        std::swap(*it, *(first + partner));
    }
}

namespace msvc_sort {

constexpr std::ptrdiff_t kInsertionSortMax = 32;  // a range this long or shorter is sorted by insertion
constexpr std::ptrdiff_t kMedianOfNineMin = 40;   // a range longer than this takes the median of nine as pivot

template <class It, class Less>
void med3(It low, It middle, It high, Less less) {
    if (less(*middle, *low)) std::swap(*middle, *low);

    if (less(*high, *middle)) {
        std::swap(*high, *middle);
        if (less(*middle, *low)) std::swap(*middle, *low);
    }
}

template <class It, class Less>
void median(It first, It mid, It last, Less less) {
    if (kMedianOfNineMin < last - first) {
        const auto step = (last - first + 1) / 8;
        med3(first, first + step, first + 2 * step, less);
        med3(mid - step, mid, mid + step, less);
        med3(last - 2 * step, last - step, last, less);
        med3(first + step, mid, last - step, less);
    } else {
        med3(first, mid, last, less);
    }
}

template <class It, class Less>
std::pair<It, It> unguardedPartition(It first, It last, Less less) {
    It mid = first + (last - first) / 2;
    median(first, mid, last - 1, less);

    It pfirst = mid;
    It plast = pfirst + 1;
    while (first < pfirst && !less(*(pfirst - 1), *pfirst) && !less(*pfirst, *(pfirst - 1))) --pfirst;
    while (plast < last && !less(*plast, *pfirst) && !less(*pfirst, *plast)) ++plast;

    It gfirst = plast;
    It glast = pfirst;
    for (;;) {
        for (; gfirst < last; ++gfirst) {
            if (less(*pfirst, *gfirst)) continue;
            if (less(*gfirst, *pfirst)) break;
            std::swap(*plast++, *gfirst);
        }

        for (; first < glast; --glast) {
            if (less(*(glast - 1), *pfirst)) continue;
            if (less(*pfirst, *(glast - 1))) break;
            std::swap(*--pfirst, *(glast - 1));
        }

        if (glast == first && gfirst == last) return {pfirst, plast};

        if (glast == first) {
            if (plast != gfirst) std::swap(*pfirst, *plast);
            ++plast;
            std::swap(*pfirst++, *gfirst++);
        } else if (gfirst == last) {
            if (--glast != --pfirst) std::swap(*glast, *pfirst);
            std::swap(*pfirst, *--plast);
        } else {
            std::swap(*gfirst++, *--glast);
        }
    }
}

template <class It, class Less>
void insertion(It first, It last, Less less) {
    if (first == last) return;

    for (It next = first + 1; next != last; ++next) {
        auto val = *next;

        if (less(val, *first)) {
            for (It hole = next; hole != first; --hole) *hole = *(hole - 1);
            *first = val;
        } else {
            It hole = next;
            for (It before = hole - 1; less(val, *before); --before) {
                *hole = *before;
                hole = before;
            }

            *hole = val;
        }
    }
}

template <class It, class Less>
void pushHeap(It first, std::ptrdiff_t hole, std::ptrdiff_t top, typename std::iterator_traits<It>::value_type val,
              Less less) {
    for (std::ptrdiff_t idx = (hole - 1) / 2; top < hole && less(*(first + idx), val); idx = (hole - 1) / 2) {
        *(first + hole) = *(first + idx);
        hole = idx;
    }

    *(first + hole) = val;
}

template <class It, class Less>
void adjustHeap(It first, std::ptrdiff_t hole, std::ptrdiff_t bottom, typename std::iterator_traits<It>::value_type val,
                Less less) {
    const std::ptrdiff_t top = hole;
    std::ptrdiff_t idx = 2 * hole + 2;
    for (; idx < bottom; idx = 2 * idx + 2) {
        if (less(*(first + idx), *(first + (idx - 1)))) --idx;
        *(first + hole) = *(first + idx);
        hole = idx;
    }

    if (idx == bottom) {
        *(first + hole) = *(first + (bottom - 1));
        hole = bottom - 1;
    }

    pushHeap(first, hole, top, val, less);
}

template <class It, class Less>
void heapSort(It first, It last, Less less) {
    const std::ptrdiff_t count = last - first;

    if (1 < count) {
        for (std::ptrdiff_t hole = count / 2; 0 < hole;) {
            --hole;
            adjustHeap(first, hole, count, *(first + hole), less);
        }
    }

    for (; 1 < last - first; --last) {
        auto val = *(last - 1);
        *(last - 1) = *first;
        adjustHeap(first, std::ptrdiff_t(0), (last - 1) - first, val, less);
    }
}

template <class It, class Less>
void sort(It first, It last, std::ptrdiff_t ideal, Less less) {
    std::ptrdiff_t count;
    for (; kInsertionSortMax < (count = last - first) && 0 < ideal;) {
        const std::pair<It, It> mid = unguardedPartition(first, last, less);
        ideal /= 2;
        ideal += ideal / 2;

        if (mid.first - first < last - mid.second) {
            sort(first, mid.first, ideal, less);
            first = mid.second;
        } else {
            sort(mid.second, last, ideal, less);
            last = mid.first;
        }
    }

    if (kInsertionSortMax < count)
        heapSort(first, last, less);
    else if (1 < count)
        insertion(first, last, less);
}

}  // namespace msvc_sort

// std::sort as Visual C++ 2010 builds it (0x102C21E0 / 0x102C22E0 for the resources manager's lists:
// an introsort, 32 elements or fewer by insertion, a median of three or of nine past 40, a heap
// sort past 1.5 log2 n divisions)
template <class It, class Less>
void msvcSort(It first, It last, Less less) {
    msvc_sort::sort(first, last, last - first, less);
}

}  // namespace Rabbids
