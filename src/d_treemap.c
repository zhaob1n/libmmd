/* treemap(-beta): indentation tree of `"Section"` and `"Leaf": value` lines (quotes optional),
 * `:::class` suffixes and `classDef name fill:..,stroke:..,color:..`. Parent values are the sum of
 * their children (an explicit parent value is used only when it has no children). Layout is the
 * a port of d3's treemap() (squarify, phi ratio) with mermaid 11.17's paddings, header band and label fitting. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dgraph.h"
#include "dcfg.h"
#include "diagrams.h"
#include "text.h"
#include "sort.h"
#include "d3fmt.h"

typedef struct TNode {
    Str label, cls;
    double v, x, y, w, h;
    uint32_t parent, first, last, next, depth;
} TNode;
typedef struct TCls { Str name, fill, stroke, color; } TCls;

constexpr char CSS[] =
    "#mermaid .sh{font-size:12px;font-weight:bold;}#mermaid .lf{fill-opacity:.3;stroke-width:3px;}"
    "#mermaid .sv{font-size:10px;font-style:italic;}"
    "#mermaid .sec{fill-opacity:.6;stroke-width:2px;stroke-opacity:.4;}#mermaid .ttl{font-size:16px;fill:#333;}";
/* mermaid 11 default cScale (hsl(h,100%,~76%)): sections fill .6 opacity, leaves .3 with a 3px same-colour border */
constexpr char SEC[][8] = {"#8686ff", "#ffff78", "#d7ff86", "#86c2ff", "#86ffff", "#86ffc2", "#ff86ff", "#ff8686"};
constexpr char SECD[][8] = {"#3939ff", "#ffff2c", "#b5ff20", "#399cff", "#39ffff", "#39ff9c", "#ff39ff", "#ff3939"};
constexpr unsigned char TMI[] = {0, 1, 2, 11, 10, 9, 4, 6}; /* SEC[k] == cScale[TMI[k]] */
constexpr char SECT[][8] = {"#fff", "#000", "#000", "#000", "#000", "#000", "#000", "#000"};

/* ---- d3-hierarchy 3 treemap() port: squarify (ratio phi), paddings, .round(true) ---- */
static void dice(TNode *V, size_t n, const uint32_t ch[static n], double sum, double x0, double y0, double x1, double y1) {
    double k = sum != 0 ? (x1 - x0) / sum : 0;
    for (size_t i = 0; i < n; i++) { TNode *t = &V[ch[i]]; t->y = y0, t->h = y1, t->x = x0, t->w = x0 += t->v * k; }
}
static void slice(TNode *V, size_t n, const uint32_t ch[static n], double sum, double x0, double y0, double x1, double y1) {
    double k = sum != 0 ? (y1 - y0) / sum : 0;
    for (size_t i = 0; i < n; i++) { TNode *t = &V[ch[i]]; t->x = x0, t->w = x1, t->y = y0, t->h = y0 += t->v * k; }
}
/* x,y,w,h hold x0,y0,x1,y1 during layout */
static void squarify(TNode *V, size_t n, const uint32_t ch[static n], double value, double x0, double y0, double x1, double y1) {
    const double ratio = (1 + sqrt(5.0)) / 2;
    size_t i0 = 0, i1 = 0;
    while (i0 < n) {
        double dx = x1 - x0, dy = y1 - y0, sum;
        do sum = V[ch[i1++]].v; while (sum == 0 && i1 < n);
        double mn = sum, mx = sum, alpha = fmax(dy / dx, dx / dy) / (value * ratio), beta = sum * sum * alpha;
        double minr = fmax(mx / beta, beta / mn);
        for (; i1 < n; ++i1) {
            double nv = V[ch[i1]].v;
            sum += nv;
            if (nv < mn) mn = nv;
            if (nv > mx) mx = nv;
            beta = sum * sum * alpha;
            double nr = fmax(mx / beta, beta / mn);
            if (nr > minr) { sum -= nv; break; }
            minr = nr;
        }
        if (dx < dy) { double yy = value != 0 ? y0 + dy * sum / value : y1; dice(V, i1 - i0, ch + i0, sum, x0, y0, x1, yy); if (value != 0) y0 = yy; }
        else { double xx = value != 0 ? x0 + dx * sum / value : x1; slice(V, i1 - i0, ch + i0, sum, x0, y0, xx, y1); if (value != 0) x0 = xx; }
        value -= sum, i0 = i1;
    }
}
static bool sort_kids(Arena a[static 1], TNode *V, uint32_t p) { /* hierarchy.sort: stable, value descending */
    size_t k = 0;
    for (uint32_t c = V[p].first; c != UINT32_MAX; c = V[c].next) k++;
    if (k < 2) return true;
    KeyIdx *rec = ANEW(a, KeyIdx, k);
    if (!rec) return false;
    size_t i = 0;
    for (uint32_t c = V[p].first; c != UINT32_MAX; c = V[c].next) rec[i++] = (KeyIdx){-V[c].v, c};
    if (!sort_stable(rec, k, sizeof *rec, key_idx_cmp)) return false;
    V[p].first = rec[0].idx;
    for (i = 0; i + 1 < k; i++) V[rec[i].idx].next = rec[i + 1].idx;
    V[rec[k - 1].idx].next = UINT32_MAX;
    return true;
}
constexpr double HDR = 25;  /* SECTION_HEADER_HEIGHT */
constexpr double SPAD = 10; /* SECTION_INNER_PADDING */
/* positionNode: p = paddingStack[depth] (half the parent's paddingInner) */
static void position(TNode *V, uint32_t *tmp, uint32_t id, double p, double inner) {
    TNode *t = &V[id];
    double x0 = t->x + p, y0 = t->y + p, x1 = t->w - p, y1 = t->h - p;
    if (x1 < x0) x0 = x1 = (x0 + x1) / 2;
    if (y1 < y0) y0 = y1 = (y0 + y1) / 2;
    t->x = x0, t->y = y0, t->w = x1, t->h = y1;
    if (t->first == UINT32_MAX) return;
    double q = inner / 2;
    x0 += SPAD - q, y0 += HDR + SPAD - q, x1 -= SPAD - q, y1 -= SPAD - q;
    if (x1 < x0) x0 = x1 = (x0 + x1) / 2;
    if (y1 < y0) y0 = y1 = (y0 + y1) / 2;
    size_t k = 0;
    for (uint32_t c = t->first; c != UINT32_MAX; c = V[c].next) tmp[k++] = c;
    squarify(V, k, tmp, t->v, x0, y0, x1, y1);
    for (uint32_t c = t->first; c != UINT32_MAX; c = V[c].next) position(V, tmp + k, c, q, inner);
}


/* d3 ordinal domain with a StrIdx; root is the {} sentinel at 0 and is always installed first
 * (the BFS pass queries it before anything else), an empty non-root name keys as "" */
static bool ord_idx(Arena a[static 1], Str *dom, StrIdx ix[static 1], size_t n[static 1], Str name, bool root,
                    size_t out[static 1]) {
    if (root) {
        if (!*n) {
            dom[0] = (Str){};
            if (!stridx_add(a, ix, dom, 0)) return false;
            *n = 1;
        }
        *out = 0;
        return true;
    }
    Str key = name.p ? name : (Str){.p = "", .n = 0};
    int32_t r = stridx_find(ix, dom, key);
    if (r >= 0) { *out = (size_t)r; return true; }
    dom[*n] = key;
    if (!stridx_add(a, ix, dom, *n)) return false;
    *out = (*n)++;
    return true;
}
static const TCls *find_cls(size_t n, const TCls *c, Str name) {
    if (!name.n) return nullptr;
    const TCls *r = nullptr;
    for (size_t k = 0; k < n; k++) if (str_eq(c[k].name, name)) r = &c[k];
    return r;
}
/* d3 ordinal ranges: cScale/cScalePeer start with "transparent", cScaleLabel does not */
static void put_c(Buf out[static 1], const char pfx[static 1], size_t i) {
    bool lab = !strcmp(pfx, "cScaleLabel");
    if (!lab) {
        i %= 13;
        if (i == 0) { buf_lit(out, "transparent"); return; }
        i--;
    } else i %= 12;
    const char (*tab)[8] = lab ? SECT : !strcmp(pfx, "cScale") ? SEC : SECD;
    const char *def = tab[i % countof(SEC)];
    for (size_t k = 0; k < countof(TMI); k++) if (TMI[k] == i) def = tab[k];
    if (lab) def = i == 0 || i == 3 ? "#fff" : "#000"; /* default theme: cScaleLabel0/3 = invert(labelTextColor) */
    const char *c = dcfg_pal(pfx, i, def);
    buf_cstr(out, c);
}
/* mermaid's value formatter: d3's format(treemap.valueFormat || ","), its "$" shorthands, and ","
 * where d3 rejects the specifier (mermaid falls back there, or fails the render after a "$") */
typedef struct VFmt { D3Fmt f; bool dollar; } VFmt;
static VFmt value_format(Str s) {
    VFmt r = {};
    char spec[40] = ",";
    if (!s.n) s = S(",");
    if (str_eq(s, S("$0,0"))) r.dollar = true, s = S(",");
    else if (s.p[0] == '$' && memchr(s.p, ',', s.n)) { /* "," and the first ".<digits>", type dropped */
        size_t n = 1;
        for (size_t i = 0; i + 1 < s.n; i++) {
            if (s.p[i] != '.' || (unsigned)(s.p[i + 1] - '0') >= 10u) continue;
            spec[n++] = '.';
            for (i++; i < s.n && (unsigned)(s.p[i] - '0') < 10u && n < sizeof spec; i++) spec[n++] = s.p[i];
            break;
        }
        r.dollar = true, s = (Str){.p = spec, .n = n};
    } else if (s.p[0] == '$') r.dollar = true, s = (Str){.p = s.p + 1, .n = s.n - 1};
    if (!d3fmt_parse(s, &r.f) && !d3fmt_parse(S(","), &r.f)) unreachable();
    return r;
}
static Str value_text(Buf b[static 1], const VFmt f[static 1], double v) {
    b->n = 0;
    if (f->dollar) buf_ch(b, '$');
    d3fmt(b, &f->f, v);
    return (Str){.p = b->p, .n = b->n};
}

DIAG_FN(treemap_render) {
    LineIt it = {.s = src, .n = n, .i = off};
    Str line;
    size_t lo;
    if (!dg_next_line(&it, &line, &lo)) return diag_fail(err_off, msg, off, "empty treemap");
    VEC(TNode) v = {};
    VEC(uint32_t) ind = {};
    VEC(TCls) cls = {};
    /* virtual root holds all top-level nodes */
    if (!VEC_PUSH(a, &v, ((TNode){.parent = UINT32_MAX, .first = UINT32_MAX, .last = UINT32_MAX, .next = UINT32_MAX})) || !VEC_PUSH(a, &ind, 0))
        return MMD_ERR_NOMEM;
    while (dg_next_line(&it, &line, &lo)) {
        Str rest = line, w = dg_word(&rest);
        if (str_eq(w, S("title"))) { title = str_trim(rest); continue; }
        if (str_eq(w, S("classDef"))) {
            TCls c = {.name = dg_word(&rest)};
            for (Str r = str_trim(rest); r.n;) {
                const char *cm = memchr(r.p, ',', r.n);
                size_t L = cm ? (size_t)(cm - r.p) : r.n;
                Str kv = str_trim((Str){.p = r.p, .n = L});
                r = cm ? (Str){.p = cm + 1, .n = r.n - L - 1} : (Str){};
                if (kv.n && kv.p[kv.n - 1] == ';') kv.n--;
                const char *col = memchr(kv.p, ':', kv.n);
                if (!col) continue;
                Str key = str_trim((Str){.p = kv.p, .n = (size_t)(col - kv.p)}), val = str_trim((Str){.p = col + 1, .n = kv.n - (size_t)(col + 1 - kv.p)});
                if (str_eq(key, S("fill"))) c.fill = val;
                else if (str_eq(key, S("stroke"))) c.stroke = val;
                else if (str_eq(key, S("color"))) c.color = val;
            }
            if (!VEC_PUSH(a, &cls, c)) return MMD_ERR_NOMEM;
            continue;
        }
        unsigned in = dg_indent(&it, lo) + 1;
        TNode t = {.first = UINT32_MAX, .last = UINT32_MAX, .next = UINT32_MAX, .v = NAN};
        Str s = line;
        size_t c0 = 0; /* a quoted name may itself contain ::: : only look past its closing quote */
        if (s.n && (s.p[0] == '"' || s.p[0] == '\'')) { const char *q = memchr(s.p + 1, s.p[0], s.n - 1); c0 = q ? (size_t)(q - s.p) + 1 : s.n; }
        for (size_t i = c0; i + 3 <= s.n; i++)
            if (!memcmp(s.p + i, ":::", 3)) { t.cls = str_trim((Str){.p = s.p + i + 3, .n = s.n - i - 3}); s = str_trim((Str){.p = s.p, .n = i}); break; }
        /* label: quoted string, or up to the last ':' */
        size_t ce = SIZE_MAX;
        if (s.n && (s.p[0] == '"' || s.p[0] == '\'')) {
            const char *q = memchr(s.p + 1, s.p[0], s.n - 1);
            if (!q) return diag_fail(err_off, msg, lo, "unterminated string");
            t.label = (Str){.p = s.p + 1, .n = (size_t)(q - s.p) - 1};
            Str r = str_trim((Str){.p = q + 1, .n = s.n - (size_t)(q + 1 - s.p)});
            if (r.n && r.p[0] == ':') ce = (size_t)(r.p - s.p);
            else if (r.n) return diag_fail(err_off, msg, (size_t)(r.p - src), "expected ':' value");
        } else {
            for (size_t i = s.n; i-- > 0;) if (s.p[i] == ':') { ce = i; break; }
            t.label = dg_unquote((Str){.p = s.p, .n = ce == SIZE_MAX ? s.n : ce}, true);
        }
        if (ce != SIZE_MAX) {
            Str vs = str_trim((Str){.p = s.p + ce + 1, .n = s.n - ce - 1});
            if (!dg_parse_num(vs, &t.v) || !(t.v >= 0) || !isfinite(t.v)) return diag_fail(err_off, msg, (size_t)(vs.p - src), "expected a non-negative value");
        }
        if (!t.label.n) return diag_fail(err_off, msg, lo, "empty treemap label");
        uint32_t p = (uint32_t)v.n - 1;
        while (p && ind.v[p] >= in) p = v.v[p].parent;
        t.parent = p, t.depth = v.v[p].depth + 1;
        if (t.depth > 256) return diag_fail(err_off, msg, lo, "treemap nested too deeply"); /* position() recurses per level */
        if (!VEC_PUSH(a, &v, t) || !VEC_PUSH(a, &ind, in)) return MMD_ERR_NOMEM;
        uint32_t me = (uint32_t)v.n - 1;
        if (v.v[p].first == UINT32_MAX) v.v[p].first = me;
        else v.v[v.v[p].last].next = me;
        v.v[p].last = me;
    }
    if (v.n < 2) return diag_fail(err_off, msg, off, "treemap has no nodes");
    TNode *V = v.v;
    /* Layout normally works on the values as written. Huge ones break it twice over: parent
     * sums overflow (two 1e308 leaves sum to inf) and squarify squares its sums, collapsing
     * rects to 0x0. Past 1e100 scale by the max leaf; orig[] keeps the written sums for labels. */
    double mx = 0;
    for (size_t i = 0; i < v.n; i++) if (isfinite(V[i].v)) mx = fmax(mx, V[i].v);
    double sc = mx > 1e100 ? mx : 1;
    double *orig = ANEW(a, double, v.n);
    if (!orig) return MMD_ERR_NOMEM;
    for (size_t i = 0; i < v.n; i++) orig[i] = V[i].v;
    for (size_t i = v.n; i-- > 0;) { /* sums bottom-up (children follow parents) */
        if (V[i].first != UINT32_MAX) {
            double s = 0, os = 0;
            for (uint32_t c = V[i].first; c != UINT32_MAX; c = V[c].next) s += V[c].v, os += orig[c];
            V[i].v = s, orig[i] = os;
        } else if (isnan(V[i].v)) V[i].v = 0, orig[i] = 0;
        else V[i].v /= sc;
    }
    /* mermaid 11.17 treemap renderer: size nodeWidth*10 x nodeHeight*10, title band 30 */
    double inner = fmin(fmax(dcfg_num("treemap.padding", 10), 0), 100);
    double W = fmin(fmax(dcfg_num("treemap.nodeWidth", 100), 10), 400) * SPAD, H = fmin(fmax(dcfg_num("treemap.nodeHeight", 40), 10), 400) * SPAD;
    double top = title.n ? 30 : 0;
    uint32_t *scratch = ANEW(a, uint32_t, v.n + 1), *bfs = ANEW(a, uint32_t, v.n), *leaves = ANEW(a, uint32_t, v.n);
    if (!scratch || !bfs || !leaves) return MMD_ERR_NOMEM;
    for (size_t i = 0; i < v.n; i++) if (!sort_kids(a, V, (uint32_t)i)) return MMD_ERR_NOMEM;
    V[0].x = 0, V[0].y = 0, V[0].w = W, V[0].h = H;
    position(V, scratch, 0, 0, inner);
    for (size_t i = 0; i < v.n; i++) { /* .round(true); then x,y,w,h back to origin + size, title offset */
        TNode *t = &V[i];
        double x0 = round(t->x), y0 = round(t->y), x1 = round(t->w), y1 = round(t->h);
        t->x = x0, t->y = y0 + top, t->w = x1 - x0, t->h = y1 - y0;
    }
    /* descendants() (breadth-first) and leaves() (pre-order) in sorted child order */
    size_t nb = 0, nlv = 0, head = 0;
    bfs[nb++] = 0;
    while (head < nb) for (uint32_t c = V[bfs[head++]].first; c != UINT32_MAX; c = V[c].next) bfs[nb++] = c;
    {
        size_t sp = 0;
        scratch[sp++] = 0;
        while (sp) {
            uint32_t id = scratch[--sp];
            if (V[id].first == UINT32_MAX) { if (id) leaves[nlv++] = id; continue; }
            size_t s0 = sp;
            for (uint32_t c = V[id].first; c != UINT32_MAX; c = V[c].next) scratch[sp++] = c;
            for (size_t i = s0, j = sp - 1; i < j; i++, j--) { uint32_t t = scratch[i]; scratch[i] = scratch[j], scratch[j] = t; }
        }
    }
    /* d3 scaleOrdinal: domain grows in first-use order; fill/peer see the root ("") first, labels do not */
    Str *dom_f = ANEW(a, Str, v.n + 1), *dom_l = ANEW(a, Str, v.n + 1);
    if (!dom_f || !dom_l) return MMD_ERR_NOMEM;
    StrIdx fix = {}, lix = {};
    size_t nf = 0, nlab = 0, oi;
    BBox bb = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    if (title.n) bb_add(&bb, W / 2 - text_width(title, 16) / 2, 15 - 8, W / 2 + text_width(title, 16) / 2, 15 + 8);
    for (size_t k = 0; k < nb; k++) if (V[bfs[k]].first != UINT32_MAX) {
        if (!ord_idx(a, dom_f, &fix, &nf, V[bfs[k]].label, bfs[k] == 0, &oi)) return MMD_ERR_NOMEM;
        const TNode *t = &V[bfs[k]];
        if (bfs[k]) bb_add(&bb, t->x, t->y, t->x + t->w, t->y + t->h);
    }
    for (size_t k = 0; k < nlv; k++) { const TNode *t = &V[leaves[k]]; bb_add(&bb, t->x, t->y, t->x + t->w, t->y + t->h); }
    if (!(bb.x1 > bb.x0)) bb = (BBox){0, 0, W, H + top};
    if (!buf_reserve(out, 2048 + v.n * 600)) return MMD_ERR_NOMEM;
    DG_HEAD(out, bb, fmin(fmax(dcfg_num("treemap.diagramPadding", 8), 0), 1000), "treemap", CSS);
    bool showv = !str_eq(dcfg_get_str(S("treemap.showValues")), S("false"));
    const VFmt vf = value_format(dcfg_get_str(S("treemap.valueFormat")));
    AUTO_BUF Buf vb = {};
    Str vs = {};
    for (size_t k = 1; k < nb; k++) { /* sections */
        const TNode *t = &V[bfs[k]];
        if (t->first == UINT32_MAX) continue;
        const TCls *uc = find_cls(cls.n, cls.v, t->cls);
        size_t fi, li;
        if (!ord_idx(a, dom_f, &fix, &nf, t->label, false, &fi) || !ord_idx(a, dom_l, &lix, &nlab, t->label, false, &li))
            return MMD_ERR_NOMEM;
        buf_lit(out, "<rect class=\"sec");
        if (t->cls.n) { buf_ch(out, ' '); buf_xml(out, t->cls); }
        buf_lit(out, "\" x=\""); buf_num(out, t->x); buf_lit(out, "\" y=\""); buf_num(out, t->y);
        buf_lit(out, "\" width=\""); buf_num(out, t->w); buf_lit(out, "\" height=\""); buf_num(out, t->h);
        buf_lit(out, "\" fill=\"");
        if (uc && uc->fill.n) buf_xml(out, uc->fill); else put_c(out, "cScale", fi);
        buf_lit(out, "\" stroke=\"");
        if (uc && uc->stroke.n) buf_xml(out, uc->stroke); else put_c(out, "cScalePeer", fi);
        buf_lit(out, "\"/>");
        /* header label: x+6, clipped/ellipsised to the space left of the value */
        double room = fmax(15, showv && orig[bfs[k]] != 0 ? t->w - 10 - 30 - 10 - 6 : t->w - 12);
        bool sv = showv && orig[bfs[k]] != 0; /* narrow header: the value keeps what's left after real room for the label */
        if (sv) {
            vs = value_text(&vb, &vf, orig[bfs[k]]);
            double vw = text_width(vs, 10);
            if (vw + 16 > t->w) sv = false;
            else room = fmin(room, t->w - 6 - 10 - vw - 6);
        }
        Str lab = t->label;
        char *ell = nullptr;
        if (text_width(lab, 12) > room) {
            ell = ANEW(a, char, lab.n + 4);
            if (!ell) return MMD_ERR_NOMEM;
            size_t m = lab.n;
            while (m > 0) {
                m--;
                while (m && ((unsigned char)lab.p[m] & 0xC0) == 0x80) m--;
                memcpy(ell, lab.p, m), memcpy(ell + m, "...", 3);
                if (!m || text_width((Str){.p = ell, .n = m + 3}, 12) <= room) break;
            }
            lab = (Str){.p = ell, .n = m + 3};
            if (!m || text_width(lab, 12) > room) lab = (Str){}; /* "..." alone says nothing */
        }
        buf_lit(out, "<g fill=\""); put_c(out, "cScaleLabel", li); buf_lit(out, "\">");
        if (lab.n) dg_text(out, lab, 12, t->x + 6, t->y + HDR / 2, "start", "sh");
        if (sv) dg_text(out, vs, 10, t->x + t->w - 10, t->y + HDR / 2, "end", "sv");
        buf_lit(out, "</g>");
    }
    bool cx = nlv > 20;
    const double bl = cx ? 16 : 38, bv = cx ? 14 : 28, ml = cx ? 4 : 8, mv = cx ? 4 : 6, lp = cx ? 2 : 4, thr = cx ? 8 : 10, sp = cx ? 1 : 2;
    for (size_t k = 0; k < nlv; k++) {
        const TNode *t = &V[leaves[k]];
        const TCls *uc = find_cls(cls.n, cls.v, t->cls);
        size_t fi;
        if (!ord_idx(a, dom_f, &fix, &nf, V[t->parent].label, t->parent == 0, &fi)) return MMD_ERR_NOMEM;
        buf_lit(out, "<rect class=\"lf");
        if (t->cls.n) { buf_ch(out, ' '); buf_xml(out, t->cls); }
        buf_lit(out, "\" x=\""); buf_num(out, t->x); buf_lit(out, "\" y=\""); buf_num(out, t->y);
        buf_lit(out, "\" width=\""); buf_num(out, t->w); buf_lit(out, "\" height=\""); buf_num(out, t->h);
        buf_lit(out, "\" fill=\"");
        if (uc && uc->fill.n) buf_xml(out, uc->fill); else put_c(out, "cScale", fi);
        buf_lit(out, "\" stroke=\"");
        if (uc && uc->stroke.n) buf_xml(out, uc->stroke); else put_c(out, "cScale", fi);
        buf_lit(out, "\"/>");
        size_t li;
        if (!ord_idx(a, dom_l, &lix, &nlab, t->label, false, &li)) return MMD_ERR_NOMEM;
        double aw = t->w - 2 * lp, ah = t->h - 2 * lp;
        if (aw < thr || ah < thr) continue;
        double f = bl;
        while (text_width(t->label, f) > aw && f > ml) f--;
        double pv = fmax(mv, fmin(bv, round(f * 0.6)));
        while (f + sp + pv > ah && f > ml) {
            f--;
            pv = fmax(mv, fmin(bv, round(f * 0.6)));
        }
        if (cx ? (f < ml || ah < ml) : (text_width(t->label, f) > aw || f < ml || ah < f)) continue;
        buf_lit(out, "<g fill=\"");
        if (uc && uc->color.n) buf_xml(out, uc->color); else put_c(out, "cScaleLabel", li);
        buf_lit(out, "\">");
        char cl[64];
        snprintf(cl, sizeof cl, "ln\" font-size=\"%.0f", f);
        dg_text(out, t->label, f, t->x + t->w / 2, t->y + t->h / 2, "middle", cl);
        if (showv && orig[leaves[k]] != 0) {
            vs = value_text(&vb, &vf, orig[leaves[k]]);
            double vt = t->h / 2 + f / 2 + sp; /* dominant-baseline: hanging */
            if (!(text_width(vs, pv) > aw || vt + pv > t->h - 4)) {
                snprintf(cl, sizeof cl, "lv\" font-size=\"%.0f", pv);
                dg_text(out, vs, pv, t->x + t->w / 2, t->y + vt + pv / 2, "middle", cl);
            }
        }
        buf_lit(out, "</g>");
    }
    if (vb.oom) return MMD_ERR_NOMEM;
    if (title.n) dg_text(out, title, 16, W / 2, 15, "middle", "ttl");
    buf_lit(out, "</svg>\n");
    return out->oom ? MMD_ERR_NOMEM : MMD_OK;
}
