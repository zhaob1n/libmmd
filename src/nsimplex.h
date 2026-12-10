#ifndef MMD_NSIMPLEX_H
#define MMD_NSIMPLEX_H
#include "base.h"
/* rank[] must hold a feasible initial ranking (e.g. longest path). Edges with valid[e]==0 are ignored.
 * Precondition: no valid edge touches a hidden node -- hidden[] only keeps hidden nodes out of the
 * components/roots, and ordering arrays are uninitialised for them, so callers must clear valid there. */
[[nodiscard]] bool network_simplex(Arena A[restrict static 1], size_t N, size_t E, const int32_t *restrict eu, const int32_t *restrict ev,
                                   const int32_t *restrict minlen, const uint8_t *restrict valid, const uint8_t *restrict hidden,
                                   int32_t *restrict rank, size_t max_iter);
/* minimum feedback arc set (Eades greedy): rev[e]=1 for edges to reverse */
[[nodiscard]] bool greedy_fas(Arena A[restrict static 1], size_t N, size_t E, const int32_t *restrict ef,
                              const int32_t *restrict et, const uint8_t *restrict valid, const uint8_t *restrict hidden,
                              uint8_t *restrict rev);
#endif
