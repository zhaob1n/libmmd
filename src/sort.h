// sort.h — the library's sort (sort.c): stable, comparisons as for qsort.
#ifndef MMD_SORT_H
#define MMD_SORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int sort_cmp(const void *a, const void *b);

// Sort the n elements of `size` bytes at v, stable: equal elements keep their order. cmp must be a total
// order: with any other, the branchless merges lose and duplicate elements and read outside the arrays.
// 8-byte elements sort in place and cannot fail (without memory the merges run in place). Other sizes sort
// their offsets and need n * 8 + size bytes of scratch past 64 elements or 256-byte elements: false, v
// unchanged, when that cannot be allocated — callers should return MMD_ERR_NOMEM.
[[nodiscard]] bool sort_stable(void *v, size_t n, size_t size, sort_cmp *cmp);

// Comparisons of the plain keys sorted in more than one place.
int cmp_u32(const void *a, const void *b);
int cmp_u64(const void *a, const void *b);
int cmp_double(const void *a, const void *b); // no NaN
// {key, index} records for sorting indices by a key held elsewhere: ascending by key,
// stable: equal keys keep their input order; no NaN (as cmp_double)
typedef struct KeyIdx { double key; uint32_t idx; } KeyIdx;
int key_idx_cmp(const void *a, const void *b);

#endif // MMD_SORT_H
