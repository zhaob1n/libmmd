/* swimlane-beta: mermaid's "layout-variant" of flowchart. Parsing, node sizing and drawing are the
 * flowchart's; this file only replaces the layout: top-level subgraphs become full-width lanes
 * (rows for LR/RL, columns for TB/BT) with a rotated title band, nodes sit in rank columns where only
 * intra-lane edges advance the rank (cross-lane edges may stay in the same column, as in mermaid),
 * and edges are routed orthogonally. */
#define _GNU_SOURCE
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "diagrams.h"
#include "sort.h"
#include "graph.h"

constexpr double SW_TITLE = 32; /* drawn title rect (layout band is 36) */

/* cost of an orthogonal route Q (n points, (main, cross) space): segments through other nodes or running along
 * an already routed edge segment */
static bool boxy(const Graph g[static 1], int32_t v) {
    Shape s = g->nshape ? g->nshape[v] : SH_RECT;
    return s == SH_RECT || s == SH_ROUND || s == SH_SUBROUTINE;
}

/* how far the outline reaches at fraction r (0 centre, 1 edge) across a side, for legs offset off-centre */
static double reach(const Graph g[static 1], int32_t v, double r) {
    Shape s = g->nshape ? g->nshape[v] : SH_RECT;
    r = fmin(fabs(r), 1);
    if (s == SH_RHOMBUS) return 1 - r;
    if (s == SH_CIRCLE || s == SH_DCIRCLE) return sqrt(1 - r * r);
    return 1;
}

static double route_cost(const Graph g[static 1], bool horiz, int32_t f, int32_t t, size_t ecur, uint32_t n, const double Q[static 2 * n]) {
    double c = 0;
    for (uint32_t k = 0; k + 1 < n; k++) {
        double u0 = fmin(Q[2 * k], Q[2 * k + 2]), u1 = fmax(Q[2 * k], Q[2 * k + 2]);
        double w0 = fmin(Q[2 * k + 1], Q[2 * k + 3]), w1 = fmax(Q[2 * k + 1], Q[2 * k + 3]);
        for (size_t v = 0; v < g->nn; v++) {
            if ((int32_t)v == f || (int32_t)v == t || g->nw[v] <= 0 || (g->nflags && (g->nflags[v] & NF_HIDDEN))) continue;
            double nu = horiz ? g->nx[v] : g->ny[v], nw = horiz ? g->ny[v] : g->nx[v];
            double hm = (horiz ? g->nw[v] : g->nh[v]) / 2 + 2, hc = (horiz ? g->nh[v] : g->nw[v]) / 2 + 2;
            if (u1 > nu - hm && u0 < nu + hm && w1 > nw - hc && w0 < nw + hc) c += 100;
        }
        for (size_t e = 0; e < g->ne; e++) {
            if (e == ecur || !g->eptn[e]) continue;
            const double *R = g->pts.v + g->eptoff[e];
            for (uint32_t j = 0; j + 1 < g->eptn[e]; j++) {
                double ru0 = horiz ? R[2 * j] : R[2 * j + 1], rw0 = horiz ? R[2 * j + 1] : R[2 * j];
                double ru1 = horiz ? R[2 * j + 2] : R[2 * j + 3], rw1 = horiz ? R[2 * j + 3] : R[2 * j + 2];
                bool hz = fabs(rw0 - rw1) < 0.5, mine_hz = w1 - w0 < 0.5;
                if (hz && mine_hz && fabs(rw0 - w0) < 12 && fmax(ru0, ru1) > u0 + 1 && fmin(ru0, ru1) < u1 - 1) c += 50;
                /* perpendicular crossing of another edge (strictly inside both segments) */
                if (hz != mine_hz) {
                    double a0 = hz ? fmin(ru0, ru1) : fmin(rw0, rw1), a1 = hz ? fmax(ru0, ru1) : fmax(rw0, rw1), aw = hz ? rw0 : ru0;
                    if (mine_hz ? (aw > u0 + 1 && aw < u1 - 1 && w0 > fmin(rw0, rw1) + 1 && w0 < fmax(rw0, rw1) - 1)
                                : (aw > w0 + 1 && aw < w1 - 1 && u0 > a0 + 1 && u0 < a1 - 1)) c += 15;
                }
                if (!hz && !mine_hz && fabs(ru0 - u0) < 12 && fmax(rw0, rw1) > w0 + 1 && fmin(rw0, rw1) < w1 - 1) c += 50;
            }
        }
    }
    return c;
}

static int32_t top_lane(const Graph g[static 1], int32_t s) {
    while (s != NONE && g->sparent[s] != NONE) s = g->sparent[s];
    return s;
}

/* mermaid's String.localeCompare, approximated: case-insensitive first, then lower before upper
 * at the first position where the case differs, then the index itself. Records carry the key:
 * sort_stable's comparator takes no context argument. */
typedef struct IdxKey { Str key; int32_t idx; } IdxKey;
static int idx_key_cmp(const void *x, const void *y) {
    const IdxKey *a = x, *b = y;
    size_t n = a->key.n < b->key.n ? a->key.n : b->key.n;
    for (size_t i = 0; i < n; i++) {
        int lo = ascii_lower(a->key.p[i]), hi = ascii_lower(b->key.p[i]);
        if (lo != hi) return lo - hi;
    }
    if (a->key.n != b->key.n) return a->key.n < b->key.n ? -1 : 1;
    for (size_t i = 0; i < n; i++)
        if (a->key.p[i] != b->key.p[i]) return (unsigned)(a->key.p[i] - 'a') < 26u ? -1 : 1;
    return (a->idx > b->idx) - (a->idx < b->idx);
}
[[nodiscard]] static bool sort_idx(Arena a[static 1], size_t n, int32_t v[static n], const Str *keys) { /* n >= 1 */
    if (n == 1) return true;
    IdxKey *rec = ANEW(a, IdxKey, n);
    if (!rec) return false;
    for (size_t i = 0; i < n; i++) rec[i] = (IdxKey){keys[v[i]], v[i]};
    if (!sort_stable(rec, n, sizeof *rec, idx_key_cmp)) return false;
    for (size_t i = 0; i < n; i++) v[i] = rec[i].idx;
    return true;
}

mmd_status swim_layout(Graph *g, Str *keep[static 1]) {
    Arena *a = g->arena;
    size_t nn = g->nn, ns = g->ns, ne = g->ne;
    bool horiz = g->dir == DIR_LR || g->dir == DIR_RL; /* lanes are rows */
    size_t cap = nn + ne + 1;
    /* layout items: visible nodes plus one node per labelled edge (mermaid's edge-label nodes) */
    int32_t *lix = ANEW(a, int32_t, ns + 1), *inode = ANEW(a, int32_t, cap), *iof = ANEW(a, int32_t, nn + 1);
    int32_t *ilane = ANEW(a, int32_t, cap), *rank = ANEW(a, int32_t, cap), *base = ANEW(a, int32_t, cap);
    int32_t *es = ANEW(a, int32_t, 2 * ne + 1), *ed = ANEW(a, int32_t, 2 * ne + 1);
    double *iw = ANEW(a, double, cap), *ih = ANEW(a, double, cap), *ix = ANEW(a, double, cap), *iy = ANEW(a, double, cap);
    Str *ikey = ANEW(a, Str, cap);
    if (!lix || !inode || !iof || !ilane || !rank || !base || !es || !ed || !iw || !ih || !ix || !iy || !ikey) return MMD_ERR_NOMEM;
    int32_t nl = 0;
    for (size_t s = 0; s < ns; s++) lix[s] = g->sparent[s] == NONE ? nl++ : -1;
    size_t m = 0;
    for (size_t v = 0; v < nn; v++) {
        iof[v] = -1;
        if (g->nflags[v] & NF_HIDDEN) continue;
        int32_t t = top_lane(g, g->nparent[v]);
        iof[v] = (int32_t)m, inode[m] = (int32_t)v, ilane[m] = t == NONE ? -1 : lix[t];
        iw[m] = g->nw[v], ih[m] = g->nh[v], ikey[m] = g->nid[v], m++;
    }
    size_t me = 0;
    for (size_t e = 0; e < ne; e++) {
        int32_t f = g->efrom[e], t = g->eto[e];
        if (f < 0 || t < 0 || (size_t)f >= nn || (size_t)t >= nn || iof[f] < 0 || iof[t] < 0) continue;
        if (!g->elabel[e].n) { es[me] = iof[f], ed[me++] = iof[t]; continue; }
        int32_t lf = ilane[iof[f]], lt = ilane[iof[t]];
        inode[m] = -1, ilane[m] = lf != lt ? lt : lf, iw[m] = g->elw[e], ih[m] = g->elh[e];
        ikey[m] = STR_CAT(a, S("edge-label-"), g->nid[f], S("-"), g->nid[t], S("-"), g->eid[e].n ? g->eid[e] : S("L"));
        if (!ikey[m].p) return MMD_ERR_NOMEM;
        es[me] = iof[f], ed[me++] = (int32_t)m, es[me] = (int32_t)m, ed[me++] = iof[t], m++;
    }
    /* CSR adjacency (successors sorted by key) */
    int32_t *off = ANEW(a, int32_t, m + 2), *adj = ANEW(a, int32_t, me + 1), *aed = ANEW(a, int32_t, me + 1);
    int32_t *perm = ANEW(a, int32_t, m + 1), *pos = ANEW(a, int32_t, m + 1), *stk = ANEW(a, int32_t, m + 1), *it = ANEW(a, int32_t, m + 1);
    uint8_t *col = ANEW(a, uint8_t, m + 1);
    if (!off || !adj || !aed || !perm || !pos || !stk || !it || !col) return MMD_ERR_NOMEM;
    for (size_t i = 0; i < m; i++) perm[i] = (int32_t)i;
    if (m && !sort_idx(a, m, perm, ikey)) return MMD_ERR_NOMEM;
    for (size_t i = 0; i < m; i++) pos[perm[i]] = (int32_t)i;
    memset(off, 0, (m + 2) * sizeof *off);
    for (size_t k = 0; k < me; k++) off[es[k] + 1]++;
    for (size_t i = 0; i < m; i++) off[i + 1] += off[i];
    for (size_t i = 0; i < m; i++) it[i] = off[i];
    for (size_t k = 0; k < me; k++) aed[it[es[k]]++] = (int32_t)k;
    for (size_t i = 0; i < m; i++) /* insertion sort by destination key rank */
        for (int32_t p = off[i] + 1; p < off[i + 1]; p++)
            for (int32_t q = p; q > off[i] && pos[ed[aed[q - 1]]] > pos[ed[aed[q]]]; q--) {
                int32_t tmp = aed[q]; aed[q] = aed[q - 1], aed[q - 1] = tmp;
            }
    /* removeCycles_DFS: reverse edges closing a cycle */
    memset(col, 0, m + 1);
    for (size_t r = 0; r < m; r++) {
        int32_t s0 = perm[r];
        if (col[s0]) continue;
        size_t sp = 0;
        stk[sp] = s0, it[sp++] = off[s0], col[s0] = 1;
        while (sp) {
            int32_t u = stk[sp - 1];
            if (it[sp - 1] >= off[u + 1]) { col[u] = 2, sp--; continue; }
            int32_t k = aed[it[sp - 1]++], v = ed[k];
            if (col[v] == 1) { if (v != u) ed[k] = u, es[k] = v; else es[k] = -1; }
            else if (!col[v]) stk[sp] = v, it[sp++] = off[v], col[v] = 1;
        }
    }
    /* rebuild adjacency after reversal */
    memset(off, 0, (m + 2) * sizeof *off);
    for (size_t k = 0; k < me; k++) if (es[k] >= 0) off[es[k] + 1]++;
    for (size_t i = 0; i < m; i++) off[i + 1] += off[i];
    for (size_t i = 0; i < m; i++) it[i] = off[i];
    for (size_t k = 0; k < me; k++) if (es[k] >= 0) aed[it[es[k]]++] = (int32_t)k;
    /* topological order: generations for LR/RL, a key-ordered queue otherwise; then lane-aware compact
     * layering (rank = max(pred + same-lane?1:0, next free slot of the lane)) */
    int32_t *indeg = it, *order = stk, *nextfree = ANEW(a, int32_t, (size_t)nl + 1);
    if (!nextfree) return MMD_ERR_NOMEM;
    memset(indeg, 0, (m + 1) * sizeof *indeg), memset(nextfree, 0, ((size_t)nl + 1) * sizeof *nextfree);
    memset(base, 0, m * sizeof *base);
    for (size_t k = 0; k < me; k++) if (es[k] >= 0) indeg[ed[k]]++;
    size_t no = 0, head = 0;
    for (size_t r = 0; r < m; r++) if (!indeg[perm[r]]) order[no++] = perm[r];
    while (head < no) {
        size_t gen_end = horiz ? no : head + 1, gen_start = no;
        for (; head < gen_end; head++) {
            int32_t u = order[head];
            int32_t L = base[u];
            if (ilane[u] >= 0 && nextfree[ilane[u]] > L) L = nextfree[ilane[u]];
            rank[u] = L;
            if (ilane[u] >= 0) nextfree[ilane[u]] = L + 1;
            for (int32_t p = off[u]; p < off[u + 1]; p++) {
                int32_t v = ed[aed[p]];
                int32_t w = ilane[u] >= 0 && ilane[u] == ilane[v] ? 1 : 0;
                if (L + w > base[v]) base[v] = L + w;
                if (--indeg[v] == 0) {
                    if (horiz) order[no++] = v;
                    else { /* sorted insert into the pending queue */
                        size_t q = no++;
                        while (q > head + 1 && pos[order[q - 1]] > pos[v]) order[q] = order[q - 1], q--;
                        order[q] = v;
                    }
                }
            }
        }
        if (horiz && no > gen_start && !sort_idx(a, no - gen_start, order + gen_start, ikey)) return MMD_ERR_NOMEM;
    }
    for (size_t i = no; i < m; i++) rank[i] = 0; /* unreachable (cannot happen once acyclic) */
    int32_t nr = 1;
    for (size_t i = 0; i < m; i++) if (rank[i] + 1 > nr) nr = rank[i] + 1;
    /* assignCoordinates (TB space: lanes are columns of width = widest lane slice, layers are rows) */
    size_t NL = (size_t)nl + 1; /* column 0 = loose nodes */
    size_t ncell;
    if (ckd_mul(&ncell, NL, (size_t)nr)) return MMD_ERR_NOMEM;
    double *lh = ANEW(a, double, (size_t)nr), *lw = ANEW(a, double, (size_t)nr), *ly = ANEW(a, double, (size_t)nr);
    double *slice = ANEW(a, double, ncell), *colw = ANEW(a, double, NL), *colc = ANEW(a, double, NL), *celltot = ANEW(a, double, ncell);
    int32_t *scnt = ANEW(a, int32_t, ncell);
    if (!lh || !lw || !ly || !slice || !colw || !colc || !celltot || !scnt) return MMD_ERR_NOMEM;
    memset(lh, 0, (size_t)nr * sizeof *lh), memset(lw, 0, (size_t)nr * sizeof *lw);
    memset(slice, 0, ncell * sizeof *slice), memset(colw, 0, NL * sizeof *colw);
    memset(scnt, 0, ncell * sizeof *scnt);
    double ng = g->node_sep, lg = g->rank_sep;
    for (size_t i = 0; i < m; i++) {
        size_t c = (size_t)(ilane[i] + 1) * (size_t)nr + (size_t)rank[i];
        lh[rank[i]] = fmax(lh[rank[i]], ih[i]), lw[rank[i]] = fmax(lw[rank[i]], iw[i]);
        double le = horiz ? ih[i] : iw[i]; /* lane-axis extent: ih in LR/RL, where lanes become rows */
        slice[c] += le + (scnt[c]++ ? ng : 0);
    }
    for (size_t c = 0; c < NL; c++)
        for (int32_t r = 0; r < nr; r++) colw[c] = fmax(colw[c], slice[c * (size_t)nr + (size_t)r]);
    double cur = 0;
    for (size_t c = 0; c < NL; c++) {
        if (colw[c] <= 0 && c == 0) { colc[c] = 0; continue; }
        colc[c] = cur + colw[c] / 2, cur += colw[c] + 2 * ng;
    }
    double yo = 0;
    for (int32_t r = 0; r < nr; r++) {
        ly[r] = yo + lh[r] / 2;
        double extra = 0;
        if (horiz && r + 1 < nr) extra = fmax(0, (lw[r] + lw[r + 1]) / 2 - (lh[r] + lh[r + 1]) / 2 - lg);
        yo += lh[r] + lg + extra;
    }
    memcpy(celltot, slice, ncell * sizeof *slice); /* per-cell totals, already summed above */
    memset(slice, 0, ncell * sizeof *slice);
    for (size_t k = 0; k < no; k++) { /* spread a lane slice around the lane centre, in layering order */
        int32_t i = order[k];
        size_t c = (size_t)(ilane[i] + 1) * (size_t)nr + (size_t)rank[i];
        double le = horiz ? ih[i] : iw[i];
        ix[i] = colc[ilane[i] + 1] - celltot[c] / 2 + slice[c] + le / 2, slice[c] += le + ng;
        iy[i] = ly[rank[i]];
    }
    /* LR: rotate (layers -> x, scaled by the average aspect ratio; lanes -> y) */
    double sc = 1;
    if (horiz && m) {
        double tw = 0, th = 0;
        for (size_t i = 0; i < m; i++) tw += iw[i], th += ih[i];
        if (th > 0) sc = fmax(1, tw / th);
    }
    double *ext_lo = ANEW(a, double, NL), *ext_hi = ANEW(a, double, NL);
    if (!ext_lo || !ext_hi) return MMD_ERR_NOMEM;
    double flo0 = INFINITY, fhi0 = -INFINITY;
    for (size_t c = 0; c < NL; c++) ext_lo[c] = INFINITY, ext_hi[c] = -INFINITY;
    for (size_t i = 0; i < m; i++) {
        double u = iy[i] * sc, w = ix[i]; /* u = flow axis, w = lane axis */
        if (g->dir == DIR_RL || g->dir == DIR_BT) u = -u;
        ix[i] = u, iy[i] = w;
        double fm = (horiz ? iw[i] : ih[i]) / 2, cm = (horiz ? ih[i] : iw[i]) / 2;
        flo0 = fmin(flo0, u - fm), fhi0 = fmax(fhi0, u + fm);
        size_t c = (size_t)(ilane[i] + 1);
        ext_lo[c] = fmin(ext_lo[c], w - cm), ext_hi[c] = fmax(ext_hi[c], w + cm);
    }
    if (!m) flo0 = 0, fhi0 = 0;
    /* lane bands: boundaries halfway between neighbouring lanes' content, outer margin 36; along the
     * flow axis a 36px title band + 10px body margin */
    constexpr double SW_BAND = 36;
    constexpr double SW_MARG = 10;
    double *b0 = ANEW(a, double, NL), *b1 = ANEW(a, double, NL);
    if (!b0 || !b1) return MMD_ERR_NOMEM;
    double prev_hi = NAN, minc = INFINITY;
    int32_t prev = -1;
    for (size_t c = 1; c < NL; c++) {
        if (ext_lo[c] > ext_hi[c]) { /* empty lane */
            double at = isnan(prev_hi) ? (ext_hi[0] > ext_lo[0] ? ext_hi[0] : 0) + SW_BAND : prev_hi + SW_BAND;
            ext_lo[c] = at, ext_hi[c] = at;
        }
        if (prev < 0) b0[c] = ext_lo[c] - SW_BAND;
        else b0[c] = b1[prev] = (prev_hi + ext_lo[c]) / 2;
        prev_hi = ext_hi[c], prev = (int32_t)c;
    }
    if (prev >= 0) b1[prev] = prev_hi + SW_BAND;
    double flo = flo0 - SW_MARG - SW_BAND, fhi = fhi0 + SW_MARG;
    for (size_t c = 1; c < NL; c++) minc = fmin(minc, b0[c]);
    if (ext_hi[0] >= ext_lo[0]) minc = fmin(minc, ext_lo[0]);
    if (!isfinite(minc)) minc = 0;
    for (size_t i = 0; i < m; i++) {
        double u = ix[i] - flo, w = iy[i] - minc;
        if (inode[i] < 0) continue;
        if (horiz) g->nx[inode[i]] = u, g->ny[inode[i]] = w;
        else g->nx[inode[i]] = w, g->ny[inode[i]] = u;
    }
    double mainlen = fhi - flo;
    for (size_t s = 0; s < ns; s++) {
        if (lix[s] < 0) { g->sw[s] = 0, g->sh[s] = 0; continue; }
        size_t c = (size_t)lix[s] + 1;
        double c0 = b0[c] - minc, c1 = b1[c] - minc;
        if (horiz) g->sx[s] = 0, g->sy[s] = c0, g->sw[s] = mainlen, g->sh[s] = c1 - c0;
        else g->sx[s] = c0, g->sy[s] = 0, g->sw[s] = c1 - c0, g->sh[s] = mainlen;
        if (g->stx) g->stx[s] = g->sx[s] + g->sw[s] / 2;
    }
    /* orthogonal edges, in (main, cross) space then mapped */
    g->curve = CURVE_LINEAR;
    /* each edge owns a fixed 5-point slot so later rounds can re-route it against all the others */
    for (size_t e = 0; e < g->ne; e++) {
        g->eptn[e] = 0, g->eptoff[e] = (uint32_t)g->pts.n;
        for (int k = 0; k < 10; k++) if (!VEC_PUSH(a, &g->pts, 0.0)) return MMD_ERR_NOMEM;
    }
    /* an edge to a lane id: route it to that lane's box, as if the hidden ref node were the box */
    double *bsave = ANEW(a, double, 4 * nn + 1);
    uint8_t *isbox = ANEW(a, uint8_t, nn + 1);
    if (!bsave || !isbox) return MMD_ERR_NOMEM;
    memset(isbox, 0, nn);
    for (size_t v = 0; v < nn; v++) {
        if (!(g->nflags[v] & NF_HIDDEN)) continue;
        int32_t s = graph_find_sg(g, g->nid[v]);
        if (s < 0 || g->sw[s] <= 0) continue;
        bsave[4 * v] = g->nx[v], bsave[4 * v + 1] = g->ny[v], bsave[4 * v + 2] = g->nw[v], bsave[4 * v + 3] = g->nh[v];
        g->nx[v] = g->sx[s] + g->sw[s] / 2, g->ny[v] = g->sy[s] + g->sh[s] / 2, g->nw[v] = g->sw[s], g->nh[v] = g->sh[s];
        isbox[v] = 1;
    }
    for (size_t pe = 0; pe < 4 * g->ne; pe++) { /* round 0: straight, 1: L, 2-3: refine all */
        size_t e = pe % g->ne, round = pe / g->ne;
        int32_t f = g->efrom[e], t = g->eto[e];
        if (f == t || f < 0 || t < 0 || (size_t)f >= nn || (size_t)t >= nn) continue;
        if (((g->nflags[f] & NF_HIDDEN) && !isbox[f]) || ((g->nflags[t] & NF_HIDDEN) && !isbox[t])) continue;
        double fu = horiz ? g->nx[f] : g->ny[f], fw = horiz ? g->ny[f] : g->nx[f];
        double tu = horiz ? g->nx[t] : g->ny[t], tw = horiz ? g->ny[t] : g->nx[t];
        double fm = (horiz ? g->nw[f] : g->nh[f]) / 2, fc = (horiz ? g->nh[f] : g->nw[f]) / 2;
        double tm = (horiz ? g->nw[t] : g->nh[t]) / 2, tc = (horiz ? g->nh[t] : g->nw[t]) / 2;
        bool straight = fabs(fw - tw) < 0.5 || fabs(fu - tu) < 2;
        if ((round == 0 && !straight) || (round == 1 && straight)) continue;
        double best[10], bc = INFINITY, sc = INFINITY; /* sc: cost of the straight same-rank line */
        uint32_t bn = 0;
        double C[10];
        /* offsets of the attachment legs, so parallel routes don't share a line */
        static constexpr double OFF[] = {0, 6, -6, 10, -10, 20, -20};
        for (size_t oi = 0; oi < countof(OFF); oi++)
            for (size_t oj = 0; oj < countof(OFF); oj++) {
                bool detour = fabs(fw - tw) < 0.5;
                if (detour ? false : ((oi && !boxy(g, f) && g->nshape[f] != SH_RHOMBUS) || (oj && !boxy(g, t) && g->nshape[t] != SH_RHOMBUS))) continue;
                double o1 = OFF[oi], o2 = OFF[oj], pen = (fabs(o1) + fabs(o2)) / 2;
                if (fabs(fw - tw) < 0.5) { /* same lane line: straight, or a detour beside the nodes */
                    double sg = tu >= fu ? 1 : -1;
                    if (oi == 0 && oj == 0) {
                        C[0] = fu + sg * fm, C[1] = fw, C[2] = tu - sg * tm, C[3] = tw;
                        double c = route_cost(g, horiz, f, t, e, 2, C);
                        if (c < bc) bc = c, bn = 2, memcpy(best, C, sizeof C);
                    }
                    if (oj) continue;
                    for (int side = -1; side <= 1; side += 2) {
                        double wd = fw + side * (fmax(fc, tc) + 20 + fabs(o1));
                        C[0] = fu, C[1] = fw + side * fc, C[2] = fu, C[3] = wd, C[4] = tu, C[5] = wd, C[6] = tu, C[7] = tw + side * tc;
                        double c = route_cost(g, horiz, f, t, e, 4, C) + 30 + pen;
                        if (c < bc) bc = c, bn = 4, memcpy(best, C, sizeof C);
                    }
                } else if (fabs(fu - tu) < 2) {
                    double sg = tw >= fw ? 1 : -1;
                    if (!oi && !oj) {
                        C[0] = fu, C[1] = fw + sg * fc, C[2] = tu, C[3] = tw - sg * tc;
                        double c = sc = route_cost(g, horiz, f, t, e, 2, C);
                        if (fabs(C[2] - C[0]) < 0.5 && fabs(C[3] - C[1]) < 0.5) sc += 1000; /* faces touch (adjacent lane boxes): take the loop past instead */
                        c = sc;
                        if (c < bc) bc = c, bn = 2, memcpy(best, C, sizeof C);
                    }
                    if (sc >= 100 && fabs(o1) < fc - 4 && fabs(o2) < tc - 4) for (int side = -1; side <= 1; side += 2) { /* same rank, blocked: loop past the nodes in between */
                        double ud = fu + side * (fmax(fm, tm) + 20);
                        C[0] = fu + side * fm, C[1] = fw + o1, C[2] = ud, C[3] = fw + o1, C[4] = ud, C[5] = tw + o2, C[6] = tu + side * tm, C[7] = tw + o2;
                        double c = route_cost(g, horiz, f, t, e, 4, C) + 30 + pen;
                        if (c < bc) bc = c, bn = 4, memcpy(best, C, sizeof C);
                    }
                } else {
                    double sg = tu >= fu ? 1 : -1, sw = tw >= fw ? 1 : -1;
                    if (fabs(o1) < fc - 4 && fabs(o2) < tm - 4) { /* main-axis first */
                        C[0] = fu + sg * fm * reach(g, f, o1 / fc), C[1] = fw + o1, C[2] = tu + o2, C[3] = fw + o1, C[4] = tu + o2, C[5] = tw - sw * tc * reach(g, t, o2 / tm);
                        double c = route_cost(g, horiz, f, t, e, 3, C) + pen;
                        if (c < bc) bc = c, bn = 3, memcpy(best, C, sizeof C);
                    }
                    if (fabs(o1) < fm - 4 && fabs(o2) < tm - 4) /* Z through a free channel beside either end: side out, along, side in */
                        for (int z = 0; z < 3; z++) {
                            double wm = z == 0 ? fw + sw * (fc + 20) : z == 1 ? tw - sw * (tc + 20) : (fw + tw) / 2;
                            C[0] = fu + o1, C[1] = fw + sw * fc * reach(g, f, o1 / fm), C[2] = fu + o1, C[3] = wm, C[4] = tu + o2, C[5] = wm, C[6] = tu + o2, C[7] = tw - sw * tc * reach(g, t, o2 / tm);
                            if ((C[3] - C[1]) * sw < 0 || (C[7] - C[5]) * sw < 0) continue;
                            double c = route_cost(g, horiz, f, t, e, 4, C) + 20 + pen;
                            if (c < bc) bc = c, bn = 4, memcpy(best, C, sizeof C);
                        }
                    if (fabs(o1) < fm - 4 && fabs(o2) < tc - 4) { /* cross-axis first */
                        C[0] = fu + o1, C[1] = fw + sw * fc * reach(g, f, o1 / fm), C[2] = fu + o1, C[3] = tw + o2, C[4] = tu - sg * tm * reach(g, t, o2 / tc), C[5] = tw + o2;
                        double c = route_cost(g, horiz, f, t, e, 3, C) + pen + 0.5;
                        if (c < bc) bc = c, bn = 3, memcpy(best, C, sizeof C);
                    }
                }
            }
        if (!bn) continue;
        g->eptn[e] = bn;
        double *Q = g->pts.v + g->eptoff[e];
        for (uint32_t k = 0; k < bn; k++) Q[2 * k] = horiz ? best[2 * k] : best[2 * k + 1], Q[2 * k + 1] = horiz ? best[2 * k + 1] : best[2 * k];
        /* label: middle of the longest segment */
        double bl = -1;
        for (uint32_t k = 0; k + 1 < bn; k++) {
            double d = fabs(Q[2 * k + 2] - Q[2 * k]) + fabs(Q[2 * k + 3] - Q[2 * k + 1]);
            if (d > bl) bl = d, g->elx[e] = (Q[2 * k] + Q[2 * k + 2]) / 2, g->ely[e] = (Q[2 * k + 1] + Q[2 * k + 3]) / 2;
        }
    }
    for (size_t v = 0; v < nn; v++)
        if (isbox[v]) g->nx[v] = bsave[4 * v], g->ny[v] = bsave[4 * v + 1], g->nw[v] = bsave[4 * v + 2], g->nh[v] = bsave[4 * v + 3];
    /* titles are drawn by swim_titles (rotated for row lanes) */
    Str *k = ANEW(a, Str, ns + 1);
    if (!k) return MMD_ERR_NOMEM;
    for (size_t s = 0; s < ns; s++) {
        k[s] = g->stitle[s];
        if (lix[s] >= 0 && horiz) g->stitle[s] = (Str){};
    }
    *keep = k;
    return MMD_OK;
}

/* Insert the rotated lane titles of row lanes before </svg>. */
mmd_status swim_titles(const Graph *g, const Str *keep, Buf b[static 1]) {
    bool horiz = g->dir == DIR_LR || g->dir == DIR_RL;
    if (!horiz || b->n < 6) return MMD_OK;
    AUTO_BUF Buf t = {};
    for (size_t s = 0; s < g->ns; s++) {
        if (g->sparent[s] != NONE || g->sw[s] <= 0) continue;
        double cx = g->sx[s] + SW_TITLE / 2, cy = g->sy[s] + g->sh[s] / 2;
        buf_lit(&t, "<text class=\"swimlane-title\" fill=\"#333\" font-size=\"14\" text-anchor=\"middle\" dominant-baseline=\"central\" transform=\"translate(");
        buf_pt(&t, cx, cy); buf_lit(&t, ") rotate(-90)\">");
        buf_xml(&t, keep[s]); buf_lit(&t, "</text>");
        buf_lit(&t, "<line class=\"swimlane-sep\" stroke=\"#9370DB\" stroke-width=\"1\" x1=\""); buf_num(&t, g->sx[s] + SW_TITLE);
        buf_lit(&t, "\" y1=\""); buf_num(&t, g->sy[s]); buf_lit(&t, "\" x2=\""); buf_num(&t, g->sx[s] + SW_TITLE);
        buf_lit(&t, "\" y2=\""); buf_num(&t, g->sy[s] + g->sh[s]); buf_lit(&t, "\"/>");
    }
    bool oom = t.oom;
    size_t at = b->n - 6; /* last "</svg>" */
    while (at > 0 && memcmp(b->p + at, "</svg>", 6) != 0) at--;
    if (!oom && t.n && buf_reserve(b, t.n + 1)) {
        memmove(b->p + at + t.n, b->p + at, b->n - at);
        memcpy(b->p + at, t.p, t.n);
        b->n += t.n;
    } else if (t.n) oom = true;
    return oom ? MMD_ERR_NOMEM : MMD_OK;
}
