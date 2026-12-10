// sort.c — the one sort of the program: fluxsort 1.2.1.3 over quadsort 1.2.1.3 by Igor van den Hoven
// (public domain, https://github.com/scandum/fluxsort), compiled once, for 8-byte elements and a qsort
// comparison called through a pointer. The code depends only on the element size and the comparison.
// Elements of another size are sorted as byte offsets into their array, then permuted into place.
//
// Upstream's comparator-function mode, kept apart from the renaming and the modern-C cleanups: clang and
// gcc each get their branchless merges, and above QUAD_CACHE elements gcc merges with branches
// and the analysis takes quadsort.
#include "sort.h"
#include "base.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

// 8 bytes of any type at any alignment: a qsort array element, or a byte offset into one (sort_stable). With
// alignment 1, the arrays of it the sort declares are aligned by hand: the comparison reads them as the
// caller's 8-byte type, whose alignment divides 8.
typedef uint64_t elem [[gnu::may_alias, gnu::aligned(1)]];
// base == nullptr: the elements are compared; else they are offsets of the compared elements in base.
typedef struct sctx { sort_cmp *f; const unsigned char *base; } sctx;
static inline int elem_cmp(const sctx cx[static 1], const elem *a, const elem *b) {
    if (!cx->base) return cx->f(a, b);
    return cx->f(cx->base + (size_t)*a, cx->base + (size_t)*b);
}
#define CMP(a, b) elem_cmp(cx, a, b)

constexpr size_t QUAD_CACHE = 262144;
constexpr size_t FLUX_OUT = 96;

#if !defined __clang__
#define head_branchless_merge(ptd, x, ptl, ptr) \
    x = CMP(ptl, ptr) <= 0; \
    *ptd = *ptl; \
    ptl += x; \
    ptd[x] = *ptr; \
    ptr += !x; \
    ptd++;
#else
#define head_branchless_merge(ptd, x, ptl, ptr) *ptd++ = CMP(ptl, ptr) <= 0 ? *ptl++ : *ptr++;
#endif

#if !defined __clang__
#define tail_branchless_merge(tpd, y, tpl, tpr) \
    y = CMP(tpl, tpr) <= 0; \
    *tpd = *tpl; \
    tpl -= !y; \
    tpd--; \
    tpd[y] = *tpr; \
    tpr -= y;
#else
#define tail_branchless_merge(tpd, x, tpl, tpr) *tpd-- = CMP(tpl, tpr) > 0 ? *tpl-- : *tpr--;
#endif

// guarantee small parity merges are inlined with minimal overhead

#define parity_merge_two(array, swap, x, ptl, ptr, pts) \
    ptl = array; \
    ptr = array + 2; \
    pts = swap; \
    head_branchless_merge(pts, x, ptl, ptr); \
    *pts = CMP(ptl, ptr) <= 0 ? *ptl : *ptr; \
\
    ptl = array + 1; \
    ptr = array + 3; \
    pts = swap + 3; \
    tail_branchless_merge(pts, x, ptl, ptr); \
    *pts = CMP(ptl, ptr) > 0 ? *ptl : *ptr;

#define parity_merge_four(array, swap, x, ptl, ptr, pts) \
    ptl = array + 0; \
    ptr = array + 4; \
    pts = swap; \
    head_branchless_merge(pts, x, ptl, ptr); \
    head_branchless_merge(pts, x, ptl, ptr); \
    head_branchless_merge(pts, x, ptl, ptr); \
    *pts = CMP(ptl, ptr) <= 0 ? *ptl : *ptr; \
\
    ptl = array + 3; \
    ptr = array + 7; \
    pts = swap + 7; \
    tail_branchless_merge(pts, x, ptl, ptr); \
    tail_branchless_merge(pts, x, ptl, ptr); \
    tail_branchless_merge(pts, x, ptl, ptr); \
    *pts = CMP(ptl, ptr) > 0 ? *ptl : *ptr;

#if !defined __clang__
#define branchless_swap(pta, swap, x) \
    x = CMP(pta, pta + 1) > 0; \
    swap = pta[!x]; \
    pta[0] = pta[x]; \
    pta[1] = swap;
#else
#define branchless_swap(pta, swap, x) \
    x = 0; \
    swap = CMP(pta, pta + 1) > 0 ? pta[x++] : pta[1]; \
    pta[0] = pta[x]; \
    pta[1] = swap;
#endif

#define swap_branchless(pta, swap, x, y) \
    x = CMP(pta, pta + 1) > 0; \
    y = !x; \
    swap = pta[y]; \
    pta[0] = pta[x]; \
    pta[1] = swap;

// the next seven functions are used for sorting 0 to 31 elements

static void parity_swap_four(elem *array, const sctx cx[static 1]) {
    elem tmp, *pta = array;
    size_t x;

    branchless_swap(pta, tmp, x);
    pta += 2;
    branchless_swap(pta, tmp, x);
    pta--;

    if (CMP(pta, pta + 1) > 0) {
        tmp = pta[0];
        pta[0] = pta[1];
        pta[1] = tmp;
        pta--;

        branchless_swap(pta, tmp, x);
        pta += 2;
        branchless_swap(pta, tmp, x);
        pta--;
        branchless_swap(pta, tmp, x);
    }
}

static void parity_swap_five(elem *array, const sctx cx[static 1]) {
    elem tmp, *pta = array;
    size_t x, y;

    branchless_swap(pta, tmp, x);
    pta += 2;
    branchless_swap(pta, tmp, x);
    pta -= 1;
    branchless_swap(pta, tmp, x);
    pta += 2;
    branchless_swap(pta, tmp, y);
    pta = array;

    if (x + y) {
        branchless_swap(pta, tmp, x);
        pta += 2;
        branchless_swap(pta, tmp, x);
        pta -= 1;
        branchless_swap(pta, tmp, x);
        pta += 2;
        branchless_swap(pta, tmp, x);
        pta = array;
        branchless_swap(pta, tmp, x);
        pta += 2;
        branchless_swap(pta, tmp, x);
        pta -= 1;
    }
}

static void parity_swap_six(elem *array, elem *swap, const sctx cx[static 1]) {
    elem tmp, *pta = array, *ptl, *ptr;
    size_t x, y;

    branchless_swap(pta, tmp, x);
    pta++;
    branchless_swap(pta, tmp, x);
    pta += 3;
    branchless_swap(pta, tmp, x);
    pta--;
    branchless_swap(pta, tmp, x);
    pta = array;

    if (CMP(pta + 2, pta + 3) <= 0) {
        branchless_swap(pta, tmp, x);
        pta += 4;
        branchless_swap(pta, tmp, x);
        return;
    }
    x = CMP(pta, pta + 1) > 0;
    y = !x;
    swap[0] = pta[x];
    swap[1] = pta[y];
    swap[2] = pta[2];
    pta += 4;
    x = CMP(pta, pta + 1) > 0;
    y = !x;
    swap[4] = pta[x];
    swap[5] = pta[y];
    swap[3] = pta[-1];

    pta = array;
    ptl = swap;
    ptr = swap + 3;

    head_branchless_merge(pta, x, ptl, ptr);
    head_branchless_merge(pta, x, ptl, ptr);
    head_branchless_merge(pta, x, ptl, ptr);

    pta = array + 5;
    ptl = swap + 2;
    ptr = swap + 5;

    tail_branchless_merge(pta, y, ptl, ptr);
    tail_branchless_merge(pta, y, ptl, ptr);
    *pta = CMP(ptl, ptr) > 0 ? *ptl : *ptr;
}

static void parity_swap_seven(elem *array, elem *swap, const sctx cx[static 1]) {
    elem tmp, *pta = array, *ptl, *ptr;
    size_t x, y;

    branchless_swap(pta, tmp, x);
    pta += 2;
    branchless_swap(pta, tmp, x);
    pta += 2;
    branchless_swap(pta, tmp, x);
    pta -= 3;
    branchless_swap(pta, tmp, y);
    pta += 2;
    branchless_swap(pta, tmp, x);
    pta += 2;
    y += x;
    branchless_swap(pta, tmp, x);
    pta -= 1;
    y += x;

    if (y == 0) return;

    branchless_swap(pta, tmp, x);
    pta = array;

    x = CMP(pta, pta + 1) > 0;
    swap[0] = pta[x];
    swap[1] = pta[!x];
    swap[2] = pta[2];
    pta += 3;
    x = CMP(pta, pta + 1) > 0;
    swap[3] = pta[x];
    swap[4] = pta[!x];
    pta += 2;
    x = CMP(pta, pta + 1) > 0;
    swap[5] = pta[x];
    swap[6] = pta[!x];

    pta = array;
    ptl = swap;
    ptr = swap + 3;

    head_branchless_merge(pta, x, ptl, ptr);
    head_branchless_merge(pta, x, ptl, ptr);
    head_branchless_merge(pta, x, ptl, ptr);

    pta = array + 6;
    ptl = swap + 2;
    ptr = swap + 6;

    tail_branchless_merge(pta, y, ptl, ptr);
    tail_branchless_merge(pta, y, ptl, ptr);
    tail_branchless_merge(pta, y, ptl, ptr);
    *pta = CMP(ptl, ptr) > 0 ? *ptl : *ptr;
}

static void tiny_sort(elem *array, elem *swap, size_t nmemb, const sctx cx[static 1]) {
    elem tmp;
    size_t x;

    switch (nmemb) {
        case 0:
        case 1: return;
        case 2: branchless_swap(array, tmp, x); return;
        case 3:
            branchless_swap(array, tmp, x);
            array++;
            branchless_swap(array, tmp, x);
            array--;
            branchless_swap(array, tmp, x);
            return;
        case 4: parity_swap_four(array, cx); return;
        case 5: parity_swap_five(array, cx); return;
        case 6: parity_swap_six(array, swap, cx); return;
        case 7: parity_swap_seven(array, swap, cx); return;
    }
}

// left must be equal or one smaller than right

static void parity_merge(elem *dest, elem *from, size_t left, size_t right, const sctx cx[static 1]) {
    elem *ptl, *ptr, *tpl, *tpr, *tpd, *ptd;
#if !defined __clang__
    size_t x, y;
#endif
    ptl = from;
    ptr = from + left;
    ptd = dest;
    tpl = ptr - 1;
    tpr = tpl + right;
    tpd = dest + left + right - 1;

    if (left < right) { *ptd++ = CMP(ptl, ptr) <= 0 ? *ptl++ : *ptr++; }
    *ptd++ = CMP(ptl, ptr) <= 0 ? *ptl++ : *ptr++;

#if !defined __clang__ // cache limit workaround for gcc
    if (left > QUAD_CACHE) {
        while (--left) {
            *ptd++ = CMP(ptl, ptr) <= 0 ? *ptl++ : *ptr++;
            *tpd-- = CMP(tpl, tpr) > 0 ? *tpl-- : *tpr--;
        }
    } else
#endif
    {
        while (--left) {
            head_branchless_merge(ptd, x, ptl, ptr);
            tail_branchless_merge(tpd, y, tpl, tpr);
        }
    }
    *tpd = CMP(tpl, tpr) > 0 ? *tpl : *tpr;
}

static void tail_swap(elem *array, elem *swap, size_t nmemb, const sctx cx[static 1]) {
    if (nmemb < 8) {
        tiny_sort(array, swap, nmemb, cx);
        return;
    }
    size_t quad1, quad2, quad3, quad4, half1, half2;

    half1 = nmemb / 2;
    quad1 = half1 / 2;
    quad2 = half1 - quad1;
    half2 = nmemb - half1;
    quad3 = half2 / 2;
    quad4 = half2 - quad3;

    elem *pta = array;

    tail_swap(pta, swap, quad1, cx);
    pta += quad1;
    tail_swap(pta, swap, quad2, cx);
    pta += quad2;
    tail_swap(pta, swap, quad3, cx);
    pta += quad3;
    tail_swap(pta, swap, quad4, cx);

    if (CMP(array + quad1 - 1, array + quad1) <= 0 && CMP(array + half1 - 1, array + half1) <= 0 &&
        CMP(pta - 1, pta) <= 0) {
        return;
    }
    parity_merge(swap, array, quad1, quad2, cx);
    parity_merge(swap + half1, array + half1, quad3, quad4, cx);
    parity_merge(array, swap, half1, half2, cx);
}

// the next three functions create sorted blocks of 32 elements

static void quad_reversal(elem *pta, elem *ptz) {
    elem *ptb, *pty, tmp1, tmp2;

    size_t loop = (ptz - pta) / 2;

    ptb = pta + loop;
    pty = ptz - loop;

    if (loop % 2 == 0) {
        tmp2 = *ptb;
        *ptb-- = *pty;
        *pty++ = tmp2;
        loop--;
    }

    loop /= 2;

    do {
        tmp1 = *pta;
        *pta++ = *ptz;
        *ptz-- = tmp1;
        tmp2 = *ptb;
        *ptb-- = *pty;
        *pty++ = tmp2;
    } while (loop--);
}

static void quad_swap_merge(elem *array, elem *swap, const sctx cx[static 1]) {
    elem *pts, *ptl, *ptr;
#if !defined __clang__
    size_t x;
#endif
    parity_merge_two(array + 0, swap + 0, x, ptl, ptr, pts);
    parity_merge_two(array + 4, swap + 4, x, ptl, ptr, pts);

    parity_merge_four(swap, array, x, ptl, ptr, pts);
}

static void tail_merge(elem *array, elem *swap, size_t swap_size, size_t nmemb, size_t block, const sctx cx[static 1]);

static size_t quad_swap(elem *array, size_t nmemb, const sctx cx[static 1]) {
    elem tmp;
    alignas(sizeof(elem)) elem swap[32];
    size_t count;
    elem *pta, *pts;
    unsigned char v1, v2, v3, v4, x;
    pta = array;

    count = nmemb / 8;

    while (count--) {
        v1 = CMP(pta + 0, pta + 1) > 0;
        v2 = CMP(pta + 2, pta + 3) > 0;
        v3 = CMP(pta + 4, pta + 5) > 0;
        v4 = CMP(pta + 6, pta + 7) > 0;

        switch (v1 + v2 * 2 + v3 * 4 + v4 * 8) {
            case 0:
                if (CMP(pta + 1, pta + 2) <= 0 && CMP(pta + 3, pta + 4) <= 0 && CMP(pta + 5, pta + 6) <= 0) {
                    goto ordered;
                }
                quad_swap_merge(pta, swap, cx);
                break;

            case 15:
                if (CMP(pta + 1, pta + 2) > 0 && CMP(pta + 3, pta + 4) > 0 && CMP(pta + 5, pta + 6) > 0) {
                    pts = pta;
                    goto reversed;
                }
                [[fallthrough]];
            default:
            not_ordered:
                x = !v1;
                tmp = pta[x];
                pta[0] = pta[v1];
                pta[1] = tmp;
                pta += 2;
                x = !v2;
                tmp = pta[x];
                pta[0] = pta[v2];
                pta[1] = tmp;
                pta += 2;
                x = !v3;
                tmp = pta[x];
                pta[0] = pta[v3];
                pta[1] = tmp;
                pta += 2;
                x = !v4;
                tmp = pta[x];
                pta[0] = pta[v4];
                pta[1] = tmp;
                pta -= 6;

                quad_swap_merge(pta, swap, cx);
        }
        pta += 8;

        continue;

    ordered:

        pta += 8;

        if (count--) {
            v1 = CMP(pta + 0, pta + 1) > 0;
            v2 = CMP(pta + 2, pta + 3) > 0;
            v3 = CMP(pta + 4, pta + 5) > 0;
            v4 = CMP(pta + 6, pta + 7) > 0;
            if (v1 | v2 | v3 | v4) {
                if (v1 + v2 + v3 + v4 == 4 && CMP(pta + 1, pta + 2) > 0 && CMP(pta + 3, pta + 4) > 0 &&
                    CMP(pta + 5, pta + 6) > 0) {
                    pts = pta;
                    goto reversed;
                }
                goto not_ordered;
            }
            if (CMP(pta + 1, pta + 2) <= 0 && CMP(pta + 3, pta + 4) <= 0 && CMP(pta + 5, pta + 6) <= 0) {
                goto ordered;
            }
            quad_swap_merge(pta, swap, cx);
            pta += 8;
            continue;
        }
        break;

    reversed:

        pta += 8;

        if (count--) {
            v1 = CMP(pta + 0, pta + 1) <= 0;
            v2 = CMP(pta + 2, pta + 3) <= 0;
            v3 = CMP(pta + 4, pta + 5) <= 0;
            v4 = CMP(pta + 6, pta + 7) <= 0;
            if (!(v1 | v2 | v3 | v4) && CMP(pta - 1, pta) > 0 && CMP(pta + 1, pta + 2) > 0 &&
                CMP(pta + 3, pta + 4) > 0 && CMP(pta + 5, pta + 6) > 0) {
                goto reversed;
            }
            quad_reversal(pts, pta - 1);

            if (v1 + v2 + v3 + v4 == 4 && CMP(pta + 1, pta + 2) <= 0 && CMP(pta + 3, pta + 4) <= 0 &&
                CMP(pta + 5, pta + 6) <= 0) {
                goto ordered;
            }
            if (v1 + v2 + v3 + v4 == 0 && CMP(pta + 1, pta + 2) > 0 && CMP(pta + 3, pta + 4) > 0 &&
                CMP(pta + 5, pta + 6) > 0) {
                pts = pta;
                goto reversed;
            }

            x = !v1;
            tmp = pta[v1];
            pta[0] = pta[x];
            pta[1] = tmp;
            pta += 2;
            x = !v2;
            tmp = pta[v2];
            pta[0] = pta[x];
            pta[1] = tmp;
            pta += 2;
            x = !v3;
            tmp = pta[v3];
            pta[0] = pta[x];
            pta[1] = tmp;
            pta += 2;
            x = !v4;
            tmp = pta[v4];
            pta[0] = pta[x];
            pta[1] = tmp;
            pta -= 6;

            if (CMP(pta + 1, pta + 2) > 0 || CMP(pta + 3, pta + 4) > 0 || CMP(pta + 5, pta + 6) > 0) {
                quad_swap_merge(pta, swap, cx);
            }
            pta += 8;
            continue;
        }

        switch (nmemb % 8) {
            case 7:
                if (CMP(pta + 5, pta + 6) <= 0) break;
                [[fallthrough]];
            case 6:
                if (CMP(pta + 4, pta + 5) <= 0) break;
                [[fallthrough]];
            case 5:
                if (CMP(pta + 3, pta + 4) <= 0) break;
                [[fallthrough]];
            case 4:
                if (CMP(pta + 2, pta + 3) <= 0) break;
                [[fallthrough]];
            case 3:
                if (CMP(pta + 1, pta + 2) <= 0) break;
                [[fallthrough]];
            case 2:
                if (CMP(pta + 0, pta + 1) <= 0) break;
                [[fallthrough]];
            case 1:
                if (CMP(pta - 1, pta + 0) <= 0) break;
                [[fallthrough]];
            case 0:
                quad_reversal(pts, pta + nmemb % 8 - 1);

                if (pts == array) { return 1; }
                goto reverse_end;
        }
        quad_reversal(pts, pta - 1);
        break;
    }
    tail_swap(pta, swap, nmemb % 8, cx);

reverse_end:

    pta = array;

    for (count = nmemb / 32; count--; pta += 32) {
        if (CMP(pta + 7, pta + 8) <= 0 && CMP(pta + 15, pta + 16) <= 0 && CMP(pta + 23, pta + 24) <= 0) { continue; }
        parity_merge(swap, pta, 8, 8, cx);
        parity_merge(swap + 16, pta + 16, 8, 8, cx);
        parity_merge(pta, swap, 16, 16, cx);
    }

    if (nmemb % 32 > 8) { tail_merge(pta, swap, 32, nmemb % 32, 8, cx); }
    return 0;
}

// The next six functions are quad merge support routines

static void cross_merge(elem *dest, elem *from, size_t left, size_t right, const sctx cx[static 1]) {
    elem *ptl, *tpl, *ptr, *tpr, *ptd, *tpd;
    size_t loop;
#if !defined __clang__
    size_t x, y;
#endif
    ptl = from;
    ptr = from + left;
    tpl = ptr - 1;
    tpr = tpl + right;

    if (left + 1 >= right && right >= left && left >= 32) {
        if (CMP(ptl + 15, ptr) > 0 && CMP(ptl, ptr + 15) <= 0 && CMP(tpl, tpr - 15) > 0 && CMP(tpl - 15, tpr) <= 0) {
            parity_merge(dest, from, left, right, cx);
            return;
        }
    }
    ptd = dest;
    tpd = dest + left + right - 1;

    for (;;) {
        if (tpl - ptl > 8) {
        ptl8_ptr:
            if (CMP(ptl + 7, ptr) <= 0) {
                memcpy(ptd, ptl, 8 * sizeof(elem));
                ptd += 8;
                ptl += 8;

                if (tpl - ptl > 8) { goto ptl8_ptr; }
                continue;
            }

        tpl8_tpr:
            if (CMP(tpl - 7, tpr) > 0) {
                tpd -= 7;
                tpl -= 7;
                memcpy(tpd--, tpl--, 8 * sizeof(elem));

                if (tpl - ptl > 8) { goto tpl8_tpr; }
                continue;
            }
        }

        if (tpr - ptr > 8) {
        ptl_ptr8:
            if (CMP(ptl, ptr + 7) > 0) {
                memcpy(ptd, ptr, 8 * sizeof(elem));
                ptd += 8;
                ptr += 8;

                if (tpr - ptr > 8) { goto ptl_ptr8; }
                continue;
            }

        tpl_tpr8:
            if (CMP(tpl, tpr - 7) <= 0) {
                tpd -= 7;
                tpr -= 7;
                memcpy(tpd--, tpr--, 8 * sizeof(elem));

                if (tpr - ptr > 8) { goto tpl_tpr8; }
                continue;
            }
        }

        if (tpd - ptd < 16) { break; }

#if !defined __clang__
        if (left > QUAD_CACHE) {
            loop = 8;
            do {
                *ptd++ = CMP(ptl, ptr) <= 0 ? *ptl++ : *ptr++;
                *tpd-- = CMP(tpl, tpr) > 0 ? *tpl-- : *tpr--;
            } while (--loop);
        } else
#endif
        {
            loop = 8;
            do {
                head_branchless_merge(ptd, x, ptl, ptr);
                tail_branchless_merge(tpd, y, tpl, tpr);
            } while (--loop);
        }
    }

    while (ptl <= tpl && ptr <= tpr) { *ptd++ = CMP(ptl, ptr) <= 0 ? *ptl++ : *ptr++; }
    while (ptl <= tpl) { *ptd++ = *ptl++; }
    while (ptr <= tpr) { *ptd++ = *ptr++; }
}

static void quad_merge_block(elem *array, elem *swap, size_t block, const sctx cx[static 1]) {
    elem *pt1, *pt2, *pt3;
    size_t block_x_2 = block * 2;

    pt1 = array + block;
    pt2 = pt1 + block;
    pt3 = pt2 + block;

    switch ((CMP(pt1 - 1, pt1) <= 0) | (CMP(pt3 - 1, pt3) <= 0) * 2) {
        case 0:
            cross_merge(swap, array, block, block, cx);
            cross_merge(swap + block_x_2, pt2, block, block, cx);
            break;
        case 1:
            memcpy(swap, array, block_x_2 * sizeof(elem));
            cross_merge(swap + block_x_2, pt2, block, block, cx);
            break;
        case 2:
            cross_merge(swap, array, block, block, cx);
            memcpy(swap + block_x_2, pt2, block_x_2 * sizeof(elem));
            break;
        case 3:
            if (CMP(pt2 - 1, pt2) <= 0) return;
            memcpy(swap, array, block_x_2 * 2 * sizeof(elem));
    }
    cross_merge(array, swap, block_x_2, block_x_2, cx);
}

static size_t quad_merge(elem *array, elem *swap, size_t swap_size, size_t nmemb, size_t block,
                         const sctx cx[static 1]) {
    elem *pta, *pte;

    pte = array + nmemb;

    block *= 4;

    while (block <= nmemb && block <= swap_size) {
        pta = array;

        do {
            quad_merge_block(pta, swap, block / 4, cx);

            pta += block;
        } while (pta + block <= pte);

        tail_merge(pta, swap, swap_size, pte - pta, block / 4, cx);

        block *= 4;
    }

    tail_merge(array, swap, swap_size, nmemb, block / 4, cx);

    return block / 2;
}

static void partial_forward_merge(elem *array, elem *swap, size_t nmemb, size_t block, const sctx cx[static 1]) {
    elem *ptl, *ptr, *tpl, *tpr;
    size_t x;

    if (nmemb == block) { return; }

    ptr = array + block;
    tpr = array + nmemb - 1;

    if (CMP(ptr - 1, ptr) <= 0) { return; }

    memcpy(swap, array, block * sizeof(elem));

    ptl = swap;
    tpl = swap + block - 1;

    while (ptl < tpl - 1 && ptr < tpr - 1) {
    ptr2:
        if (CMP(ptl, ptr + 1) > 0) {
            *array++ = *ptr++;
            *array++ = *ptr++;

            if (ptr < tpr - 1) { goto ptr2; }
            break;
        }
        if (CMP(ptl + 1, ptr) <= 0) {
            *array++ = *ptl++;
            *array++ = *ptl++;

            if (ptl < tpl - 1) { goto ptl2; }
            break;
        }

        goto cross_swap;

    ptl2:
        if (CMP(ptl + 1, ptr) <= 0) {
            *array++ = *ptl++;
            *array++ = *ptl++;

            if (ptl < tpl - 1) { goto ptl2; }
            break;
        }

        if (CMP(ptl, ptr + 1) > 0) {
            *array++ = *ptr++;
            *array++ = *ptr++;

            if (ptr < tpr - 1) { goto ptr2; }
            break;
        }

    cross_swap:

        x = CMP(ptl, ptr) <= 0;
        array[x] = *ptr;
        ptr += 1;
        array[!x] = *ptl;
        ptl += 1;
        array += 2;
        head_branchless_merge(array, x, ptl, ptr);
    }

    while (ptl <= tpl && ptr <= tpr) { *array++ = CMP(ptl, ptr) <= 0 ? *ptl++ : *ptr++; }

    while (ptl <= tpl) { *array++ = *ptl++; }
}

static void partial_backward_merge(elem *array, elem *swap, size_t swap_size, size_t nmemb, size_t block,
                                   const sctx cx[static 1]) {
    elem *tpl, *tpa, *tpr;
    size_t right, loop, x;

    if (nmemb == block) { return; }

    tpl = array + block - 1;
    tpa = array + nmemb - 1;

    if (CMP(tpl, tpl + 1) <= 0) { return; }

    right = nmemb - block;

    if (nmemb <= swap_size && right >= 64) {
        cross_merge(swap, array, block, right, cx);

        memcpy(array, swap, nmemb * sizeof(elem));

        return;
    }

    memcpy(swap, array + block, right * sizeof(elem));

    tpr = swap + right - 1;

    while (tpl > array + 16 && tpr > swap + 16) {
    tpl_tpr16:
        if (CMP(tpl, tpr - 15) <= 0) {
            loop = 16;
            do *tpa-- = *tpr--;
            while (--loop);

            if (tpr > swap + 16) { goto tpl_tpr16; }
            break;
        }

    tpl16_tpr:
        if (CMP(tpl - 15, tpr) > 0) {
            loop = 16;
            do *tpa-- = *tpl--;
            while (--loop);

            if (tpl > array + 16) { goto tpl16_tpr; }
            break;
        }
        loop = 8;
        do {
            if (CMP(tpl, tpr - 1) <= 0) {
                *tpa-- = *tpr--;
                *tpa-- = *tpr--;
            } else if (CMP(tpl - 1, tpr) > 0) {
                *tpa-- = *tpl--;
                *tpa-- = *tpl--;
            } else {
                x = CMP(tpl, tpr) <= 0;
                tpa--;
                tpa[x] = *tpr;
                tpr -= 1;
                tpa[!x] = *tpl;
                tpl -= 1;
                tpa--;
                tail_branchless_merge(tpa, x, tpl, tpr);
            }
        } while (--loop);
    }

    while (tpr > swap + 1 && tpl > array + 1) {
    tpr2:
        if (CMP(tpl, tpr - 1) <= 0) {
            *tpa-- = *tpr--;
            *tpa-- = *tpr--;

            if (tpr > swap + 1) { goto tpr2; }
            break;
        }

        if (CMP(tpl - 1, tpr) > 0) {
            *tpa-- = *tpl--;
            *tpa-- = *tpl--;

            if (tpl > array + 1) { goto tpl2; }
            break;
        }
        goto cross_swap;

    tpl2:
        if (CMP(tpl - 1, tpr) > 0) {
            *tpa-- = *tpl--;
            *tpa-- = *tpl--;

            if (tpl > array + 1) { goto tpl2; }
            break;
        }

        if (CMP(tpl, tpr - 1) <= 0) {
            *tpa-- = *tpr--;
            *tpa-- = *tpr--;

            if (tpr > swap + 1) { goto tpr2; }
            break;
        }
    cross_swap:

        x = CMP(tpl, tpr) <= 0;
        tpa--;
        tpa[x] = *tpr;
        tpr -= 1;
        tpa[!x] = *tpl;
        tpl -= 1;
        tpa--;
        tail_branchless_merge(tpa, x, tpl, tpr);
    }

    while (tpr >= swap && tpl >= array) { *tpa-- = CMP(tpl, tpr) > 0 ? *tpl-- : *tpr--; }

    while (tpr >= swap) { *tpa-- = *tpr--; }
}

static void tail_merge(elem *array, elem *swap, size_t swap_size, size_t nmemb, size_t block, const sctx cx[static 1]) {
    elem *pta, *pte;

    pte = array + nmemb;

    while (block < nmemb && block <= swap_size) {
        for (pta = array; pta + block < pte; pta += block * 2) {
            if (pta + block * 2 < pte) {
                partial_backward_merge(pta, swap, swap_size, block * 2, block, cx);

                continue;
            }
            partial_backward_merge(pta, swap, swap_size, pte - pta, block, cx);

            break;
        }
        block *= 2;
    }
}

// the next four functions provide in-place rotate merge support

static void trinity_rotation(elem *array, elem *swap, size_t swap_size, size_t nmemb, size_t left) {
    elem temp;
    size_t bridge, right = nmemb - left;

    if (swap_size > 65536) { swap_size = 65536; }

    if (left < right) {
        if (left <= swap_size) {
            memcpy(swap, array, left * sizeof(elem));
            memmove(array, array + left, right * sizeof(elem));
            memcpy(array + right, swap, left * sizeof(elem));
        } else {
            elem *pta, *ptb, *ptc, *ptd;

            pta = array;
            ptb = pta + left;

            bridge = right - left;

            if (bridge <= swap_size && bridge > 3) {
                ptc = pta + right;
                ptd = ptc + left;

                memcpy(swap, ptb, bridge * sizeof(elem));

                while (left--) {
                    *--ptc = *--ptd;
                    *ptd = *--ptb;
                }
                memcpy(pta, swap, bridge * sizeof(elem));
            } else {
                ptc = ptb;
                ptd = ptc + right;

                bridge = left / 2;

                while (bridge--) {
                    temp = *--ptb;
                    *ptb = *pta;
                    *pta++ = *ptc;
                    *ptc++ = *--ptd;
                    *ptd = temp;
                }

                bridge = (ptd - ptc) / 2;

                while (bridge--) {
                    temp = *ptc;
                    *ptc++ = *--ptd;
                    *ptd = *pta;
                    *pta++ = temp;
                }

                bridge = (ptd - pta) / 2;

                while (bridge--) {
                    temp = *pta;
                    *pta++ = *--ptd;
                    *ptd = temp;
                }
            }
        }
    } else if (right < left) {
        if (right <= swap_size) {
            memcpy(swap, array + left, right * sizeof(elem));
            memmove(array + right, array, left * sizeof(elem));
            memcpy(array, swap, right * sizeof(elem));
        } else {
            elem *pta, *ptb, *ptc, *ptd;

            pta = array;
            ptb = pta + left;

            bridge = left - right;

            if (bridge <= swap_size && bridge > 3) {
                ptc = pta + right;
                ptd = ptc + left;

                memcpy(swap, ptc, bridge * sizeof(elem));

                while (right--) {
                    *ptc++ = *pta;
                    *pta++ = *ptb++;
                }
                memcpy(ptd - bridge, swap, bridge * sizeof(elem));
            } else {
                ptc = ptb;
                ptd = ptc + right;

                bridge = right / 2;

                while (bridge--) {
                    temp = *--ptb;
                    *ptb = *pta;
                    *pta++ = *ptc;
                    *ptc++ = *--ptd;
                    *ptd = temp;
                }

                bridge = (ptb - pta) / 2;

                while (bridge--) {
                    temp = *--ptb;
                    *ptb = *pta;
                    *pta++ = *--ptd;
                    *ptd = temp;
                }

                bridge = (ptd - pta) / 2;

                while (bridge--) {
                    temp = *pta;
                    *pta++ = *--ptd;
                    *ptd = temp;
                }
            }
        }
    } else {
        elem *pta, *ptb;

        pta = array;
        ptb = pta + left;

        while (left--) {
            temp = *pta;
            *pta++ = *ptb;
            *ptb++ = temp;
        }
    }
}

static size_t monobound_binary_first(elem *array, elem *value, size_t top, const sctx cx[static 1]) {
    elem *end;
    size_t mid;

    end = array + top;

    while (top > 1) {
        mid = top / 2;

        if (CMP(value, end - mid) <= 0) { end -= mid; }
        top -= mid;
    }

    if (CMP(value, end - 1) <= 0) { end--; }
    return (end - array);
}

static void rotate_merge_block(elem *array, elem *swap, size_t swap_size, size_t lblock, size_t right,
                               const sctx cx[static 1]) {
    size_t left, rblock, unbalanced;

    if (CMP(array + lblock - 1, array + lblock) <= 0) { return; }

    rblock = lblock / 2;
    lblock -= rblock;

    left = monobound_binary_first(array + lblock + rblock, array + lblock, right, cx);

    right -= left;

    // [ lblock ] [ rblock ] [ left ] [ right ]

    if (left) {
        if (lblock + left <= swap_size) {
            memcpy(swap, array, lblock * sizeof(elem));
            memcpy(swap + lblock, array + lblock + rblock, left * sizeof(elem));
            memmove(array + lblock + left, array + lblock, rblock * sizeof(elem));

            cross_merge(array, swap, lblock, left, cx);
        } else {
            trinity_rotation(array + lblock, swap, swap_size, rblock + left, rblock);

            unbalanced = (left * 2 < lblock) | (lblock * 2 < left);

            if (unbalanced && left <= swap_size) {
                partial_backward_merge(array, swap, swap_size, lblock + left, lblock, cx);
            } else if (unbalanced && lblock <= swap_size) {
                partial_forward_merge(array, swap, lblock + left, lblock, cx);
            } else {
                rotate_merge_block(array, swap, swap_size, lblock, left, cx);
            }
        }
    }

    if (right) {
        unbalanced = (right * 2 < rblock) | (rblock * 2 < right);

        if ((unbalanced && right <= swap_size) || right + rblock <= swap_size) {
            partial_backward_merge(array + lblock + left, swap, swap_size, rblock + right, rblock, cx);
        } else if (unbalanced && rblock <= swap_size) {
            partial_forward_merge(array + lblock + left, swap, rblock + right, rblock, cx);
        } else {
            rotate_merge_block(array + lblock + left, swap, swap_size, rblock, right, cx);
        }
    }
}

static void rotate_merge(elem *array, elem *swap, size_t swap_size, size_t nmemb, size_t block,
                         const sctx cx[static 1]) {
    elem *pta, *pte;

    pte = array + nmemb;

    if (nmemb <= block * 2 && nmemb - block <= swap_size) {
        partial_backward_merge(array, swap, swap_size, nmemb, block, cx);

        return;
    }

    while (block < nmemb) {
        for (pta = array; pta + block < pte; pta += block * 2) {
            if (pta + block * 2 < pte) {
                rotate_merge_block(pta, swap, swap_size, block, block, cx);

                continue;
            }
            rotate_merge_block(pta, swap, swap_size, block, pte - pta - block, cx);

            break;
        }
        block *= 2;
    }
}

static void quadsort(elem *array, size_t nmemb, const sctx cx[static 1]) {
    elem *pta = array;

    if (nmemb < 32) {
        alignas(sizeof(elem)) elem swap[32];

        tail_swap(pta, swap, nmemb, cx);
    } else if (quad_swap(pta, nmemb, cx) == 0) {
        size_t block, swap_size = nmemb;

        if (nmemb > 4194304)
            for (swap_size = 4194304; swap_size * 8 <= nmemb; swap_size *= 4) {}

        elem *swap = malloc(swap_size * sizeof *swap);

        if (!swap) {
            alignas(sizeof(elem)) elem stack[512];

            block = quad_merge(pta, stack, 512, nmemb, 32, cx);

            rotate_merge(pta, stack, 512, nmemb, block, cx);

            return;
        }
        block = quad_merge(pta, swap, swap_size, nmemb, 32, cx);

        rotate_merge(pta, swap, swap_size, nmemb, block, cx);

        free(swap);
    }
}

static void quadsort_swap(elem *array, elem *swap, size_t swap_size, size_t nmemb, const sctx cx[static 1]) {
    elem *pta = array;
    elem *pts = swap;

    if (nmemb <= 96) {
        tail_swap(pta, pts, nmemb, cx);
    } else if (quad_swap(pta, nmemb, cx) == 0) {
        size_t block = quad_merge(pta, pts, swap_size, nmemb, 32, cx);

        rotate_merge(pta, pts, swap_size, nmemb, block, cx);
    }
}

static void flux_partition(elem *array, elem *swap, elem *ptx, elem *ptp, size_t nmemb, const sctx cx[static 1]);

// Determine whether to use mergesort or quicksort

static void flux_analyze(elem *array, elem *swap, size_t swap_size, size_t nmemb, const sctx cx[static 1]) {
    unsigned char loop, asum, bsum, csum, dsum;
    unsigned int astreaks, bstreaks, cstreaks, dstreaks;
    size_t quad1, quad2, quad3, quad4, half1, half2;
    size_t cnt, abalance, bbalance, cbalance, dbalance;
    elem *pta, *ptb, *ptc, *ptd;

    half1 = nmemb / 2;
    quad1 = half1 / 2;
    quad2 = half1 - quad1;
    half2 = nmemb - half1;
    quad3 = half2 / 2;
    quad4 = half2 - quad3;

    pta = array;
    ptb = array + quad1;
    ptc = array + half1;
    ptd = array + half1 + quad3;

    astreaks = bstreaks = cstreaks = dstreaks = 0;
    abalance = bbalance = cbalance = dbalance = 0;

    if (quad1 < quad2) {
        bbalance += CMP(ptb, ptb + 1) > 0;
        ptb++;
    }
    if (quad1 < quad3) {
        cbalance += CMP(ptc, ptc + 1) > 0;
        ptc++;
    }
    if (quad1 < quad4) {
        dbalance += CMP(ptd, ptd + 1) > 0;
        ptd++;
    }

    for (cnt = nmemb; cnt > 132; cnt -= 128) {
        for (asum = bsum = csum = dsum = 0, loop = 32; loop; loop--) {
            asum += CMP(pta, pta + 1) > 0;
            pta++;
            bsum += CMP(ptb, ptb + 1) > 0;
            ptb++;
            csum += CMP(ptc, ptc + 1) > 0;
            ptc++;
            dsum += CMP(ptd, ptd + 1) > 0;
            ptd++;
        }
        abalance += asum;
        astreaks += asum = (asum == 0) | (asum == 32);
        bbalance += bsum;
        bstreaks += bsum = (bsum == 0) | (bsum == 32);
        cbalance += csum;
        cstreaks += csum = (csum == 0) | (csum == 32);
        dbalance += dsum;
        dstreaks += dsum = (dsum == 0) | (dsum == 32);

        if (cnt > 516 && asum + bsum + csum + dsum == 0) {
            abalance += 48;
            pta += 96;
            bbalance += 48;
            ptb += 96;
            cbalance += 48;
            ptc += 96;
            dbalance += 48;
            ptd += 96;
            cnt -= 384;
        }
    }

    for (; cnt > 7; cnt -= 4) {
        abalance += CMP(pta, pta + 1) > 0;
        pta++;
        bbalance += CMP(ptb, ptb + 1) > 0;
        ptb++;
        cbalance += CMP(ptc, ptc + 1) > 0;
        ptc++;
        dbalance += CMP(ptd, ptd + 1) > 0;
        ptd++;
    }

    cnt = abalance + bbalance + cbalance + dbalance;

    if (cnt == 0) {
        if (CMP(pta, pta + 1) <= 0 && CMP(ptb, ptb + 1) <= 0 && CMP(ptc, ptc + 1) <= 0) { return; }
    }

    asum = quad1 - abalance == 1;
    bsum = quad2 - bbalance == 1;
    csum = quad3 - cbalance == 1;
    dsum = quad4 - dbalance == 1;

    if (asum | bsum | csum | dsum) {
        unsigned char span1 = (asum && bsum) * (CMP(pta, pta + 1) > 0);
        unsigned char span2 = (bsum && csum) * (CMP(ptb, ptb + 1) > 0);
        unsigned char span3 = (csum && dsum) * (CMP(ptc, ptc + 1) > 0);

        switch (span1 | span2 * 2 | span3 * 4) {
            case 0: break;
            case 1:
                quad_reversal(array, ptb);
                abalance = bbalance = 0;
                break;
            case 2:
                quad_reversal(pta + 1, ptc);
                bbalance = cbalance = 0;
                break;
            case 3:
                quad_reversal(array, ptc);
                abalance = bbalance = cbalance = 0;
                break;
            case 4:
                quad_reversal(ptb + 1, ptd);
                cbalance = dbalance = 0;
                break;
            case 5:
                quad_reversal(array, ptb);
                quad_reversal(ptb + 1, ptd);
                abalance = bbalance = cbalance = dbalance = 0;
                break;
            case 6:
                quad_reversal(pta + 1, ptd);
                bbalance = cbalance = dbalance = 0;
                break;
            case 7: quad_reversal(array, ptd); return;
        }
        if (asum && abalance) {
            quad_reversal(array, pta);
            abalance = 0;
        }
        if (bsum && bbalance) {
            quad_reversal(pta + 1, ptb);
            bbalance = 0;
        }
        if (csum && cbalance) {
            quad_reversal(ptb + 1, ptc);
            cbalance = 0;
        }
        if (dsum && dbalance) {
            quad_reversal(ptc + 1, ptd);
            dbalance = 0;
        }
    }

    cnt = nmemb / 512; // switch to quadsort if at least 25% ordered
    asum = astreaks > cnt;
    bsum = bstreaks > cnt;
    csum = cstreaks > cnt;
    dsum = dstreaks > cnt;

    if (quad1 > QUAD_CACHE) { asum = bsum = csum = dsum = 1; }

    switch (asum + bsum * 2 + csum * 4 + dsum * 8) {
        case 0: flux_partition(array, swap, array, swap + nmemb, nmemb, cx); return;
        case 1:
            if (abalance) quadsort_swap(array, swap, swap_size, quad1, cx);
            flux_partition(pta + 1, swap, pta + 1, swap + quad2 + half2, quad2 + half2, cx);
            break;
        case 2:
            flux_partition(array, swap, array, swap + quad1, quad1, cx);
            if (bbalance) quadsort_swap(pta + 1, swap, swap_size, quad2, cx);
            flux_partition(ptb + 1, swap, ptb + 1, swap + half2, half2, cx);
            break;
        case 3:
            if (abalance) quadsort_swap(array, swap, swap_size, quad1, cx);
            if (bbalance) quadsort_swap(pta + 1, swap, swap_size, quad2, cx);
            flux_partition(ptb + 1, swap, ptb + 1, swap + half2, half2, cx);
            break;
        case 4:
            flux_partition(array, swap, array, swap + half1, half1, cx);
            if (cbalance) quadsort_swap(ptb + 1, swap, swap_size, quad3, cx);
            flux_partition(ptc + 1, swap, ptc + 1, swap + quad4, quad4, cx);
            break;
        case 8:
            flux_partition(array, swap, array, swap + half1 + quad3, half1 + quad3, cx);
            if (dbalance) quadsort_swap(ptc + 1, swap, swap_size, quad4, cx);
            break;
        case 9:
            if (abalance) quadsort_swap(array, swap, swap_size, quad1, cx);
            flux_partition(pta + 1, swap, pta + 1, swap + quad2 + quad3, quad2 + quad3, cx);
            if (dbalance) quadsort_swap(ptc + 1, swap, swap_size, quad4, cx);
            break;
        case 12:
            flux_partition(array, swap, array, swap + half1, half1, cx);
            if (cbalance) quadsort_swap(ptb + 1, swap, swap_size, quad3, cx);
            if (dbalance) quadsort_swap(ptc + 1, swap, swap_size, quad4, cx);
            break;
        case 5:
        case 6:
        case 7:
        case 10:
        case 11:
        case 13:
        case 14:
        case 15:
            if (asum) {
                if (abalance) quadsort_swap(array, swap, swap_size, quad1, cx);
            } else
                flux_partition(array, swap, array, swap + quad1, quad1, cx);
            if (bsum) {
                if (bbalance) quadsort_swap(pta + 1, swap, swap_size, quad2, cx);
            } else
                flux_partition(pta + 1, swap, pta + 1, swap + quad2, quad2, cx);
            if (csum) {
                if (cbalance) quadsort_swap(ptb + 1, swap, swap_size, quad3, cx);
            } else
                flux_partition(ptb + 1, swap, ptb + 1, swap + quad3, quad3, cx);
            if (dsum) {
                if (dbalance) quadsort_swap(ptc + 1, swap, swap_size, quad4, cx);
            } else
                flux_partition(ptc + 1, swap, ptc + 1, swap + quad4, quad4, cx);
            break;
    }

    if (CMP(pta, pta + 1) <= 0) {
        if (CMP(ptc, ptc + 1) <= 0) {
            if (CMP(ptb, ptb + 1) <= 0) { return; }
            memcpy(swap, array, nmemb * sizeof(elem));
        } else {
            cross_merge(swap + half1, array + half1, quad3, quad4, cx);
            memcpy(swap, array, half1 * sizeof(elem));
        }
    } else {
        if (CMP(ptc, ptc + 1) <= 0) {
            memcpy(swap + half1, array + half1, half2 * sizeof(elem));
            cross_merge(swap, array, quad1, quad2, cx);
        } else {
            cross_merge(swap + half1, ptb + 1, quad3, quad4, cx);
            cross_merge(swap, array, quad1, quad2, cx);
        }
    }
    cross_merge(array, swap, half1, half2, cx);
}

// The next 4 functions are used for pivot selection

static elem binary_median(elem *pta, elem *ptb, size_t len, const sctx cx[static 1]) {
    while (len /= 2) {
        if (CMP(pta + len, ptb + len) <= 0)
            pta += len;
        else
            ptb += len;
    }
    return CMP(pta, ptb) > 0 ? *pta : *ptb;
}

static void trim_four(elem *pta, const sctx cx[static 1]) {
    elem swap;
    size_t x;

    x = CMP(pta, pta + 1) > 0;
    swap = pta[!x];
    pta[0] = pta[x];
    pta[1] = swap;
    pta += 2;
    x = CMP(pta, pta + 1) > 0;
    swap = pta[!x];
    pta[0] = pta[x];
    pta[1] = swap;
    pta -= 2;

    x = (CMP(pta, pta + 2) <= 0) * 2;
    pta[2] = pta[x];
    pta++;
    x = (CMP(pta, pta + 2) > 0) * 2;
    pta[0] = pta[x];
}

static elem median_of_nine(elem *array, size_t nmemb, const sctx cx[static 1]) {
    elem *pta;
    alignas(sizeof(elem)) elem swap[9];
    size_t x, y, z;

    z = nmemb / 9;

    pta = array;

    for (x = 0; x < 9; x++) {
        swap[x] = *pta;

        pta += z;
    }

    trim_four(swap, cx);
    trim_four(swap + 4, cx);

    swap[0] = swap[5];
    swap[3] = swap[8];

    trim_four(swap, cx);

    swap[0] = swap[6];

    x = CMP(swap + 0, swap + 1) > 0;
    y = CMP(swap + 0, swap + 2) > 0;
    z = CMP(swap + 1, swap + 2) > 0;

    return swap[(x == y) + (y ^ z)];
}

static elem median_of_cbrt(elem *array, elem *swap, elem *ptx, size_t nmemb, bool generic[static 1],
                           const sctx cx[static 1]) {
    elem *pta, *pts;
    size_t cnt, div, cbrt;

    for (cbrt = 32; nmemb > cbrt * cbrt * cbrt; cbrt *= 2) {}

    div = nmemb / cbrt;

    pta = ptx + (uintptr_t)&div / 16 % div;   // the stack address: a seed that differs between runs
    pts = ptx == array ? swap : array;

    for (cnt = 0; cnt < cbrt; cnt++) {
        pts[cnt] = *pta;

        pta += div;
    }
    cbrt /= 2;

    quadsort_swap(pts, pts + cbrt * 2, cbrt, cbrt, cx);
    quadsort_swap(pts + cbrt, pts + cbrt * 2, cbrt, cbrt, cx);

    bool g1 = CMP(pts + cbrt * 2 - 1, pts) <= 0, g2 = CMP(pts + cbrt - 1, pts) <= 0;
    *generic = g1 && g2;

    return binary_median(pts, pts + cbrt, cbrt, cx);
}

// As per suggestion by Marshall Lochbaum to improve generic data handling by mimicking dual-pivot quicksort

static void flux_reverse_partition(elem *array, elem *swap, elem *ptx, elem *piv, size_t nmemb,
                                   const sctx cx[static 1]) {
    size_t a_size, s_size;

#if !defined __clang__
    {
        size_t cnt, m, val;
        elem *pts = swap;

        for (m = 0, cnt = nmemb / 8; cnt; cnt--) {
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
        }

        for (cnt = nmemb % 8; cnt; cnt--) {
            val = CMP(piv, ptx) > 0;
            pts[-m] = array[m] = *ptx++;
            m += val;
            pts++;
        }
        a_size = m;
        s_size = nmemb - a_size;
    }
#else
    {
        size_t cnt;
        elem *tmp, *pta = array, *pts = swap;

        for (cnt = nmemb / 8; cnt; cnt--) {
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
        }

        for (cnt = nmemb % 8; cnt; cnt--) {
            tmp = CMP(piv, ptx) > 0 ? pta++ : pts++;
            *tmp = *ptx++;
        }
        a_size = pta - array;
        s_size = pts - swap;
    }
#endif
    memcpy(array + a_size, swap, s_size * sizeof(elem));

    if (s_size <= a_size / 16 || a_size <= FLUX_OUT) {
        quadsort_swap(array, swap, a_size, a_size, cx);
        return;
    }
    flux_partition(array, swap, array, piv, a_size, cx);
}

static size_t flux_default_partition(elem *array, elem *swap, elem *ptx, elem *piv, size_t nmemb,
                                     const sctx cx[static 1]) {
    size_t run = 0, a = 0, m = 0;

#if !defined __clang__
    size_t val;

    for (a = 8; a <= nmemb; a += 8) {
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;

        if (m == a) run = a;
    }

    for (a = nmemb % 8; a; a--) {
        val = CMP(ptx, piv) <= 0;
        swap[-m] = array[m] = *ptx++;
        m += val;
        swap++;
    }
    swap -= nmemb;
#else
    elem *tmp, *pta = array, *pts = swap;

    for (a = 8; a <= nmemb; a += 8) {
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;

        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;

        if (pta == array || pts == swap) run = a;
    }

    for (a = nmemb % 8; a; a--) {
        tmp = CMP(ptx, piv) <= 0 ? pta++ : pts++;
        *tmp = *ptx++;
    }
    m = pta - array;
#endif

    if (run <= nmemb / 4) { return m; }

    if (m == nmemb) { return m; }

    a = nmemb - m;

    memcpy(array + m, swap, a * sizeof(elem));

    quadsort_swap(array + m, swap, a, a, cx);
    quadsort_swap(array, swap, m, m, cx);

    return 0;
}

static void flux_partition(elem *array, elem *swap, elem *ptx, elem *piv, size_t nmemb, const sctx cx[static 1]) {
    size_t a_size = 0, s_size;
    bool generic = false;

    for (;;) {
        --piv;

        if (nmemb <= 2048) {
            *piv = median_of_nine(ptx, nmemb, cx);
        } else {
            *piv = median_of_cbrt(array, swap, ptx, nmemb, &generic, cx);

            if (generic) {
                if (ptx == swap) { memcpy(array, swap, nmemb * sizeof(elem)); }
                quadsort_swap(array, swap, nmemb, nmemb, cx);
                return;
            }
        }

        if (a_size && CMP(piv + 1, piv) <= 0) {
            flux_reverse_partition(array, swap, array, piv, nmemb, cx);
            return;
        }
        a_size = flux_default_partition(array, swap, ptx, piv, nmemb, cx);
        s_size = nmemb - a_size;

        if (a_size <= s_size / 32 || s_size <= FLUX_OUT) {
            if (a_size == 0) { return; }
            if (s_size == 0) {
                flux_reverse_partition(array, swap, array, piv, a_size, cx);
                return;
            }
            memcpy(array + a_size, swap, s_size * sizeof(elem));
            quadsort_swap(array + a_size, swap, s_size, s_size, cx);
        } else {
            flux_partition(array + a_size, swap, swap, piv, s_size, cx);
        }

        if (s_size <= a_size / 32 || a_size <= FLUX_OUT) {
            if (a_size <= FLUX_OUT) {
                quadsort_swap(array, swap, a_size, a_size, cx);
            } else {
                flux_reverse_partition(array, swap, array, piv, a_size, cx);
            }
            return;
        }
        nmemb = a_size;
        ptx = array;
    }
}

static void fluxsort(elem *array, size_t nmemb, const sctx cx[static 1]) {
    if (nmemb <= 132) {
        quadsort(array, nmemb, cx);
    } else {
        elem *pta = array;
        elem *swap = malloc(nmemb * sizeof *swap);

        if (!swap) {
            quadsort(array, nmemb, cx);
            return;
        }
        flux_analyze(pta, swap, nmemb, nmemb, cx);

        free(swap);
    }
}

bool sort_stable(void *v, size_t n, size_t size, sort_cmp *cmp) {
    if (n < 2) return true;
    /* Tiny record arrays: fluxsort's offset sort + permute pass loses to insertion here. An element
     * already in place costs one comparison and no copies (the usual case on re-sorts). */
    if (n <= 16 && size <= 64 && size != sizeof(elem)) {
        alignas(16) unsigned char tmp[64];
        unsigned char *b = v;
        for (size_t i = 1; i < n; i++) {
            if (cmp(b + (i - 1) * size, b + i * size) <= 0) continue;
            memcpy(tmp, b + i * size, size);
            size_t j = i - 1;
            while (j && cmp(b + (j - 1) * size, tmp) > 0) j--;
            memmove(b + (j + 1) * size, b + j * size, (i - j) * size);
            memcpy(b + j * size, tmp, size);
        }
        return true;
    }
    if (size == sizeof(elem)) {
        fluxsort(v, n, &(sctx){ .f = cmp });
        return true;
    }
    constexpr size_t NSTK = 64;
    constexpr size_t TSTK = 256;
    alignas(sizeof(elem)) elem ostk[NSTK];
    unsigned char tstk[TSTK];
    [[gnu::cleanup(freep)]] unsigned char *heap = nullptr;
    elem *off = ostk;
    unsigned char *tmp = tstk;
    if (n > NSTK || size > TSTK) {
        heap = malloc(n * sizeof *off + size);
        if (!heap) return false;
        off = (elem *)heap;
        tmp = heap + n * sizeof *off;
    }
    unsigned char *b = v;
    for (size_t i = 0; i < n; i++) off[i] = i * size;
    fluxsort(off, n, &(sctx){ .f = cmp, .base = b });
    // Slot j takes the element at off[j]: walk each cycle once, marking a placed slot with its own offset.
    for (size_t i = 0; i < n; i++) {
        if (off[i] == i * size) continue;
        memcpy(tmp, b + i * size, size);
        size_t j = i;
        for (size_t k; (k = (size_t)off[j]) != i * size; j = k / size) {
            // A comparison that is not a total order can duplicate an offset: the walk would spin on a placed slot.
            assert(k != j * size);
            memcpy(b + j * size, b + k, size);
            off[j] = j * size;
        }
        memcpy(b + j * size, tmp, size);
        off[j] = j * size;
    }
    return true;
}

int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}
int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}
int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
int key_idx_cmp(const void *a, const void *b) {
    const KeyIdx *x = a, *y = b;
    return (x->key > y->key) - (x->key < y->key);
}
