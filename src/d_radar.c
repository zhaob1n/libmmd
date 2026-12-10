/* radar(-beta): axis a["A"], b; curve id["Label"]{1, 2, 3} or {a: 1, b: 2}; options max, min,
 * ticks, graticule circle|polygon, showLegend. Geometry follows mermaid's defaults (600x600 plot,
 * radius 250, 5 ticks, curve tension 0.17, label factor 1.05). Missing values count as min. */
#include <math.h>
#include <stdio.h>

#include "dgraph.h"
#include "dcfg.h"
#include "diagrams.h"
#include "text.h"

typedef struct Axis { Str id, label; } Axis;
/* mermaid 11 default cScale (radarCurve-N) */
constexpr char COL[][8] = {"#8686ff", "#ffff78", "#d7ff86", "#c286ff", "#ff86ff", "#ff86c2", "#ff8686", "#ffc286", "#c2ff86", "#86ffc2", "#86ffff", "#86c2ff"};
typedef struct Curve { Str id, label; uint32_t v0; } Curve;

/* the radar theme variables mermaid's styles read (themeVariables.radar.*); its config section's
 * radar keys do not reach the styles. legendBoxSize does nothing in mermaid (boxes are 12). */
static double rvar(const char var[static 1], double def, double lo, double hi) {
    double d;
    return dg_parse_num(dcfg_theme_var(var), &d) && isfinite(d) ? fmin(fmax(d, lo), hi) : def;
}

/* id or id["label"] at the front of s */
static void id_label(Str s[static 1], Str id[static 1], Str label[static 1]) {
    *s = str_trim(*s);
    size_t i = 0;
    while (i < s->n && s->p[i] != '[' && s->p[i] != ',' && s->p[i] != '{' && s->p[i] != ' ') i++;
    *id = (Str){.p = s->p, .n = i}, *label = *id;
    Str r = str_trim((Str){.p = s->p + i, .n = s->n - i});
    if (r.n && r.p[0] == '[') {
        const char *e = memchr(r.p, ']', r.n);
        if (e) {
            Str l = str_trim((Str){.p = r.p + 1, .n = (size_t)(e - r.p) - 1});
            if (l.n >= 2 && l.p[0] == '"' && l.p[l.n - 1] == '"') l = (Str){.p = l.p + 1, .n = l.n - 2};
            *label = l;
            r = (Str){.p = e + 1, .n = r.n - (size_t)(e + 1 - r.p)};
        }
    }
    *s = r;
}

static double axis_angle(size_t k, size_t na) { return 2 * M_PI * (double)k / (double)na - M_PI / 2; }

DIAG_FN(radar_render) {
    LineIt it = {.s = src, .n = n, .i = off};
    Str line;
    size_t lo;
    if (!dg_next_line(&it, &line, &lo)) return diag_fail(err_off, msg, off, "empty radar");
    VEC(Axis) ax = {};
    VEC(Curve) cv = {};
    VEC(double) vals = {};
    double vmax = NAN, vmin = 0;
    int ticks = 5;
    bool poly = false, legend = true;
    VEC(Str) raw = {}; /* curve bodies, resolved once all axes are known */
    while (dg_next_line(&it, &line, &lo)) {
        Str rest = line, w = dg_word(&rest);
        rest = str_trim(rest);
        if (str_eq(w, S("title"))) { title = rest; continue; }
        double d;
        if (str_eq(w, S("max"))) { if (!dg_parse_num(rest, &vmax)) return diag_fail(err_off, msg, lo, "bad max"); continue; }
        if (str_eq(w, S("min"))) { if (!dg_parse_num(rest, &vmin)) return diag_fail(err_off, msg, lo, "bad min"); continue; }
        if (str_eq(w, S("ticks"))) {
            if (!dg_parse_num(rest, &d) || d < 1 || d > 50) return diag_fail(err_off, msg, lo, "bad ticks");
            ticks = (int)d;
            continue;
        }
        if (str_eq(w, S("graticule"))) { poly = str_eq(rest, S("polygon")); continue; }
        if (str_eq(w, S("showLegend"))) { legend = !str_eq(rest, S("false")); continue; }
        if (str_eq(w, S("axis"))) {
            while (rest.n) {
                Axis x;
                id_label(&rest, &x.id, &x.label);
                if (!x.id.n) return diag_fail(err_off, msg, (size_t)(rest.p - src), "expected axis name");
                if (!VEC_PUSH(a, &ax, x)) return MMD_ERR_NOMEM;
                rest = str_trim(rest);
                if (rest.n && rest.p[0] == ',') rest = (Str){.p = rest.p + 1, .n = rest.n - 1};
                else if (rest.n) return diag_fail(err_off, msg, (size_t)(rest.p - src), "expected ','");
            }
            continue;
        }
        if (str_eq(w, S("curve"))) {
            Curve c = {};
            id_label(&rest, &c.id, &c.label);
            /* the label may be a bare multi-word name: everything up to '{' */
            const char *br = memchr(rest.p, '{', rest.n); /* after the label: a '{' inside it is text */
            if (!br || line.p[line.n - 1] != '}') return diag_fail(err_off, msg, lo, "expected {values}");
            if (c.label.p == c.id.p) c.id = c.label = str_trim((Str){.p = w.p + w.n, .n = (size_t)(br - w.p) - w.n});
            if (!c.id.n) return diag_fail(err_off, msg, lo, "curve needs a name");
            if (!VEC_PUSH(a, &cv, c) || !VEC_PUSH(a, &raw, ((Str){.p = br + 1, .n = (size_t)(line.p + line.n - 1 - br - 1)})))
                return MMD_ERR_NOMEM;
            continue;
        }
        return diag_fail(err_off, msg, lo, "unknown radar statement");
    }
    size_t na = ax.n;
    if (na < 1) return diag_fail(err_off, msg, off, "radar needs at least one axis");
    double dmax = -INFINITY;
    for (size_t c = 0; c < cv.n; c++) {
        cv.v[c].v0 = (uint32_t)vals.n;
        for (size_t k = 0; k < na; k++) if (!VEC_PUSH(a, &vals, vmin)) return MMD_ERR_NOMEM;
        Str b = raw.v[c];
        for (size_t k = 0; b.n || k == 0; k++) {
            const char *cm = memchr(b.p, ',', b.n);
            size_t L = cm ? (size_t)(cm - b.p) : b.n;
            Str e = str_trim((Str){.p = b.p, .n = L});
            b = cm ? (Str){.p = cm + 1, .n = b.n - L - 1} : (Str){};
            if (!e.n && !cm && k == 0) break;
            const char *col = memchr(e.p, ':', e.n);
            size_t slot = k;
            if (col) {
                Str key = str_trim((Str){.p = e.p, .n = (size_t)(col - e.p)});
                e = str_trim((Str){.p = col + 1, .n = e.n - (size_t)(col + 1 - e.p)});
                slot = SIZE_MAX;
                for (size_t q = 0; q < na; q++) if (str_eq(ax.v[q].id, key)) slot = q;
            }
            double d;
            if (!dg_parse_num(e, &d) || !isfinite(d)) d = 0; /* mermaid/mmdr: non-numeric -> 0 (centre) */
            if (slot < na) vals.v[cv.v[c].v0 + slot] = d;
            if (d > dmax) dmax = d;
        }
    }
    if (isnan(vmax)) vmax = dmax > vmin ? dmax : vmin + 1;
    if (vmax <= vmin) vmax = vmin + 1;
    constexpr double R = 250;
    constexpr double CX = 350;
    const double CO = rvar("radar.curveOpacity", 0.5, 0, 1), LF = rvar("radar.legendFontSize", 12, 1, 100);
    const double AF = rvar("radar.axisLabelFontSize", 12, 1, 100);
    double cy = (title.n ? 40 : 10) + 300, lgw = 0;
    if (legend) for (size_t c = 0; c < cv.n; c++) lgw = fmax(lgw, text_width(cv.v[c].label, LF) + 30);
    BBox bb = {0, 0, 700 + lgw, cy + 310};
    for (size_t k = 0; k < na; k++) { /* axis labels sit outside the graticule: grow to fit them */
        double c = cos(axis_angle(k, na)), s = sin(axis_angle(k, na));
        const char *anc = fabs(c) < 0.1 ? "middle" : c > 0 ? "start" : "end";
        BBox t = dg_tbox(ax.v[k].label, AF, AF * 1.5, CX + R * 1.05 * c + (fabs(c) < 0.1 ? 0 : c > 0 ? 4 : -4),
                         cy + R * 1.05 * s + s * 6, false, anc, TB_MIDDLE);
        bb_add(&bb, t.x0, t.y0, t.x1, t.y1);
    }
    if (legend)
        for (size_t c = 0; c < cv.n; c++) {
            BBox t = dg_tbox(cv.v[c].label, LF, LF * 1.5, CX + R + 68, cy - R + 20 * (double)c, false, "start", TB_MIDDLE);
            bb_add(&bb, t.x0, t.y0, t.x1, t.y1);
        }
    if (title.n) { BBox t = dg_tbox(title, 16, 24, CX, 22, false, "middle", TB_MIDDLE); bb_add(&bb, t.x0, t.y0, t.x1, t.y1); }
    if (!buf_reserve(out, 2048 + na * 300 + cv.n * (na * 60 + 300))) return MMD_ERR_NOMEM;
    char css[512];
    int cn = snprintf(css, sizeof css,
                      "#mermaid .gr{fill:#DEDEDE;fill-opacity:%g;stroke:#DEDEDE;stroke-width:%gpx;}"
                      "#mermaid .ax{stroke:#333;stroke-width:%gpx;}#mermaid .al{font-size:%gpx;fill:#333;}"
                      "#mermaid .cv{fill-opacity:%g;stroke-width:%gpx;}#mermaid .lg{font-size:%gpx;fill:#333;}"
                      "#mermaid .lb{fill-opacity:%g;}#mermaid .ttl{font-size:16px;fill:#333;font-weight:bold;}",
                      rvar("radar.graticuleOpacity", 0.3, 0, 1), rvar("radar.graticuleStrokeWidth", 1, 0, 50),
                      rvar("radar.axisStrokeWidth", 2, 0, 50), AF, CO, rvar("radar.curveStrokeWidth", 2, 0, 50), LF, CO);
    dg_head(out, bb, 4, "radar", (size_t)cn, css);
    for (int t = ticks; t >= 1; t--) {
        double r = R * t / ticks;
        if (!poly) {
            buf_lit(out, "<circle class=\"gr\" cx=\""); buf_num(out, CX); buf_lit(out, "\" cy=\""); buf_num(out, cy);
            buf_lit(out, "\" r=\""); buf_num(out, r); buf_lit(out, "\"/>");
        } else {
            buf_lit(out, "<path class=\"gr\" d=\"");
            for (size_t k = 0; k < na; k++) { buf_ch(out, k ? 'L' : 'M'); buf_pt(out, CX + r * cos(axis_angle(k, na)), cy + r * sin(axis_angle(k, na))); }
            buf_lit(out, "Z\"/>");
        }
    }
    for (size_t k = 0; k < na; k++) {
        double c = cos(axis_angle(k, na)), s = sin(axis_angle(k, na));
        dg_line(out, CX, cy, CX + R * c, cy + R * s, "ax");
        const char *anc = fabs(c) < 0.1 ? "middle" : c > 0 ? "start" : "end";
        dg_text(out, ax.v[k].label, AF, CX + R * 1.05 * c + (fabs(c) < 0.1 ? 0 : c > 0 ? 4 : -4), cy + R * 1.05 * s + s * 6, anc, "al");
    }
    double *P = ANEW(a, double, 2 * na);
    if (!P) return MMD_ERR_NOMEM;
    for (size_t c = 0; c < cv.n; c++) {
        const char *col = dcfg_pal("cScale", c % countof(COL), COL[c % countof(COL)]);
        for (size_t k = 0; k < na; k++) {
            double v = vals.v[cv.v[c].v0 + k], r = R * fmin(fmax((v - vmin) / (vmax - vmin), 0), 1);
            P[2 * k] = CX + r * cos(axis_angle(k, na)), P[2 * k + 1] = cy + r * sin(axis_angle(k, na));
        }
        buf_lit(out, "<path class=\"cv\" fill=\""); buf_cstr(out, col); buf_lit(out, "\" stroke=\"");
        buf_cstr(out, col); buf_lit(out, "\" d=\"M");
        buf_pt(out, P[0], P[1]);
        for (size_t k = 0; k < na; k++) { /* closed cardinal spline, tension 0.17 */
            size_t i0 = (k + na - 1) % na, i1 = k, i2 = (k + 1) % na, i3 = (k + 2) % na;
            constexpr double T = (1 - 0.17) / 6; /* d3 curveCardinalClosed.tension(0.17) */
            buf_ch(out, 'C');
            buf_pt(out, P[2 * i1] + (P[2 * i2] - P[2 * i0]) * T, P[2 * i1 + 1] + (P[2 * i2 + 1] - P[2 * i0 + 1]) * T); buf_ch(out, ' ');
            buf_pt(out, P[2 * i2] - (P[2 * i3] - P[2 * i1]) * T, P[2 * i2 + 1] - (P[2 * i3 + 1] - P[2 * i1 + 1]) * T); buf_ch(out, ' ');
            buf_pt(out, P[2 * i2], P[2 * i2 + 1]);
        }
        buf_lit(out, "Z\"/>");
    }
    if (legend)
        for (size_t c = 0; c < cv.n; c++) {
            const char *col = dcfg_pal("cScale", c % countof(COL), COL[c % countof(COL)]);
            double y = cy - R + 20 * (double)c;
            buf_lit(out, "<rect class=\"lb\" x=\""); buf_num(out, CX + R + 50); buf_lit(out, "\" y=\""); buf_num(out, y - 6);
            buf_lit(out, "\" width=\"12\" height=\"12\" fill=\""); buf_cstr(out, col);
            buf_lit(out, "\" stroke=\""); buf_cstr(out, col); buf_lit(out, "\"/>");
            dg_text(out, cv.v[c].label, LF, CX + R + 68, y, "start", "lg");
        }
    if (title.n) dg_text(out, title, 16, CX, 22, "middle", "ttl");
    buf_lit(out, "</svg>\n");
    return out->oom ? MMD_ERR_NOMEM : MMD_OK;
}
