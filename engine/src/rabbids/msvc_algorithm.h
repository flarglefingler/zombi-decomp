#pragma once

#include <utility>

#include "gear/types.h"
#include "rabbids/interfaces.h"

// The C runtime's rand() and the two standard algorithms the DLL's resources manager runs on its
// lists, as the DLL's compiler (Visual C++ 2010) builds them, so an equal key or a draw comes out
// in the same order. docs/gameplay/loot.md 8.
namespace rabbids {

// rand(), the C runtime's (imported from MSVCR110.DLL like the exe's, its state the calling thread's):
// holdrand × 214013 + 2531011, bits 16..30, from the engine's one game-thread state, so the exe's
// draws before the DLL's (the post chain's table, 0x520DF0: 0x24C2 words at the start) count
// (gear/crt_rand.h, abi/msvcr110.h, docs/deviations.md T335)
struct zd_CrtRand {
    i32 next() { return g_msvcr110_Interface->zd_Rand(); }
};

extern zd_CrtRand g_zd_CrtRand;

// 0x102C2FE0: a number below `n` from rand()'s 15 bits (the random_shuffle's generator: 15 bits a
// draw, RAND_MAX 0x7FFF; chunks gathered while their span is below n − 1, the draw done again
// while it falls in the span's last incomplete bucket)
inline u32 zd_RandBelow(u32 n) {
    for (;;) {
        u32 r = 0, m = 0;
        if (n != 1) {
            do {
                u32 x;
                do {
                    x = u32(g_zd_CrtRand.next());
                } while (0x7FFFu < x);
                r = (r << 15) | x;
                m = (m << 15) | 0x7FFFu;
            } while (m < n - 1);
        }

        if (!(m / n <= r / n && m % n != n - 1)) return r % n;
    }
}

// 0x102C2180 (std::random_shuffle): each element from the second on swapped with one at a draw
// below its index + 1
template <class It>
void zd_RandomShuffle(It first, It last) {
    if (first == last) return;
    u32 i = 2;
    for (It it = first + 1; it != last; ++it, ++i) {
        const u32 j = zd_RandBelow(i);
        std::swap(*it, *(first + j));
    }
}

namespace msvc_sort {

template <class It, class Less>
void med3(It a, It b, It c, Less less) {
    if (less(*b, *a)) std::swap(*b, *a);
    if (less(*c, *b)) {
        std::swap(*c, *b);
        if (less(*b, *a)) std::swap(*b, *a);
    }
}

template <class It, class Less>
void median(It first, It mid, It last, Less less) {
    if (40 < last - first) {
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
    It pfirst = mid, plast = pfirst + 1;
    while (first < pfirst && !less(*(pfirst - 1), *pfirst) && !less(*pfirst, *(pfirst - 1))) --pfirst;
    while (plast < last && !less(*plast, *pfirst) && !less(*pfirst, *plast)) ++plast;
    It gfirst = plast, glast = pfirst;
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
            for (It p = next; p != first; --p) *p = *(p - 1);
            *first = val;
        } else {
            It p = next;
            for (It q = p - 1; less(val, *q); --q) {
                *p = *q;
                p = q;
            }

            *p = val;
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
    const std::ptrdiff_t n = last - first;
    if (1 < n)
        for (std::ptrdiff_t hole = n / 2; 0 < hole;) {
            --hole;
            adjustHeap(first, hole, n, *(first + hole), less);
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
    for (; 32 < (count = last - first) && 0 < ideal;) {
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

    if (32 < count)
        heapSort(first, last, less);
    else if (1 < count)
        insertion(first, last, less);
}

}  // namespace msvc_sort

// std::sort as Visual C++ 2010 builds it (0x102C21E0 / 0x102C22E0 for the resources manager's lists:
// an introsort, 32 elements or fewer by insertion, a median of three or of nine past 40, a heap
// sort past 1.5 log2 n divisions)
template <class It, class Less>
void zd_MsvcSort(It first, It last, Less less) {
    msvc_sort::sort(first, last, last - first, less);
}

}  // namespace rabbids
