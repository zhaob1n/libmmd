/* sankey(-beta): CSV rows `source,target,value` (RFC 4180 quoting, "" escapes, blank lines ok).
 * Layout is a port of d3-sankey 0.12 as configured by mermaid 12 (sankey.nodeAlignment, nodeWidth,
 * nodePadding (+15 with showValues), 6 relaxation iterations with collision resolution); links are
 * cubic bands coloured by linkColor (by default a gradient from source to target colour). Labels show
 * the value (showValues, between prefix and suffix), outlined by labelStyle. */
#include <math.h>
#include <stdio.h>

#include "dgraph.h"
#include "dcfg.h"
#include "diagrams.h"
#include "text.h"
#include "sort.h"

typedef struct SNode { Str name, val; double in, out, v, x, y, h; uint32_t col, dep, hgt; bool r; } SNode;
typedef struct SLink { uint32_t s, t; double v, y0, y1; } SLink;

constexpr char CSS[] =
    "#mermaid .sl{fill:none;stroke-opacity:.5;}#mermaid .sn{stroke:none;}#mermaid .st{font-size:14px;fill:#333;}";
constexpr char PAL[][8] = {"#4e79a7", "#f28e2c", "#e15759", "#76b7b2", "#59a14f", "#edc949",
                                  "#af7aa1", "#ff9da7", "#9c755f", "#bab0ab"};
/* name and value: starting at x0 right of the node, else ending at x1 */
static void label(Buf b[static 1], const SNode q[static 1], double x0, double x1, double y) {
    if (q->r) dg_text_open(b, x0, y, "start", "st");
    else dg_text_open(b, x1, y, "end", "st");
    buf_xml(b, q->name);
    buf_xml(b, q->val);
    buf_lit(b, "</text>");
}

/* one CSV field from s (advances); quoted fields unescape "" into arena memory */
[[nodiscard]] static bool field(Arena a[static 1], Str s[static 1], Str f[static 1], bool oom[static 1]) {
    *s = (Str){.p = s->p, .n = s->n};
    size_t i = 0;
    while (i < s->n && (s->p[i] == ' ' || s->p[i] == '\t')) i++;
    if (i < s->n && s->p[i] == '"') {
        char *o = ANEW(a, char, s->n + 1);
        if (!o) return *oom = true, false;
        size_t k = 0;
        i++;
        for (;; i++) {
            if (i >= s->n) return false;
            if (s->p[i] == '"') {
                if (i + 1 < s->n && s->p[i + 1] == '"') { o[k++] = '"'; i++; continue; }
                i++;
                break;
            }
            o[k++] = s->p[i];
        }
        *f = (Str){.p = o, .n = k};
        while (i < s->n && s->p[i] != ',') if (s->p[i++] != ' ') return false;
    } else {
        size_t st = i;
        while (i < s->n && s->p[i] != ',') i++;
        *f = str_trim((Str){.p = s->p + st, .n = i - st});
    }
    if (i < s->n) i++; /* comma */
    s->p += i, s->n -= i;
    return true;
}

DIAG_FN(sankey_render) {
    LineIt it = {.s = src, .n = n, .i = off, .keep_tail = true};
    Str line;
    size_t lo;
    if (!dg_next_line(&it, &line, &lo)) return diag_fail(err_off, msg, off, "empty sankey");
    VEC(SNode) nv = {};
    VEC(SLink) lv = {};
    VEC(Str) nk = {}; /* node names, the StrIdx key array (mirrors nv) */
    StrIdx nix = {};
    bool oom = false;
    while (dg_next_line(&it, &line, &lo)) {
        Str s = line, f[3];
        for (int k = 0; k < 3; k++) {
            if (!s.n) return diag_fail(err_off, msg, lo, "expected source,target,value");
            if (!field(a, &s, &f[k], &oom)) return oom ? MMD_ERR_NOMEM : diag_fail(err_off, msg, lo, "bad CSV field");
        }
        if (s.n) return diag_fail(err_off, msg, (size_t)(s.p - src), "too many CSV fields");
        double v;
        if (!dg_parse_num(f[2], &v) || !(v >= 0) || v > 1e15) return diag_fail(err_off, msg, lo, "value must be a non-negative number");
        if (!f[0].n || !f[1].n) return diag_fail(err_off, msg, lo, "empty node name");
        uint32_t id[2];
        for (int k = 0; k < 2; k++) {
            int32_t j = stridx_find(&nix, nk.v, f[k]);
            if (j < 0) {
                if (!VEC_PUSH(a, &nv, ((SNode){.name = f[k]})) || !VEC_PUSH(a, &nk, f[k]) ||
                    !stridx_add(a, &nix, nk.v, nk.n - 1))
                    return MMD_ERR_NOMEM;
                j = (int32_t)nk.n - 1;
            }
            id[k] = (uint32_t)j;
        }
        if (id[0] == id[1]) return diag_fail(err_off, msg, lo, "sankey links cannot be self-loops");
        if (!VEC_PUSH(a, &lv, ((SLink){.s = id[0], .t = id[1], .v = v}))) return MMD_ERR_NOMEM;
    }
    if (!lv.n) return diag_fail(err_off, msg, off, "sankey has no links");
    SNode *N = nv.v;
    SLink *L = lv.v;
    size_t nn = nv.n, nl = lv.n;
    for (size_t i = 0; i < nl; i++) N[L[i].s].out += L[i].v, N[L[i].t].in += L[i].v;
    /* d3-sankey's depth and height: longest path from a source / to a sink (bounded => cycles rejected) */
    uint32_t maxc = 0;
    for (size_t round = 0;; round++) {
        bool ch = false;
        for (size_t i = 0; i < nl; i++) {
            SNode *s = &N[L[i].s], *t = &N[L[i].t];
            if (t->dep < s->dep + 1) t->dep = s->dep + 1, ch = true;
            if (s->hgt < t->hgt + 1) s->hgt = t->hgt + 1, ch = true;
        }
        if (!ch) break;
        if (round > nn) return diag_fail(err_off, msg, off, "sankey links form a cycle");
    }
    for (size_t i = 0; i < nn; i++) if (N[i].dep > maxc) maxc = N[i].dep;
    /* --- port of d3-sankey 0.12 (mermaid 12: extent [[0,0],[width,height]], 6 iterations) --- */
    const bool SHOWV = dcfg_bool("sankey.showValues", true);
    uint32_t *soff = ANEW(a, uint32_t, nn + 1), *toff = ANEW(a, uint32_t, nn + 1);
    uint32_t *sl = ANEW(a, uint32_t, nl), *tl = ANEW(a, uint32_t, nl), *fill = ANEW(a, uint32_t, nn);
    if (!soff || !toff || !sl || !tl || !fill) return MMD_ERR_NOMEM;
    for (size_t i = 0; i <= nn; i++) soff[i] = toff[i] = 0;
    for (size_t l = 0; l < nl; l++) soff[L[l].s + 1]++, toff[L[l].t + 1]++;
    for (size_t i = 0; i < nn; i++) soff[i + 1] += soff[i], toff[i + 1] += toff[i];
    for (size_t i = 0; i < nn; i++) fill[i] = soff[i];
    for (size_t l = 0; l < nl; l++) sl[fill[L[l].s]++] = (uint32_t)l;
    for (size_t i = 0; i < nn; i++) fill[i] = toff[i];
    for (size_t l = 0; l < nl; l++) tl[fill[L[l].t]++] = (uint32_t)l;
    /* the column: d3-sankey's align function mermaid picks by sankey.nodeAlignment (justify unless known) */
    Str al = dcfg_get_str(S("sankey.nodeAlignment"));
    for (size_t i = 0; i < nn; i++) {
        SNode *q = &N[i];
        bool src = soff[i + 1] > soff[i], tgt = toff[i + 1] > toff[i];
        q->v = fmax(q->in, q->out), q->col = q->dep;
        if (str_eq(al, S("left"))) continue;
        if (str_eq(al, S("right"))) q->col = maxc - q->hgt;
        else if (str_eq(al, S("center"))) {
            if (tgt) continue;
            q->col = maxc;
            for (uint32_t k = soff[i]; k < soff[i + 1]; k++) if (N[L[sl[k]].t].dep - 1 < q->col) q->col = N[L[sl[k]].t].dep - 1;
        } else if (!src) q->col = maxc;
    }
    const double W = fmin(fmax(dcfg_num("sankey.width", 600), 100), 4000);
    const double H = fmin(fmax(dcfg_num("sankey.height", 400), 100), 4000);
    /* nodeWidth is capped where columns would start to overlap */
    const double NW = fmin(fmax(dcfg_num("sankey.nodeWidth", 10), 1), W / (maxc + 1.0));
    uint32_t *colcnt = ANEW(a, uint32_t, maxc + 2), *coff = ANEW(a, uint32_t, maxc + 2), *cn = ANEW(a, uint32_t, nn);
    if (!colcnt || !coff || !cn) return MMD_ERR_NOMEM;
    for (uint32_t c = 0; c <= maxc + 1; c++) colcnt[c] = coff[c] = 0;
    for (size_t i = 0; i < nn; i++) colcnt[N[i].col]++;
    uint32_t maxcnt = 0;
    for (uint32_t c = 0; c <= maxc; c++) coff[c + 1] = coff[c] + colcnt[c], maxcnt = colcnt[c] > maxcnt ? colcnt[c] : maxcnt;
    for (uint32_t c = 0; c <= maxc; c++) colcnt[c] = 0;
    for (size_t i = 0; i < nn; i++) cn[coff[N[i].col] + colcnt[N[i].col]++] = (uint32_t)i; /* input order */
    /* d3 caps the padding at H / (n - 1) for the fullest column, which leaves its nodes no height
       (ky = 0); keep a tenth of H for them so a large nodePadding cannot flatten the diagram */
    const double py = fmin(fmax(dcfg_num("sankey.nodePadding", 12), 0) + (SHOWV ? 15 : 0), maxcnt > 1 ? 0.9 * H / (maxcnt - 1.0) : INFINITY);
    double ky = INFINITY;
    for (uint32_t c = 0; c <= maxc; c++) {
        double sum = 0;
        for (uint32_t k = coff[c]; k < coff[c + 1]; k++) sum += N[cn[k]].v;
        if (sum > 0) ky = fmin(ky, (H - (coff[c + 1] - coff[c] - 1.0) * py) / sum);
    }
    if (!isfinite(ky) || ky <= 0) ky = 1;
    #define Y1(i) (N[i].y + N[i].h)
    #define LW(l) (L[l].v * ky)
    for (uint32_t c = 0; c <= maxc; c++) {
        double y = 0;
        uint32_t k0 = coff[c], k1 = coff[c + 1];
        for (uint32_t k = k0; k < k1; k++) { SNode *q = &N[cn[k]]; q->x = maxc ? (W - NW) * c / maxc : 0; q->y = y, q->h = q->v * ky, y = Y1(cn[k]) + py; }
        y = (H - y + py) / (k1 - k0 + 1.0);
        for (uint32_t k = k0; k < k1; k++) N[cn[k]].y += y * (k - k0 + 1);
    }
    /* link lists sorted by the other end's breadth (ties: link index) */
    #define SORT_LINKS(arr, o0, o1, END)                                                       \
        for (uint32_t i_ = (o0) + 1; i_ < (o1); i_++) {                                       \
            uint32_t t_ = arr[i_], j_ = i_;                                                   \
            while (j_ > (o0) && (N[L[arr[j_ - 1]].END].y > N[L[t_].END].y ||                    \
                                 (N[L[arr[j_ - 1]].END].y == N[L[t_].END].y && arr[j_ - 1] > t_))) \
                arr[j_] = arr[j_ - 1], j_--;                                                  \
            arr[j_] = t_;                                                                     \
        }
    #define REORDER_NODE(i)                                                                    \
        do {                                                                                  \
            for (uint32_t q_ = toff[i]; q_ < toff[(i) + 1]; q_++) { uint32_t sn_ = L[tl[q_]].s; SORT_LINKS(sl, soff[sn_], soff[sn_ + 1], t); } \
            for (uint32_t q_ = soff[i]; q_ < soff[(i) + 1]; q_++) { uint32_t tn_ = L[sl[q_]].t; SORT_LINKS(tl, toff[tn_], toff[tn_ + 1], s); } \
        } while (0)
    for (size_t i = 0; i < nn; i++) { SORT_LINKS(sl, soff[i], soff[i + 1], t); SORT_LINKS(tl, toff[i], toff[i + 1], s); }
    for (int it = 0; it < 6; it++) {
        double alpha = pow(0.99, it), beta = fmax(1 - alpha, (it + 1) / 6.0);
        for (int pass = 0; pass < 2; pass++) { /* right-to-left, then left-to-right */
            bool r2l = pass == 0;
            for (int64_t ci = r2l ? (int64_t)maxc - 1 : 1; r2l ? ci >= 0 : ci <= (int64_t)maxc; ci += r2l ? -1 : 1) {
                uint32_t c = (uint32_t)ci, k0 = coff[c], k1 = coff[c + 1];
                for (uint32_t k = k0; k < k1; k++) {
                    uint32_t i = cn[k];
                    double y = 0, w = 0;
                    if (r2l) {
                        for (uint32_t q = soff[i]; q < soff[i + 1]; q++) {
                            uint32_t l = sl[q], t = L[l].t;
                            double v = L[l].v * (N[t].col - (double)N[i].col);
                            /* sourceTop(i, t) */
                            double yy = N[t].y - (toff[t + 1] - toff[t] - 1.0) * py / 2;
                            for (uint32_t r = toff[t]; r < toff[t + 1] && L[tl[r]].s != i; r++) yy += LW(tl[r]) + py;
                            for (uint32_t r = soff[i]; r < soff[i + 1] && L[sl[r]].t != t; r++) yy -= LW(sl[r]);
                            y += yy * v, w += v;
                        }
                    } else {
                        for (uint32_t q = toff[i]; q < toff[i + 1]; q++) {
                            uint32_t l = tl[q], sn = L[l].s;
                            double v = L[l].v * (N[i].col - (double)N[sn].col);
                            /* targetTop(sn, i) */
                            double yy = N[sn].y - (soff[sn + 1] - soff[sn] - 1.0) * py / 2;
                            for (uint32_t r = soff[sn]; r < soff[sn + 1] && L[sl[r]].t != i; r++) yy += LW(sl[r]) + py;
                            for (uint32_t r = toff[i]; r < toff[i + 1] && L[tl[r]].s != sn; r++) yy -= LW(tl[r]);
                            y += yy * v, w += v;
                        }
                    }
                    if (!(w > 0)) continue;
                    N[i].y += (y / w - N[i].y) * alpha;
                    REORDER_NODE(i);
                }
                for (uint32_t k = k0 + 1; k < k1; k++) { /* stable sort by breadth */
                    uint32_t t = cn[k], j = k;
                    while (j > k0 && N[cn[j - 1]].y > N[t].y) cn[j] = cn[j - 1], j--;
                    cn[j] = t;
                }
                /* resolveCollisions(column, beta) */
                uint32_t m = k0 + ((k1 - k0) >> 1), sub = cn[m];
                double yc = N[sub].y - py;
                for (int64_t k = (int64_t)m - 1; k >= (int64_t)k0; k--) { uint32_t i = cn[k]; double dy = (Y1(i) - yc) * beta; if (dy > 1e-6) N[i].y -= dy; yc = N[i].y - py; }
                yc = Y1(sub) + py;
                for (uint32_t k = m + 1; k < k1; k++) { uint32_t i = cn[k]; double dy = (yc - N[i].y) * beta; if (dy > 1e-6) N[i].y += dy; yc = Y1(i) + py; }
                yc = H;
                for (int64_t k = (int64_t)k1 - 1; k >= (int64_t)k0; k--) { uint32_t i = cn[k]; double dy = (Y1(i) - yc) * beta; if (dy > 1e-6) N[i].y -= dy; yc = N[i].y - py; }
                yc = 0;
                for (uint32_t k = k0; k < k1; k++) { uint32_t i = cn[k]; double dy = (yc - N[i].y) * beta; if (dy > 1e-6) N[i].y += dy; yc = Y1(i) + py; }
            }
        }
    }
    for (size_t i = 0; i < nn; i++) { /* computeLinkBreadths */
        double y0 = N[i].y, y1 = N[i].y;
        for (uint32_t q = soff[i]; q < soff[i + 1]; q++) L[sl[q]].y0 = y0 + LW(sl[q]) / 2, y0 += LW(sl[q]);
        for (uint32_t q = toff[i]; q < toff[i + 1]; q++) L[tl[q]].y1 = y1 + LW(tl[q]) / 2, y1 += LW(tl[q]);
    }
    #undef REORDER_NODE
    #undef SORT_LINKS
    #undef LW
    #undef Y1
    /* mermaid writes "name\nprefix value suffix", the '\n' showing as a space. The label sits right of
     * its node in the left half (legacy), or right of it from the layer of the biggest node on (outlined). */
    Str pre = dcfg_get_str(S("sankey.prefix")), suf = dcfg_get_str(S("sankey.suffix"));
    const bool OUTL = str_eq(dcfg_get_str(S("sankey.labelStyle")), S("outlined"));
    uint32_t central = 0;
    double vmax = 0;
    for (size_t i = 0; i < nn; i++) if (N[i].v > vmax) vmax = N[i].v, central = N[i].col;
    double lw = 0, rw = 0;
    for (size_t i = 0; i < nn; i++) {
        if (SHOWV) {
            char nb[40];
            N[i].val = STR_CAT(a, S(" "), pre, ((Str){.p = nb, .n = fmt_js(round(N[i].v * 100) / 100, nb)}), suf);
            if (!N[i].val.p) return MMD_ERR_NOMEM;
        }
        N[i].r = OUTL ? N[i].col >= central : N[i].x < W / 2;
        double w = text_width(N[i].name, 14) + text_width(N[i].val, 14) + 8;
        if (N[i].r) rw = fmax(rw, N[i].x + NW + w - W); else lw = fmax(lw, w - N[i].x);
    }
    /* label collision avoidance: boxes overlapping horizontally are pushed apart vertically */
    double *lx0 = ANEW(a, double, nn), *lx1 = ANEW(a, double, nn), *ly = ANEW(a, double, nn);
    uint32_t *lbo = ANEW(a, uint32_t, nn);
    if (!lx0 || !lx1 || !ly || !lbo) return MMD_ERR_NOMEM;
    constexpr double LH = 17;
    for (size_t i = 0; i < nn; i++) {
        double w = text_width(N[i].name, 14) + text_width(N[i].val, 14);
        lx0[i] = N[i].r ? N[i].x + NW + 6 : N[i].x - 6 - w;
        lx1[i] = lx0[i] + w, ly[i] = N[i].y + N[i].h / 2, lbo[i] = (uint32_t)i;
    }
    {
        KeyIdx *rec = ANEW(a, KeyIdx, nn ? nn : 1);
        if (!rec) return MMD_ERR_NOMEM;
        for (size_t i = 0; i < nn; i++) rec[i] = (KeyIdx){ly[i], (uint32_t)i};
        if (!sort_stable(rec, nn, sizeof *rec, key_idx_cmp)) return MMD_ERR_NOMEM;
        for (size_t i = 0; i < nn; i++) lbo[i] = rec[i].idx;
    }
    /* suffix minima of ly in lbo order: a scan stops at q once every later label is at
     * least LH below ly[u] (later ly is frozen during the scan, and ly[u]'s own moves
     * never enter a suffix starting past p, so only v is re-indexed after a push) */
    double *smin = ANEW(a, double, nn + 1);
    if (!smin) return MMD_ERR_NOMEM;
    for (int it = 0; it < 8; it++) {
        smin[nn] = INFINITY;
        for (size_t i = nn; i-- > 0;) smin[i] = fmin(ly[lbo[i]], smin[i + 1]);
        bool moved = false;
        for (size_t p = 0; p < nn; p++)
            for (size_t q = p + 1; q < nn; q++) {
                uint32_t u = lbo[p], v = lbo[q];
                if (smin[q] - ly[u] >= LH) break; /* exact stop, see smin above */
                if (lx1[u] <= lx0[v] || lx1[v] <= lx0[u]) continue;
                double d = ly[v] - ly[u];
                if (fabs(d) >= LH) continue;
                double push = (LH - fabs(d)) / 2 + 0.01;
                if (d >= 0) ly[u] -= push, ly[v] += push; else ly[u] += push, ly[v] -= push;
                smin[q] = fmin(ly[v], smin[q + 1]);
                for (size_t t = q; t > p + 1; t--) {
                    double ns = fmin(ly[lbo[t - 1]], smin[t]);
                    if (ns == smin[t - 1]) break;
                    smin[t - 1] = ns;
                }
                moved = true;
            }
        if (!moved) break;
    }
    double top = title.n ? 40 : 0;
    /* mermaid: viewBox = content bbox (nodes, link bands, labels ~ +-8px about the node centre) */
    double ymin = 0, ymax = H;
    for (size_t i = 0; i < nn; i++) {
        double cy = N[i].y + N[i].h / 2;
        ymin = fmin(ymin, fmin(N[i].y, fmin(cy, ly[i]) - 8)), ymax = fmax(ymax, fmax(N[i].y + N[i].h, fmax(cy, ly[i]) + 8)); /* pushed labels too */
    }
    BBox bb = {-fmax(lw, 0), ymin - top, W + fmax(rw, 0), ymax};
    if (!buf_reserve(out, 1024 + nl * 500 + nn * 300)) return MMD_ERR_NOMEM;
    DG_HEAD(out, bb, 0, "sankey", CSS);
    Str *ncol = ANEW(a, Str, nn);
    if (!ncol) return MMD_ERR_NOMEM;
    size_t pi = 0; /* d3's ordinal(Tableau10) only advances for nodes without an entry in nodeColors */
    for (size_t i = 0; i < nn; i++) {
        Str k = STR_CAT(a, S("sankey.nodeColors."), N[i].name);
        if (!k.p) return MMD_ERR_NOMEM;
        ncol[i] = dcfg_css_str(k);
        if (!ncol[i].n) ncol[i] = (Str){.p = PAL[pi++ % countof(PAL)], .n = 7};
    }
    /* sankey.linkColor: source, target, a colour, or (mermaid's default) a gradient from source to target */
    Str lc = dcfg_css("sankey.linkColor");
    const bool GRAD = !lc.n || str_eq(lc, S("gradient")), BY_S = str_eq(lc, S("source")), BY_T = str_eq(lc, S("target"));
    for (size_t i = 0; i < nl; i++) {
        const SLink *l = &L[i];
        double x0 = N[l->s].x + NW, x1 = N[l->t].x, xm = (x0 + x1) / 2;
        if (GRAD) {
            buf_lit(out, "<linearGradient id=\"sankey-lg"); buf_int(out, (int64_t)i);
            buf_lit(out, "\" gradientUnits=\"userSpaceOnUse\" x1=\""); buf_num(out, x0); buf_lit(out, "\" x2=\""); buf_num(out, x1);
            buf_lit(out, "\"><stop offset=\"0%\" stop-color=\""); buf_str(out, ncol[l->s]);
            buf_lit(out, "\"/><stop offset=\"100%\" stop-color=\""); buf_str(out, ncol[l->t]);
            buf_lit(out, "\"/></linearGradient>");
        }
        buf_lit(out, "<path class=\"sl\" stroke=\"");
        if (GRAD) { buf_lit(out, "url(#sankey-lg"); buf_int(out, (int64_t)i); buf_ch(out, ')'); }
        else if (BY_S || BY_T) buf_str(out, ncol[BY_T ? l->t : l->s]);
        else buf_str(out, lc);
        buf_lit(out, "\" stroke-width=\""); buf_num(out, fmax(1, l->v * ky)); buf_lit(out, "\" d=\"M");
        buf_pt(out, x0, l->y0); buf_ch(out, 'C'); buf_pt(out, xm, l->y0); buf_ch(out, ' '); buf_pt(out, xm, l->y1);
        buf_ch(out, ' '); buf_pt(out, x1, l->y1); buf_lit(out, "\"/>");
    }
    for (size_t i = 0; i < nn; i++) {
        buf_lit(out, "<rect class=\"sn\" x=\""); buf_num(out, N[i].x); buf_lit(out, "\" y=\""); buf_num(out, N[i].y);
        buf_lit(out, "\" width=\""); buf_num(out, NW); buf_lit(out, "\" height=\""); buf_num(out, N[i].h);
        buf_lit(out, "\" fill=\""); buf_str(out, ncol[i]); buf_lit(out, "\"/>");
        if (!OUTL) label(out, &N[i], lx0[i], lx1[i], ly[i]);
    }
    if (OUTL) { /* every label over a halo of the node background, then all of them again on top */
        Str bg = dcfg_theme_var("mainBkg");
        if (!bg.n) bg = dcfg_theme_var("background");
        buf_lit(out, "<g stroke=\""); if (bg.n) buf_str(out, bg); else buf_lit(out, "#fff");
        buf_lit(out, "\" stroke-width=\"4\" stroke-linejoin=\"round\" paint-order=\"stroke\">");
        for (size_t i = 0; i < nn; i++) label(out, &N[i], lx0[i], lx1[i], ly[i]);
        buf_lit(out, "</g>");
        for (size_t i = 0; i < nn; i++) label(out, &N[i], lx0[i], lx1[i], ly[i]);
    }
    if (title.n) dg_text(out, title, 18, W / 2, -top / 2 - 5, "middle", "st");
    buf_lit(out, "</svg>\n");
    return out->oom ? MMD_ERR_NOMEM : MMD_OK;
}
