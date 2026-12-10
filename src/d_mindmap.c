/* mindmap: indentation tree. Shapes: [square] (rounded) ((circle)) ))bang(( )cloud( {{hexagon}},
 * bare text = default (underlined). `::icon(fa fa-x)` adds an icon badge to the previous node and
 * `:::a b` adds CSS classes (both as their own line or as a suffix).
 * Layout: radial (the shape mermaid's default cose-bilkent converges to): each root child gets a wedge
 * proportional to its leaf count, rings are pushed out until siblings fit; then a short spring/overlap
 * relaxation compacts it toward mermaid's tighter force-directed look. `layout: tidy-tree` in the
 * front matter/init selects the two-sided tidy tree. */
#include <stdio.h>
#include <math.h>
#include <string.h>

#include "dgraph.h"
#include "sort.h"
#include "dcfg.h"
#include "icons.h"
#include "diagrams.h"
#include "text.h"

enum : uint8_t { M_DEF, M_SQ, M_RND, M_CIR, M_BANG, M_CLOUD, M_HEX };
typedef struct MNode {
    Str label, icon, cls;
    uint32_t parent, first, last, next, depth, sec;
    uint8_t shape;
    int8_t side;
    double w, h, x, y, sub; /* sub: subtree height */
} MNode;

constexpr char CSS[] = "#mermaid .mt{font-size:16px;}#mermaid .me{fill:none;}";
/* mermaid's default cScale and cScaleInv from slot 1 (section k uses slot k%11+1; root is the darker git0),
 * darker strokes for borders; its cScaleLabel is white on slot 3, black elsewhere */
constexpr char SEC[][8] = {"#ffff78", "#d7ff86", "#c286ff", "#ff86ff", "#ff86c2", "#ff8686",
                                  "#ffc286", "#c2ff86", "#86ffc2", "#86ffff", "#86c2ff"};
constexpr char SECI[][8] = {"#ababff", "#d0b9ff", "#dcffb9", "#b9ffb9", "#b9ffdc", "#b9ffff",
                                   "#b9dcff", "#dcb9ff", "#ffb9dc", "#ffb9b9", "#ffdcb9"};
constexpr char SECS[][8] = {"#cccc33", "#99cc33", "#7f33cc", "#cc33cc", "#cc3380", "#cc3333",
                                   "#cc8033", "#80cc33", "#33cc80", "#33cccc", "#337fcc"};
constexpr unsigned MAX_DEPTH = 256; /* same cap as treeview's stack: bounds measure_sub/place recursion */

static void parse_node(Str s, Str label[static 1], uint8_t shape[static 1]) {
    typedef struct { char o[3], c[3]; uint8_t sh; } Delim;
    static constexpr Delim SH[] = {
        {"((", "))", M_CIR}, {"))", "((", M_BANG}, {"{{", "}}", M_HEX}, {"[", "]", M_SQ},
        {"(", ")", M_RND}, {")", "(", M_CLOUD}};
    for (size_t i = 0; i < s.n; i++)
        for (size_t k = 0; k < countof(SH); k++) {
            size_t ol = strlen(SH[k].o), cl = strlen(SH[k].c);
            if (s.n - i >= ol + cl && !memcmp(s.p + i, SH[k].o, ol) && s.n >= cl &&
                !memcmp(s.p + s.n - cl, SH[k].c, cl)) {
                Str in = {.p = s.p + i + ol, .n = s.n - i - ol - cl};
                *label = in, *shape = SH[k].sh;
                return;
            }
        }
    *label = s, *shape = M_DEF;
}

static void measure_sub(MNode *v, uint32_t i) {
    double s = 0;
    for (uint32_t c = v[i].first; c != UINT32_MAX; c = v[c].next) {
        measure_sub(v, c);
        s += v[c].sub;
    }
    v[i].sub = fmax(v[i].h + 16, s);
}
static void place(MNode *v, uint32_t i, double x, double ytop, int dir) {
    v[i].x = x, v[i].y = ytop + v[i].sub / 2;
    double kids = 0;
    for (uint32_t c = v[i].first; c != UINT32_MAX; c = v[c].next) kids += v[c].sub;
    double y = ytop + (v[i].sub - kids) / 2;
    for (uint32_t c = v[i].first; c != UINT32_MAX; c = v[c].next) {
        double nx = x + dir * (v[i].w / 2 + 50 + v[c].w / 2);
        place(v, c, nx, y, dir);
        y += v[c].sub;
    }
}

/* Sweep-and-prune broad phase: node indices kept sorted by left edge; a pair is only tested
 * while the next left edge is within reach of the current right edge. */
static bool sap_sort(size_t n, const MNode V[static n], uint32_t ord[static n], KeyIdx rec[static n]) {
    for (size_t i = 0; i < n; i++) rec[i] = (KeyIdx){V[ord[i]].x - V[ord[i]].w / 2, ord[i]};
    if (!sort_stable(rec, n, sizeof *rec, key_idx_cmp)) return false;
    for (size_t i = 0; i < n; i++) ord[i] = rec[i].idx;
    return true;
}

/* overlap push between i<j (with margin), accumulated into f; the radial seed already fans branches out */
static void mm_pair(const MNode V[], size_t i, size_t j, double margin, double fx[], double fy[]) {
    double dx = V[j].x - V[i].x, dy = V[j].y - V[i].y;
    double ox = (V[i].w + V[j].w) / 2 + margin - fabs(dx), oy = (V[i].h + V[j].h) / 2 + margin - fabs(dy);
    if (ox > 0 && oy > 0) { /* overlapping (with margin): push along the cheaper axis */
        if (ox < oy) { double sx = dx >= 0 ? 1 : -1; fx[j] += sx * ox * 0.5, fx[i] -= sx * ox * 0.5; }
        else { double sy = dy >= 0 ? 1 : -1; fy[j] += sy * oy * 0.5, fy[i] -= sy * oy * 0.5; }
    }
}
/* compaction (mermaid's cose-bilkent result is much tighter than a pure radial layout): springs pull each node
 * toward a short rest length from its parent, grid-local box-overlap repulsion keeps everything apart. Root fixed.
 * Stops early once the largest move per step is tiny. */
[[nodiscard]] static bool mm_relax(Arena a[static 1], size_t n, MNode V[static n]) {
    if (n < 2) return true;
    double *fx = ANEW(a, double, n), *fy = ANEW(a, double, n);
    uint32_t *ord = ANEW(a, uint32_t, n), *end = ANEW(a, uint32_t, n);
    KeyIdx *rec = ANEW(a, KeyIdx, n);
    if (!fx || !fy || !ord || !end || !rec) return false;
    for (size_t i = 0; i < n; i++) ord[i] = (uint32_t)i;
    /* preorder: a subtree is the contiguous range [i, end[i]) */
    for (size_t i = 0; i < n; i++) end[i] = (uint32_t)i + 1;
    for (size_t i = n; i-- > 1;) {
        uint32_t p = V[i].parent;
        if (end[i] > end[p]) end[p] = end[i];
    }
    /* seed: pull every node in along its radial direction to the spring rest length from its parent
     * (parents precede children), so the relaxation only has to fix local overlaps */
    for (size_t i = 1; i < n; i++) {
        uint32_t p = V[i].parent;
        double dx = V[i].x - V[p].x, dy = V[i].y - V[p].y, d = fmax(1e-6, sqrt(dx * dx + dy * dy));
        double ux = fabs(dx) / d, uy = fabs(dy) / d;
        double ext = fmin(ux > 1e-6 ? (V[i].w + V[p].w) / 2 / ux : HUGE_VAL, uy > 1e-6 ? (V[i].h + V[p].h) / 2 / uy : HUGE_VAL);
        double k = (ext + 40) / d;
        if (k < 1) {
            /* move the whole subtree: it is the contiguous range [i, end[i]), shift it by the same delta.
             * Skip the pull-in when it would collapse the node's radial seed radius (the need radius
             * that fits its wedge) by more than 4x: a wide tree would otherwise cram every child onto
             * a tiny ring around the parent and the overlap pass goes quadratic on the pile-up */
            double sx = dx * (k - 1), sy = dy * (k - 1);
            if (hypot(V[i].x + sx, V[i].y + sy) >= hypot(V[i].x, V[i].y) / 4)
                for (size_t c = i; c < end[i]; c++) V[c].x += sx, V[c].y += sy;
        }
    }
    for (int it = 0; it < 30; it++) {
        double step = 0.5 * (1 - it / 40.0);
        for (size_t i = 0; i < n; i++) fx[i] = fy[i] = 0;
        for (size_t i = 1; i < n; i++) {
            uint32_t p = V[i].parent;
            double dx = V[i].x - V[p].x, dy = V[i].y - V[p].y, d = fmax(1e-6, sqrt(dx * dx + dy * dy));
            double ux = fabs(dx) / d, uy = fabs(dy) / d; /* rest: boxes just clear along the edge, plus a link */
            double ext = fmin(ux > 1e-6 ? (V[i].w + V[p].w) / 2 / ux : HUGE_VAL, uy > 1e-6 ? (V[i].h + V[p].h) / 2 / uy : HUGE_VAL);
            double f = (d - (ext + 40)) * 0.3;
            fx[i] -= f * dx / d, fy[i] -= f * dy / d;
            fx[p] += f * dx / d * 0.5, fy[p] += f * dy / d * 0.5;
        }
        if (!sap_sort(n, V, ord, rec)) return false;
        for (size_t s = 0; s < n; s++) {
            uint32_t i = ord[s];
            double xr = V[i].x + V[i].w / 2 + 14;
            for (size_t t = s + 1; t < n && V[ord[t]].x - V[ord[t]].w / 2 < xr; t++) {
                uint32_t j = ord[t];
                if (i < j) mm_pair(V, i, j, 14, fx, fy); else mm_pair(V, j, i, 14, fx, fy);
            }
        }
        double mx = 0;
        for (size_t i = 1; i < n; i++) {
            double m = sqrt(fx[i] * fx[i] + fy[i] * fy[i]), k = (m > 40 ? 40 / m : 1) * step * 2;
            V[i].x += fx[i] * k, V[i].y += fy[i] * k;
            mx = fmax(mx, m * k);
        }
        if (mx < 0.5) break;
    }
    for (int it = 0; it < 60; it++) { /* final hard de-overlap */
        bool any = false;
        if (!sap_sort(n, V, ord, rec)) return false;
        for (size_t s = 0; s < n; s++)
            for (size_t t = s + 1; t < n && V[ord[t]].x - V[ord[t]].w / 2 < V[ord[s]].x + V[ord[s]].w / 2 + 8; t++) {
                    {
                        uint32_t i = ord[s] < ord[t] ? ord[s] : ord[t], j = ord[s] < ord[t] ? ord[t] : ord[s];
                        double dx = V[j].x - V[i].x, dy = V[j].y - V[i].y;
                        double px = (V[i].w + V[j].w) / 2 + 8 - fabs(dx), py = (V[i].h + V[j].h) / 2 + 8 - fabs(dy);
                        if (px <= 0 || py <= 0) continue;
                        any = true;
                        double wi = i ? 0.5 : 0, wj = 1 - wi;
                        if (px < py) { double sx = dx >= 0 ? 1 : -1; V[j].x += sx * px * wj, V[i].x -= sx * px * wi; }
                        else { double sy = dy >= 0 ? 1 : -1; V[j].y += sy * py * wj, V[i].y -= sy * py * wi; }
                    }
                }
        if (!any) break;
    }
    return true;
}

/* SVG endpoint arc (rotation ignored; mermaid's are circular or ~1 degree) sampled into bb */
static void arc_bb(BBox bb[static 1], double x1, double y1, double rx, double ry, bool large, bool sweep, double x2, double y2) {
    double dx = (x1 - x2) / 2, dy = (y1 - y2) / 2;
    if (rx <= 0 || ry <= 0 || (dx == 0 && dy == 0)) { bb_add(bb, fmin(x1, x2), fmin(y1, y2), fmax(x1, x2), fmax(y1, y2)); return; }
    double lam = dx * dx / (rx * rx) + dy * dy / (ry * ry);
    if (lam > 1) rx *= sqrt(lam), ry *= sqrt(lam);
    double num = rx * rx * ry * ry - rx * rx * dy * dy - ry * ry * dx * dx, den = rx * rx * dy * dy + ry * ry * dx * dx;
    double co = sqrt(fmax(0, num / den)) * (large == sweep ? -1 : 1);
    double cxp = co * rx * dy / ry, cyp = -co * ry * dx / rx, cx = cxp + (x1 + x2) / 2, cy = cyp + (y1 + y2) / 2;
    double t1 = atan2((dy - cyp) / ry, (dx - cxp) / rx), t2 = atan2((-dy - cyp) / ry, (-dx - cxp) / rx), dt = t2 - t1;
    if (sweep && dt < 0) dt += 2 * M_PI;
    if (!sweep && dt > 0) dt -= 2 * M_PI;
    for (int k = 0; k <= 64; k++) {
        double t = t1 + dt * k / 64, px = cx + rx * cos(t), py = cy + ry * sin(t);
        bb_add(bb, px, py, px, py);
    }
}
/* mermaid cloud.ts / bang.ts outlines (relative arcs from the top-left corner) */
static void scallop(Buf *out, BBox *bb, const MNode m[static 1]) {
    double w = m->w, h = m->h, x = m->x - w / 2, y = m->y - h / 2;
    double A[16][4]; /* rx ry dx dy */
    int n = 0, sw;
    if (m->shape == M_CLOUD) {
        double r1 = .15 * w, r2 = .25 * w, r3 = .35 * w, r4 = .2 * w;
        const double c[10][4] = {{r1, r1, w * .25, -w * .1}, {r3, r3, w * .4, -w * .1}, {r2, r2, w * .35, w * .2},
                                 {r1, r1, w * .15, h * .35}, {r4, r4, -w * .15, h * .65}, {r2, r1, -w * .25, w * .15},
                                 {r3, r3, -w * .5, 0}, {r1, r1, -w * .25, -w * .15}, {r1, r1, -w * .1, -h * .35},
                                 {r4, r4, w * .1, -h * .65}};
        memcpy(A, c, sizeof c), n = 10, sw = 1;
    } else {
        double r = .15 * w;
        const double c[14][4] = {{r, r, w * .25, -h * .1}, {r, r, w * .25, 0}, {r, r, w * .25, 0}, {r, r, w * .25, h * .1},
                                 {r, r, w * .15, h * .33}, {r * .8, r * .8, 0, h * .34}, {r, r, -w * .15, h * .33},
                                 {r, r, -w * .25, h * .15}, {r, r, -w * .25, 0}, {r, r, -w * .25, 0}, {r, r, -w * .25, -h * .15},
                                 {r, r, -w * .1, -h * .33}, {r * .8, r * .8, 0, -h * .34}, {r, r, w * .1, -h * .33}};
        memcpy(A, c, sizeof c), n = 14, sw = 0;
    }
    if (out) { buf_lit(out, "<path d=\"M"); buf_pt(out, x, y); }
    double px = x, py = y;
    for (int k = 0; k < n; k++) {
        if (out) {
            buf_lit(out, "a"); buf_num(out, A[k][0]); buf_ch(out, ','); buf_num(out, A[k][1]);
            if (sw) buf_lit(out, " 0 0,1 "); else buf_lit(out, " 0 0,0 "); buf_num(out, A[k][2]); buf_ch(out, ','); buf_num(out, A[k][3]);
        }
        if (bb) arc_bb(bb, px, py, A[k][0], A[k][1], false, sw, px + A[k][2], py + A[k][3]);
        px += A[k][2], py += A[k][3];
    }
    if (out) { buf_ch(out, 'H'); buf_num(out, x); buf_ch(out, 'V'); buf_num(out, y); buf_lit(out, "Z\"/>"); }
    if (bb) bb_add(bb, fmin(px, x), fmin(py, y), fmax(px, x), fmax(py, y));
}

DIAG_FN(mindmap_render) {
    LineIt it = {.s = src, .n = n, .i = off};
    Str line;
    size_t lo;
    if (!dg_next_line(&it, &line, &lo)) return diag_fail(err_off, msg, off, "empty mindmap");
    VEC(MNode) v = {};
    VEC(uint32_t) ind = {}; /* indentation per node */
    while (dg_next_line(&it, &line, &lo)) {
        if (str_starts(line, S("::icon("))) {
            if (v.n && line.p[line.n - 1] == ')') v.v[v.n - 1].icon = str_trim((Str){.p = line.p + 7, .n = line.n - 8});
            continue;
        }
        if (str_starts(line, S(":::"))) {
            if (v.n) v.v[v.n - 1].cls = str_trim((Str){.p = line.p + 3, .n = line.n - 3});
            continue;
        }
        unsigned in = dg_indent(&it, lo);
        size_t bt = 0;
        for (size_t i = 0; i < line.n; i++) bt += line.p[i] == '`';
        if (bt & 1) { /* "`markdown` string spanning lines: extend to the line holding the closing backtick */
            const char *e = memchr(src + it.i, '`', n - it.i);
            if (e) {
                const char *nl = memchr(e, '\n', n - (size_t)(e - src));
                size_t end = nl ? (size_t)(nl - src) : n;
                it.i = nl ? end + 1 : n;
                line = str_trim((Str){.p = line.p, .n = end - lo});
            }
        }
        MNode m = {.parent = UINT32_MAX, .first = UINT32_MAX, .last = UINT32_MAX, .next = UINT32_MAX};
        for (size_t i = 0; i + 3 <= line.n; i++)
            if (!memcmp(line.p + i, ":::", 3)) {
                m.cls = str_trim((Str){.p = line.p + i + 3, .n = line.n - i - 3});
                line = str_trim((Str){.p = line.p, .n = i});
                break;
            }
        for (size_t i = 0; i + 7 <= line.n; i++) /* inline "text ::icon(x)" */
            if (!memcmp(line.p + i, "::icon(", 7)) {
                const char *e = memchr(line.p + i, ')', line.n - i);
                if (e) m.icon = str_trim((Str){.p = line.p + i + 7, .n = (size_t)(e - line.p) - i - 7});
                line = str_trim((Str){.p = line.p, .n = i});
                break;
            }
        parse_node(line, &m.label, &m.shape);
        bool ok;
        m.label = label_normalize(a, m.label, &ok); /* "quoted", "`markdown`", <br> */
        if (!ok) return MMD_ERR_NOMEM;
        if (v.n) {
            if (in <= ind.v[0]) return diag_fail(err_off, msg, lo, "mindmap can only have one root");
            uint32_t p = (uint32_t)v.n - 1;
            while (ind.v[p] >= in) p = v.v[p].parent;
            m.parent = p;
            m.depth = v.v[p].depth + 1;
            if (m.depth > MAX_DEPTH) return diag_fail(err_off, msg, lo, "mindmap too deep");
        }
        if (!VEC_PUSH(a, &v, m) || !VEC_PUSH(a, &ind, (uint32_t)in)) return MMD_ERR_NOMEM;
        uint32_t me = (uint32_t)v.n - 1;
        if (m.parent != UINT32_MAX) { /* append as last child, via the parent's tail index */
            uint32_t last = v.v[m.parent].last;
            if (last == UINT32_MAX) v.v[m.parent].first = me;
            else v.v[last].next = me;
            v.v[m.parent].last = me;
        }
    }
    if (!v.n) return diag_fail(err_off, msg, off, "mindmap has no nodes");
    MNode *V = v.v;
    for (size_t i = 0; i < v.n; i++) {
        Str lab = dg_wrap(a, V[i].label, 16, 200);
        if (!lab.p && V[i].label.n) return MMD_ERR_NOMEM;
        V[i].label = lab;
        double w;
        unsigned nl;
        label_measure(lab, 16, &w, &nl);
        double pad = 20; /* mermaid mindmap: padding 10 per side horizontally, rect/default h = lines + 10 */
        V[i].w = w + 2 * pad, V[i].h = nl * 24 + (V[i].shape == M_DEF ? 10 : 20);
        if (V[i].shape == M_RND) V[i].w = w + 30, V[i].h = nl * 24 + 30;
        if (V[i].shape == M_CIR) V[i].w = V[i].h = fmax(w, nl * 24) + 20;
        if (V[i].shape == M_HEX) V[i].w += 2;
        /* mermaid cloud.ts: bbox + 2*halfPadding (5); bang.ts: bbox + 10/8 halfPaddings, min bbox + 20 */
        if (V[i].shape == M_CLOUD) V[i].w = w + 10, V[i].h = nl * 24 + 10;
        if (V[i].shape == M_BANG) V[i].w = fmax(w + 50, w + 20), V[i].h = fmax(nl * 24 + 40, nl * 24 + 20);
        /* mermaid-cli: ::icon() classes (fa/mdi) need page CSS it never loads, so no glyph and no space */
        if (i) V[i].sec = V[i].depth == 1 ? 0 : V[V[i].parent].sec;
    }
    /* sections = index among root's children; alternate sides */
    uint32_t k = 0;
    double hr = 0, hl = 0;
    for (uint32_t c = V[0].first; c != UINT32_MAX; c = V[c].next, k++) {
        measure_sub(V, c);
        /* balance: put on the lighter side */
        V[c].side = hr <= hl ? 1 : -1;
        if (V[c].side > 0) hr += V[c].sub; else hl += V[c].sub;
    }
    k = 0;
    for (size_t i = 1; i < v.n; i++) if (V[i].depth == 1) V[i].sec = k++;
    for (size_t i = 1; i < v.n; i++) if (V[i].depth > 1) V[i].sec = V[V[i].parent].sec;
    V[0].x = 0, V[0].y = 0;
    bool tidy = str_eq(dcfg_get_str(S("layout")), S("tidy-tree")); /* mermaid's top-level layout key */
    if (!tidy) {
        double *leaves = ANEW(a, double, v.n), *ang = ANEW(a, double, v.n), *wedge = ANEW(a, double, v.n);
        if (!leaves || !ang || !wedge) return MMD_ERR_NOMEM;
        for (size_t i = 0; i < v.n; i++) leaves[i] = V[i].first == UINT32_MAX; /* arena memory is not zeroed */
        for (size_t i = v.n; i-- > 0;) { /* children come after parents */
            if (i) leaves[V[i].parent] += leaves[i];
        }
        ang[0] = 0, wedge[0] = 2 * M_PI;
        unsigned nroot = 0;
        for (uint32_t c = V[0].first; c != UINT32_MAX; c = V[c].next) nroot++;
        for (size_t i = 0; i < v.n; i++) { /* split each wedge among children, start angle at -90deg + offset */
            double start = ang[i] - wedge[i] / 2;
            if (!i) start = -M_PI / 2 - (V[0].first != UINT32_MAX ? M_PI / (double)leaves[0] : 0);
            if (!i && nroot == 2 && leaves[0] == 2) start = -M_PI * leaves[V[0].first] / fmax(1, leaves[0]); /* cose: two branches go right, left */
            for (uint32_t c = V[i].first; c != UINT32_MAX; c = V[c].next) {
                wedge[c] = wedge[i] * leaves[c] / fmax(1, leaves[i]);
                ang[c] = start + wedge[c] / 2;
                start += wedge[c];
            }
        }
        /* per-node radius: just past the parent, but far enough out that its chord fits its wedge */
        double *rad = ANEW(a, double, v.n);
        uint32_t *nsib = ANEW(a, uint32_t, v.n);
        if (!rad || !nsib) return MMD_ERR_NOMEM;
        for (size_t i = 0; i < v.n; i++) nsib[i] = 0;
        for (size_t i = 1; i < v.n; i++) nsib[V[i].parent]++;
        rad[0] = 0;
        for (size_t i = 1; i < v.n; i++) { /* parents precede children */
            uint32_t p = V[i].parent;
            double si = hypot(V[i].w, V[i].h) / 2, sp = hypot(V[p].w, V[p].h) / 2;
            double r = rad[p] + sp + si + 30;
            double need = (2 * si + 12) / (2 * sin(fmin(wedge[i], M_PI) / 2));
            if (p && need > r) { /* only push out when the sibling-wedge is actually crowded */
                if (nsib[p] > 1 || leaves[i] > 1) r = need;
            } else if (!p && need > r) r = need;
            rad[i] = r;
        }
        for (size_t i = 1; i < v.n; i++) V[i].x = rad[i] * cos(ang[i]), V[i].y = rad[i] * sin(ang[i]);
        if (!mm_relax(a, v.n, V)) return MMD_ERR_NOMEM;
    }
    for (int side = -1; side <= 1 && tidy; side += 2) {
        double tot = side > 0 ? hr : hl, y = -tot / 2;
        for (uint32_t c = V[0].first; c != UINT32_MAX; c = V[c].next) {
            if (V[c].side != side) continue;
            place(V, c, side * (V[0].w / 2 + 70 + V[c].w / 2), y, side);
            y += V[c].sub;
        }
    }
    BBox bb = BB_EMPTY;
    for (size_t i = 0; i < v.n; i++) {
        if (V[i].shape == M_CLOUD || V[i].shape == M_BANG) scallop(nullptr, &bb, &V[i]);
        else bb_add(&bb, V[i].x - V[i].w / 2, V[i].y - V[i].h / 2, V[i].x + V[i].w / 2, V[i].y + V[i].h / 2);
    }
    if (!buf_reserve(out, 2048 + v.n * 600)) return MMD_ERR_NOMEM;
    DG_HEAD(out, bb, 10, "mindmap", CSS);
    for (size_t i = 1; i < v.n; i++) { /* edges: cubic from parent side to child side, thinner with depth */
        const MNode *p = &V[V[i].parent], *c = &V[i];
        if (!tidy) {
            const char *col = dcfg_pal("cScale", c->sec % countof(SEC) + 1, SEC[c->sec % countof(SEC)]); /* mermaid colours edges like their section's nodes */
            buf_lit(out, "<path class=\"me\" stroke=\""); buf_cstr(out, col);
            buf_lit(out, "\" stroke-width=\""); buf_num(out, fmax(2, 17 - 3.0 * c->depth)); buf_lit(out, "\" d=\"M");
            buf_pt(out, p->x, p->y); buf_ch(out, 'L'); buf_pt(out, c->x, c->y); buf_lit(out, "\"/>");
            continue;
        }
        double dir = c->x > p->x ? 1 : -1;
        double x0 = V[i].parent == 0 ? p->x : p->x + dir * p->w / 2, y0 = p->y;
        double x1 = c->x - dir * c->w / 2, y1 = c->y + (c->shape == M_DEF ? c->h / 2 : 0);
        const char *col = dcfg_pal("cScalePeer", c->sec % countof(SECS) + 1, SECS[c->sec % countof(SECS)]);
        buf_lit(out, "<path class=\"me\" stroke=\""); buf_cstr(out, col);
        buf_lit(out, "\" stroke-width=\""); buf_num(out, fmax(2, 17 - 3.0 * c->depth)); buf_lit(out, "\" d=\"M");
        buf_pt(out, x0, y0); buf_ch(out, 'C'); buf_pt(out, (x0 + x1) / 2, y0); buf_ch(out, ' ');
        buf_pt(out, (x0 + x1) / 2, y1); buf_ch(out, ' '); buf_pt(out, x1, y1); buf_lit(out, "\"/>");
    }
    for (size_t i = 0; i < v.n; i++) { /* mermaid genSections: .section-<sec> takes slot sec+1, the root git0 */
        const MNode *m = &V[i];
        size_t s = m->sec % countof(SEC);
        const char *fill = i ? dcfg_pal("cScale", s + 1, SEC[s]) : dcfg_pal("git", 0, "#0000ec");
        const char *st = i ? dcfg_pal("cScalePeer", s + 1, SECS[s]) : dcfg_pal("cScalePeer", 0, "#0000a0");
        double x = m->x - m->w / 2, y = m->y - m->h / 2, w = m->w, h = m->h;
        buf_lit(out, "<g class=\"mindmap-node section-");
        char sn[16];
        buf_put(out, (size_t)snprintf(sn, sizeof sn, "%d", i ? (int)m->sec : -1), sn);
        if (m->cls.n) { buf_ch(out, ' '); buf_xml(out, m->cls); }
        buf_lit(out, "\" fill=\""); buf_cstr(out, fill); buf_lit(out, "\" stroke=\""); buf_cstr(out, st);
        buf_lit(out, "\">");
        switch (m->shape) {
        case M_DEF:
            dg_rect_fill(out, x, y, w, h, 5, nullptr, nullptr);
            buf_lit(out, "<line stroke-width=\"3\" stroke=\"");
            buf_cstr(out, i ? dcfg_pal("cScaleInv", s + 1, SECI[s]) : dcfg_pal("cScaleInv", 0, "#ffffb9"));
            buf_lit(out, "\" x1=\""); buf_num(out, x); buf_lit(out, "\" y1=\""); buf_num(out, y + h);
            buf_lit(out, "\" x2=\""); buf_num(out, x + w); buf_lit(out, "\" y2=\""); buf_num(out, y + h); buf_lit(out, "\"/>");
            break;
        case M_SQ: dg_rect_fill(out, x, y, w, h, 0, nullptr, nullptr); break;
        case M_RND: dg_rect_fill(out, x, y, w, h, 12, nullptr, nullptr); break;
        case M_CIR:
            buf_lit(out, "<circle cx=\""); buf_num(out, m->x); buf_lit(out, "\" cy=\""); buf_num(out, m->y);
            buf_lit(out, "\" r=\""); buf_num(out, w / 2); buf_lit(out, "\"/>");
            break;
        case M_HEX:
            buf_lit(out, "<path d=\"M"); buf_pt(out, x, m->y); buf_ch(out, 'L'); buf_pt(out, x + 12, y); buf_ch(out, 'L');
            buf_pt(out, x + w - 12, y); buf_ch(out, 'L'); buf_pt(out, x + w, m->y); buf_ch(out, 'L');
            buf_pt(out, x + w - 12, y + h); buf_ch(out, 'L'); buf_pt(out, x + 12, y + h); buf_lit(out, "Z\"/>");
            break;
        case M_BANG: case M_CLOUD: scallop(out, nullptr, m); break;
        }
        buf_lit(out, "</g><g fill=\"");
        buf_cstr(out, i ? dcfg_pal("cScaleLabel", s + 1, s == 2 ? "#fff" : "#000") : dcfg_pal("gitBranchLabel", 0, "#fff"));
        buf_lit(out, "\">");
        dg_text(out, m->label, 16, m->x, m->y, "middle", "mt");
        buf_lit(out, "</g>");
    }
    buf_lit(out, "</svg>\n");
    return out->oom ? MMD_ERR_NOMEM : MMD_OK;
}
