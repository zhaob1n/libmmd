#include <math.h>
#include <stdlib.h>

#include "graph.h"
#include "rich.h"
#include "text.h"
#include "dcfg.h"

typedef struct Theme {
    const char *bg, *font, *text, *node_fill, *node_stroke, *line, *cluster_fill, *cluster_stroke, *label_bg, *marker;
} Theme;
/* colours follow mermaid's built-in themes (flowchart subset) */
static const Theme THEMES[] = {
    [MMD_THEME_DEFAULT] = {"white", MMD_FONT_FAMILY, "#333", "#ECECFF", "#9370DB",
                           "#333333", "#ffffde", "#aaaa33", "rgba(232,232,232,0.8)", "#333333"},
    [MMD_THEME_DARK] = {"#333", MMD_FONT_FAMILY, "#ccc", "#1f2020", "#cccccc",
                        "lightgrey", "#474949", "rgba(255,255,255,0.25)", "rgba(88,88,88,0.85)", "lightgrey"},
    [MMD_THEME_FOREST] = {"white", MMD_FONT_FAMILY, "#333", "#cde498", "#13540c",
                          "#000000", "#cdffb2", "#6eaa49", "rgba(232,232,232,0.8)", "#000000"},
    [MMD_THEME_NEUTRAL] = {"white", MMD_FONT_FAMILY, "#333", "#eee", "#999",
                           "#666", "#ffffde", "#999", "rgba(255,255,255,0.8)", "#666"},
};
static_assert(countof(THEMES) == MMD_THEME_NEUTRAL + 1, "theme table covers mmd_theme");


static void emit_css(Buf b[static 1], const Theme t[static 1], double fs) {
    buf_lit(b, "#mermaid{font-family:"); buf_cstr(b, t->font); buf_lit(b, ";font-size:"); buf_num(b, fs); buf_lit(b, "px;fill:"); buf_cstr(b, t->text); buf_lit(b, ";}");
    buf_lit(b, "#mermaid .node rect,#mermaid .node circle,#mermaid .node ellipse,#mermaid .node polygon,#mermaid .node path{fill:");
    buf_cstr(b, t->node_fill); buf_lit(b, ";stroke:"); buf_cstr(b, t->node_stroke); buf_lit(b, ";stroke-width:1px;}");
    buf_lit(b, "#mermaid .flowchart-link{stroke:"); buf_cstr(b, t->line); buf_lit(b, ";fill:none;stroke-width:1px;}#mermaid .thick{stroke-width:3.5px;}#mermaid .dotted{stroke-dasharray:3;}");
    buf_lit(b, "#mermaid .edgeLabel rect{fill:"); buf_cstr(b, t->label_bg); buf_lit(b, ";stroke:none;}");
    buf_lit(b, "#mermaid .cluster rect{fill:"); buf_cstr(b, t->cluster_fill); buf_lit(b, ";stroke:");
    buf_cstr(b, t->cluster_stroke); buf_lit(b, ";stroke-width:1px;}");
    buf_lit(b, "#mermaid .marker{fill:"); buf_cstr(b, t->marker); buf_lit(b, ";stroke:"); buf_cstr(b, t->marker); buf_lit(b, ";}");
    buf_lit(b, "#mermaid text{fill:"); buf_cstr(b, t->text); buf_lit(b, ";text-anchor:middle;dominant-baseline:central;}");
    buf_lit(b, "#mermaid .title{font-size:18px;}");
}

constexpr char ANIM_CSS[] =
    "#mermaid .edge-animation-fast{stroke-dasharray:9,5!important;stroke-dashoffset:900;animation:dash 50s linear infinite;stroke-linecap:round;}"
    "#mermaid .edge-animation-slow{stroke-dasharray:9,5!important;stroke-dashoffset:900;animation:dash 20s linear infinite;stroke-linecap:round;}"
    "@keyframes dash{to{stroke-dashoffset:0;}}";

constexpr char DEFS[] =
    "<defs>"
    "<marker id=\"mm-arrow-end\" class=\"marker\" viewBox=\"0 0 10 10\" refX=\"9\" refY=\"5\" "
    "markerUnits=\"userSpaceOnUse\" markerWidth=\"8\" markerHeight=\"8\" orient=\"auto\">"
    "<path d=\"M 0 0 L 10 5 L 0 10 z\" class=\"marker\"/></marker>"
    "<marker id=\"mm-arrow-start\" class=\"marker\" viewBox=\"0 0 10 10\" refX=\"1\" refY=\"5\" "
    "markerUnits=\"userSpaceOnUse\" markerWidth=\"8\" markerHeight=\"8\" orient=\"auto\">"
    "<path d=\"M 10 0 L 0 5 L 10 10 z\" class=\"marker\"/></marker>"
    "<marker id=\"mm-circle-end\" class=\"marker\" viewBox=\"0 0 10 10\" refX=\"9\" refY=\"5\" "
    "markerUnits=\"userSpaceOnUse\" markerWidth=\"10\" markerHeight=\"10\" orient=\"auto\">"
    "<circle cx=\"5\" cy=\"5\" r=\"4\" class=\"marker\"/></marker>"
    "<marker id=\"mm-circle-start\" class=\"marker\" viewBox=\"0 0 10 10\" refX=\"1\" refY=\"5\" "
    "markerUnits=\"userSpaceOnUse\" markerWidth=\"10\" markerHeight=\"10\" orient=\"auto\">"
    "<circle cx=\"5\" cy=\"5\" r=\"4\" class=\"marker\"/></marker>"
    "<marker id=\"mm-cross-end\" class=\"marker\" viewBox=\"0 0 11 11\" refX=\"10\" refY=\"5.5\" "
    "markerUnits=\"userSpaceOnUse\" markerWidth=\"11\" markerHeight=\"11\" orient=\"auto\">"
    "<path d=\"M 1 1 L 10 10 M 10 1 L 1 10\" class=\"marker\" style=\"stroke-width:2px\"/></marker>"
    "<marker id=\"mm-cross-start\" class=\"marker\" viewBox=\"0 0 11 11\" refX=\"1\" refY=\"5.5\" "
    "markerUnits=\"userSpaceOnUse\" markerWidth=\"11\" markerHeight=\"11\" orient=\"auto\">"
    "<path d=\"M 1 1 L 10 10 M 10 1 L 1 10\" class=\"marker\" style=\"stroke-width:2px\"/></marker>"
    "</defs>";

/* emit css list "a:b,c:d" as "a:b;c:d" ; text=true picks color->fill only */
static void css_out(Buf b[static 1], Str css, bool text) {
    size_t i = 0;
    while (i < css.n) {
        size_t st = i;
        int depth = 0;
        while (i < css.n && !(css.p[i] == ',' && depth == 0) && css.p[i] != ';') {
            if (css.p[i] == '(') depth++;
            else if (css.p[i] == ')') depth--;
            i++;
        }
        Str decl = str_trim((Str){.p = css.p + st, .n = i - st});
        i++;
        if (!decl.n) continue;
        bool is_color = str_starts(decl, S("color"));
        if (text) {
            if (!is_color) continue;
            const char *c = memchr(decl.p, ':', decl.n);
            if (!c) continue;
            buf_lit(b, "fill:");
            buf_xml(b, str_trim((Str){.p = c + 1, .n = decl.n - (size_t)(c + 1 - decl.p)}));
            buf_ch(b, ';');
        } else {
            if (is_color) continue;
            buf_xml(b, decl);
            buf_ch(b, ';');
        }
    }
}

/* mermaid appends the styles of every classDef with this name, in order */
static void apply_classdef(Buf b[static 1], const Graph g[static 1], Str name, bool text) {
    for (size_t i = 0; i < g->classdefs.n; i++)
        if (str_eq(g->classdefs.v[i].name, name)) css_out(b, g->classdefs.v[i].css, text);
}

/* a self-loop on a hidden (subgraph-ref) node has no place to draw: skip it in bbox, path and label alike */
static bool hidden_self_loop(const Graph g[static 1], size_t e) {
    int32_t v = g->efrom[e];
    return v != NONE && v == g->eto[e] && (g->nflags[v] & NF_HIDDEN);
}
static bool synth_self_loop(const Graph g[static 1], size_t e) {
    int32_t v = g->efrom[e];
    return v != NONE && v == g->eto[e] && !(g->nflags[v] & NF_HIDDEN) && !(g->eflags[e] & EF_LOOPPTS);
}

void flow_style_attr(Buf b[restrict static 1], const Graph g[restrict static 1], Str classes, Str style, bool text, bool node) {
    size_t mark = b->n;
    buf_lit(b, " style=\"");
    size_t body = b->n;
    if (node) apply_classdef(b, g, S("default"), text);
    Str cl = classes;
    while (cl.n) {
        const char *sp = memchr(cl.p, ' ', cl.n);
        size_t len = sp ? (size_t)(sp - cl.p) : cl.n;
        apply_classdef(b, g, (Str){.p = cl.p, .n = len}, text);
        cl.p += len; cl.n -= len;
        if (cl.n) cl.p++, cl.n--;
    }
    css_out(b, style, text);
    if (b->n == body) { b->n = mark; return; }
    buf_ch(b, '"');
}

bool flow_text_style_open(Buf b[restrict static 1], const Graph g[restrict static 1], Str classes, Str style) {
    size_t mark = b->n;
    buf_lit(b, "<g");
    size_t body = b->n;
    flow_style_attr(b, g, classes, style, true, true);
    if (b->n == body) { b->n = mark; return false; }
    buf_ch(b, '>');
    return true;
}

static void text_lines(Buf b[restrict static 1], Str lab, double fs, double cx, double cy, const char *restrict cls) {
    unsigned k = 0;
    size_t pos = 0;
    Str ln;
    if (lab.n && lab.p[0] == RICH_MD) lab.p++, lab.n--;
    if (!lab.n) return;
    while (label_next_line(lab, &pos, &ln)) k++;
    if (!k) return;
    bool rich = rich_needed(lab), bold = false, ital = false;
    double lh = fs * 1.5, y = cy - (k - 1) * lh / 2;
    buf_lit(b, "<text");
    if (cls) { buf_lit(b, " class=\""); buf_cstr(b, cls); buf_ch(b, '"'); }
    if (k == 1) {
        buf_lit(b, " x=\""); buf_num(b, cx); buf_lit(b, "\" y=\""); buf_num(b, y); buf_lit(b, "\">");
        if (rich) rich_emit_line(b, lab, &bold, &ital); else buf_xml(b, lab);
        buf_lit(b, "</text>");
        return;
    }
    buf_ch(b, '>');
    pos = 0;
    while (label_next_line(lab, &pos, &ln)) {
        buf_lit(b, "<tspan x=\""); buf_num(b, cx); buf_lit(b, "\" y=\""); buf_num(b, y); buf_lit(b, "\">");
        if (rich) rich_emit_line(b, ln, &bold, &ital); else buf_xml(b, ln);
        buf_lit(b, "</tspan>");
        y += lh;
    }
    buf_lit(b, "</text>");
}

static void pt(Buf b[static 1], double x, double y) { buf_pt(b, x, y); }
static void poly(Buf b[restrict static 1], size_t n, const double xy[restrict static 2 * n]) {
    buf_lit(b, "<polygon points=\"");
    for (size_t i = 0; i < n; i++) { if (i) buf_ch(b, ' '); pt(b, xy[2 * i], xy[2 * i + 1]); }
    buf_ch(b, '"');
}

static void node_shape(Buf b[restrict static 1], const Graph g[restrict static 1], size_t v) {
    double w = g->nw[v], h = g->nh[v], hw = w / 2, hh = h / 2;
    switch (g->nshape[v]) {
    case SH_RECT: case SH_ROUND: case SH_STADIUM: case SH_SUBROUTINE: {
        double rx = g->nshape[v] == SH_ROUND ? 5 : g->nshape[v] == SH_STADIUM ? hh : 0;
        buf_lit(b, "<rect x=\""); buf_num(b, -hw); buf_lit(b, "\" y=\""); buf_num(b, -hh);
        buf_lit(b, "\" width=\""); buf_num(b, w); buf_lit(b, "\" height=\""); buf_num(b, h); buf_ch(b, '"');
        if (rx > 0) { buf_lit(b, " rx=\""); buf_num(b, rx); buf_lit(b, "\" ry=\""); buf_num(b, rx); buf_ch(b, '"'); }
        break;
    }
    case SH_CYLINDER: {
        double rx = hw, ry = rx / (2.5 + w / 50), body = h - 2 * ry;
        buf_lit(b, "<path d=\"M"); pt(b, -hw, -hh + ry);
        buf_lit(b, "a"); pt(b, rx, ry); buf_lit(b, " 0 0 0 "); pt(b, w, 0);
        buf_lit(b, "a"); pt(b, rx, ry); buf_lit(b, " 0 0 0 "); pt(b, -w, 0);
        buf_lit(b, "l0,"); buf_num(b, body);
        buf_lit(b, "a"); pt(b, rx, ry); buf_lit(b, " 0 0 0 "); pt(b, w, 0);
        buf_lit(b, "l0,"); buf_num(b, -body); buf_ch(b, '"');
        break;
    }
    case SH_CIRCLE: case SH_DCIRCLE:
        buf_lit(b, "<circle r=\""); buf_num(b, hw); buf_ch(b, '"');
        break;
    case SH_ASYM: { double p[] = {-hw, -hh, hw, -hh, hw, hh, -hw, hh, -hw + h / 4, 0}; poly(b, 5, p); break; }
    case SH_RHOMBUS: { double p[] = {0, -hh, hw, 0, 0, hh, -hw, 0}; poly(b, 4, p); break; }
    case SH_HEXAGON: { double f = h / 4; double p[] = {-hw + f, -hh, hw - f, -hh, hw, 0, hw - f, hh, -hw + f, hh, -hw, 0}; poly(b, 6, p); break; }
    case SH_LEAN_R: { double d = h / 3; double p[] = {-hw + d, -hh, hw, -hh, hw - d, hh, -hw, hh}; poly(b, 4, p); break; }
    case SH_LEAN_L: { double d = h / 3; double p[] = {-hw, -hh, hw - d, -hh, hw, hh, -hw + d, hh}; poly(b, 4, p); break; }
    case SH_TRAP: { double d = h / 3; double p[] = {-hw + d, -hh, hw - d, -hh, hw, hh, -hw, hh}; poly(b, 4, p); break; }
    case SH_TRAP_ALT: { double d = h / 3; double p[] = {-hw, -hh, hw, -hh, hw - d, hh, -hw + d, hh}; poly(b, 4, p); break; }
    case SH_DOC: buf_lit(b, "<path d=\""); flow_doc_d(b, 0, 0, w, h); buf_ch(b, '"'); break;
    default: break;
    }
    flow_style_attr(b, g, g->nclass[v], g->nstyle[v], false, true);
    buf_lit(b, "/>");
    if (g->nshape[v] == SH_DCIRCLE) {
        buf_lit(b, "<circle r=\""); buf_num(b, hw - 5); buf_ch(b, '"');
        flow_style_attr(b, g, g->nclass[v], g->nstyle[v], false, true);
        buf_lit(b, "/>");
    } else if (g->nshape[v] == SH_SUBROUTINE) {
        for (int s = -1; s <= 1; s += 2) {
            buf_lit(b, "<path d=\"M"); pt(b, s * (hw - 8), -hh); buf_lit(b, "V"); buf_num(b, hh); buf_ch(b, '"');
            flow_style_attr(b, g, g->nclass[v], g->nstyle[v], false, true);
            buf_lit(b, "/>");
        }
    }
}

void flow_doc_d(Buf b[static 1], double cx, double cy, double w, double h) {
    double hw = w / 2, top = cy - h / 2, amp = h / 6, base = top + h * 5 / 6, in = w * 0.045;
    buf_ch(b, 'M'); pt(b, cx - hw, top); buf_ch(b, 'L'); pt(b, cx - hw, base);
    for (int i = 1; i <= 40; i++) { /* 0.8 of a sine period across the bottom */
        double t = i / 40.0;
        buf_ch(b, 'L'); pt(b, cx - hw + t * w, base + amp * sin(2 * M_PI * 0.8 * t));
    }
    buf_ch(b, 'L'); pt(b, cx + hw, top); buf_lit(b, "Z");
    buf_ch(b, 'M'); pt(b, cx - hw + in, top); buf_ch(b, 'L'); pt(b, cx - hw + in, base + amp * 0.6);
}

uint8_t flow_curve_kind(Str c) {
    if (str_eq(c, S("linear"))) return CURVE_LINEAR;
    if (str_eq(c, S("step"))) return CURVE_STEP;
    if (str_eq(c, S("stepBefore"))) return CURVE_STEP_BEFORE;
    if (str_eq(c, S("stepAfter"))) return CURVE_STEP_AFTER;
    if (str_eq(c, S("cardinal")) || str_eq(c, S("catmullRom"))) return CURVE_CARDINAL;
    return CURVE_BASIS; /* basis, natural, monotoneX/Y, bumpX/Y: smooth fallback */
}

/* d3 curveLinear / curveStep* / curveCardinal(tension 0) */
static void other_path(Buf b[static 1], uint8_t kind, size_t n, const double P[static 2 * n]) {
    if (!n) return;
    buf_ch(b, 'M'); pt(b, P[0], P[1]);
    for (size_t i = 1; i < n; i++) {
        double px = P[2 * i - 2], py = P[2 * i - 1], x = P[2 * i], y = P[2 * i + 1];
        switch (kind) {
        case CURVE_STEP: {
            double mx = (px + x) / 2;
            buf_ch(b, 'L'); pt(b, mx, py); buf_ch(b, 'L'); pt(b, mx, y); break;
        }
        case CURVE_STEP_BEFORE: buf_ch(b, 'L'); pt(b, px, y); break;
        case CURVE_STEP_AFTER: buf_ch(b, 'L'); pt(b, x, py); break;
        case CURVE_CARDINAL: {
            /* Catmull-Rom-style tangents (k = 1/6 of the neighbour chord), clamped at the ends */
            double ax = i >= 2 ? P[2 * i - 4] : px, ay = i >= 2 ? P[2 * i - 3] : py;
            double bx = i + 1 < n ? P[2 * i + 2] : x, by = i + 1 < n ? P[2 * i + 3] : y;
            buf_ch(b, 'C'); pt(b, px + (x - ax) / 6, py + (y - ay) / 6);
            buf_ch(b, ' '); pt(b, x - (bx - px) / 6, y - (by - py) / 6);
            buf_ch(b, ' '); pt(b, x, y);
            continue;
        }
        default: break;
        }
        buf_ch(b, 'L'); pt(b, x, y);
    }
}

static const char *marker_name(Arrow a, bool end) {
    switch (a) {
    case AH_ARROW: return end ? "mm-arrow-end" : "mm-arrow-start";
    case AH_CIRCLE: return end ? "mm-circle-end" : "mm-circle-start";
    case AH_CROSS: return end ? "mm-cross-end" : "mm-cross-start";
    default: return nullptr;
    }
}


mmd_status flow_svg(const Graph g[restrict static 1], Buf b[restrict static 1]) {
    double fs = g->font_size;
    BBox bb = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (size_t v = 0; v < g->nn; v++) {
        if (g->nflags[v] & NF_HIDDEN) continue;
        bb_add(&bb, g->nx[v] - g->nw[v] / 2, g->ny[v] - g->nh[v] / 2, g->nx[v] + g->nw[v] / 2, g->ny[v] + g->nh[v] / 2);
    }
    for (size_t s = 0; s < g->ns; s++)
        if (g->sw[s] > 0) bb_add(&bb, g->sx[s], g->sy[s], g->sx[s] + g->sw[s], g->sy[s] + g->sh[s]);
    for (size_t e = 0; e < g->ne; e++) {
        bool hidden_self = hidden_self_loop(g, e);
        if (!hidden_self) {
            const double *P = g->pts.v + g->eptoff[e];
            for (uint32_t i = 0; i < g->eptn[e]; i++) bb_add(&bb, P[2 * i], P[2 * i + 1], P[2 * i], P[2 * i + 1]);
        }
        if (g->elw[e] > 0 && !hidden_self && (g->eptn[e] || g->efrom[e] == g->eto[e]))
            bb_add(&bb, g->elx[e] - g->elw[e] / 2, g->ely[e] - g->elh[e] / 2, g->elx[e] + g->elw[e] / 2, g->ely[e] + g->elh[e] / 2);
        if (synth_self_loop(g, e)) {
            int32_t v = g->efrom[e];
            unsigned k = 0; /* same nesting index as the drawn loop; include its control polygon */
            for (size_t f = 0; f < e; f++) k += g->efrom[f] == v && g->eto[f] == v;
            double x = g->nx[v] + g->nw[v] / 2, q = g->nh[v] / 4 + selfloop_u(k);
            bb_add(&bb, x, g->ny[v] - q, x + selfloop_r(k), g->ny[v] + q);
        }
    }
    if (bb.x0 == INFINITY) bb = (BBox){0, 0, 0, 0};
    double title_h = g->title.n ? 30 : 0;
    double m = 8, vx = bb.x0 - m, vy = bb.y0 - m - title_h, vw = bb.x1 - bb.x0 + 2 * m, vh = bb.y1 - bb.y0 + 2 * m + title_h;

    buf_lit(b, "<svg xmlns=\"http://www.w3.org/2000/svg\" id=\"mermaid\" class=\"flowchart\" width=\"");
    buf_num(b, vw); buf_lit(b, "\" height=\""); buf_num(b, vh);
    buf_lit(b, "\" viewBox=\""); buf_num(b, vx); buf_ch(b, ' '); buf_num(b, vy); buf_ch(b, ' ');
    buf_num(b, vw); buf_ch(b, ' '); buf_num(b, vh);
    buf_lit(b, "\" role=\"graphics-document document\" aria-roledescription=\"flowchart-v2");
    dcfg_svg_aria(b); /* closes the tag; <title>/<desc> from accTitle/accDescr */
    buf_lit(b, "<style>");
    const Theme *th = &THEMES[g->theme <= MMD_THEME_NEUTRAL && g->theme ? g->theme : MMD_THEME_DEFAULT];
    emit_css(b, th, fs);
    dcfg_theme_css(b, "flowchart"); /* themeVariables overrides, same table as the other diagrams */
    for (size_t e = 0; e < g->ne; e++) if (g->eflags[e] & EF_ANIM) { buf_lit(b, ANIM_CSS); break; }
    buf_lit(b, "</style>");
    buf_lit(b, DEFS);
    buf_lit(b, "<rect x=\""); buf_num(b, vx); buf_lit(b, "\" y=\""); buf_num(b, vy);
    buf_lit(b, "\" width=\""); buf_num(b, vw); buf_lit(b, "\" height=\""); buf_num(b, vh);
    buf_lit(b, "\" fill=\"");
    Str bgv = dcfg_tv("background");
    if (bgv.n) buf_str(b, bgv); else buf_cstr(b, th->bg);
    buf_lit(b, "\"/>");
    if (g->title.n) text_lines(b, g->title, 18, (bb.x0 + bb.x1) / 2, bb.y0 - title_h / 2, "title");
    buf_lit(b, "<g class=\"root\"><g class=\"clusters\">");
    /* parents before children */
    for (size_t s = 0; s < g->ns; s++) {
        if (g->sw[s] <= 0) continue;
        buf_lit(b, "<g class=\"cluster"); if (g->sclass[s].n) { buf_ch(b, ' '); buf_xml(b, g->sclass[s]); }
        buf_lit(b, "\" id=\""); buf_xml(b, g->sid[s]); buf_lit(b, "\"><rect x=\"");
        buf_num(b, g->sx[s]); buf_lit(b, "\" y=\""); buf_num(b, g->sy[s]);
        buf_lit(b, "\" width=\""); buf_num(b, g->sw[s]); buf_lit(b, "\" height=\""); buf_num(b, g->sh[s]); buf_ch(b, '"');
        flow_style_attr(b, g, g->sclass[s], g->sstyle[s], false, false);
        buf_lit(b, "/>");
        text_lines(b, g->stitle[s], fs, g->stx ? g->stx[s] : g->sx[s] + g->sw[s] / 2, g->sy[s] + 12, "cluster-label");
        buf_lit(b, "</g>");
    }
    buf_lit(b, "</g><g class=\"edgePaths\">");
    Str lsdef = {};
    for (size_t i = 0; i < g->linkstyles.n; i++) if (g->linkstyles.v[i].idx < 0) lsdef = g->linkstyles.v[i].css;
    for (size_t e = 0; e < g->ne; e++) {
        if (g->estroke[e] == ST_INVISIBLE) continue;
        bool self = synth_self_loop(g, e);
        if (hidden_self_loop(g, e)) continue;
        if (!g->eptn[e] && !self) continue;
        buf_lit(b, "<path id=\"");
        if (g->eid && g->eid[e].n) buf_xml(b, g->eid[e]);
        else {
            buf_lit(b, "L_"); buf_xml(b, g->nid[g->efrom[e]]); buf_ch(b, '_');
            buf_xml(b, g->nid[g->eto[e]]); buf_ch(b, '_'); buf_int(b, (int64_t)e);
        }
        buf_lit(b, "\" class=\"flowchart-link");
        if (g->estroke[e] == ST_THICK) buf_lit(b, " thick");
        else if (g->estroke[e] == ST_DOTTED) buf_lit(b, " dotted");
        if (g->eflags[e] & EF_ANIM)
            buf_cstr(b, (g->eflags[e] & EF_ANIM_SLOW) ? " edge-animation-slow" : " edge-animation-fast");
        buf_lit(b, "\" d=\"");
        if (self) {
            int32_t v = g->efrom[e];
            unsigned k = 0; /* nest repeated self-loops so they stay distinct */
            for (size_t f = 0; f < e; f++) k += g->efrom[f] == v && g->eto[f] == v;
            double x = g->nx[v] + g->nw[v] / 2, y = g->ny[v], q = g->nh[v] / 4, r = selfloop_r(k), u = selfloop_u(k);
            buf_ch(b, 'M'); pt(b, x, y - q);
            buf_ch(b, 'C'); pt(b, x + r, y - q - u); buf_ch(b, ' '); pt(b, x + r, y + q + u);
            buf_ch(b, ' '); pt(b, x, y + q);
        } else if (g->curve != CURVE_BASIS) other_path(b, g->curve, g->eptn[e], g->pts.v + g->eptoff[e]);
        else dg_basis(b, g->eptn[e], g->pts.v + g->eptoff[e]);
        buf_ch(b, '"');
        {
            size_t mark = b->n;
            buf_lit(b, " style=\"");
            size_t body = b->n;
            css_out(b, lsdef, false);
            for (size_t i = 0; i < g->linkstyles.n; i++)
                if (g->linkstyles.v[i].idx == (int32_t)e) css_out(b, g->linkstyles.v[i].css, false);
            if (b->n == body) b->n = mark;
            else buf_ch(b, '"');
        }
        const char *ms = marker_name(g->estart[e], false), *me = marker_name(g->eend[e], true);
        if (ms) { buf_lit(b, " marker-start=\"url(#"); buf_cstr(b, ms); buf_lit(b, ")\""); }
        if (me) { buf_lit(b, " marker-end=\"url(#"); buf_cstr(b, me); buf_lit(b, ")\""); }
        buf_lit(b, "/>");
    }
    buf_lit(b, "</g><g class=\"edgeLabels\">");
    for (size_t e = 0; e < g->ne; e++) {
        if (!g->elabel[e].n || g->estroke[e] == ST_INVISIBLE) continue;
        if (hidden_self_loop(g, e)) continue;
        if (!g->eptn[e] && g->efrom[e] != g->eto[e]) continue;
        double x = g->elx[e], y = g->ely[e], w = g->elw[e], h = g->elh[e];
        buf_lit(b, "<g class=\"edgeLabel\"><rect class=\"background\" x=\""); buf_num(b, x - w / 2);
        buf_lit(b, "\" y=\""); buf_num(b, y - h / 2); buf_lit(b, "\" width=\""); buf_num(b, w);
        buf_lit(b, "\" height=\""); buf_num(b, h); buf_lit(b, "\"/>");
        text_lines(b, g->elabel[e], fs, x, y, nullptr);
        buf_lit(b, "</g>");
    }
    buf_lit(b, "</g><g class=\"nodes\">");
    for (size_t v = 0; v < g->nn; v++) {
        if (g->nflags[v] & NF_HIDDEN) continue;
        buf_lit(b, "<g class=\"node default");
        if (g->nclass[v].n) { buf_ch(b, ' '); buf_xml(b, g->nclass[v]); }
        buf_lit(b, "\" id=\"flowchart-"); buf_xml(b, g->nid[v]); buf_ch(b, '-'); buf_int(b, (int64_t)v);
        buf_lit(b, "\" transform=\"translate("); pt(b, g->nx[v], g->ny[v]); buf_lit(b, ")\">");
        node_shape(b, g, v);
        size_t mark = b->n;
        text_lines(b, g->nlabel[v], fs, 0, 0, "nodeLabel");
        /* inject text colour if class/style specifies color: */
        if (b->n > mark) {
            AUTO_BUF Buf tmp = {};
            flow_style_attr(&tmp, g, g->nclass[v], g->nstyle[v], true, true);
            if (tmp.oom) return MMD_ERR_NOMEM;
            if (tmp.n) {
                /* insert after "<text" */
                if (!buf_reserve(b, tmp.n)) return MMD_ERR_NOMEM;
                memmove(b->p + mark + 5 + tmp.n, b->p + mark + 5, b->n - mark - 5);
                memcpy(b->p + mark + 5, tmp.p, tmp.n);
                b->n += tmp.n;
            }
        }
        buf_lit(b, "</g>");
    }
    buf_lit(b, "</g></g></svg>\n");
    return b->oom ? MMD_ERR_NOMEM : MMD_OK;
}
