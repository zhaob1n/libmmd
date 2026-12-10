/* Shared helpers for diagram types that reuse the layered layout (state, class, er, mindmap...).
 * Builds a Graph directly (no flowchart parser), lets callers pre-size nodes (NF_FIXED),
 * and provides small SVG primitives. Owned by the diagram-types work; flow_* files untouched. */
#ifndef MMD_DGRAPH_H
#define MMD_DGRAPH_H
#include "graph.h"

void dg_init(Graph g[static 1], Arena A[static 1], Dir dir, double fs);
/* intern node by id; NONE on OOM. *fresh set when created now (may be nullptr). */
[[nodiscard]] int32_t dg_node(Graph g[static 1], Str id, bool *fresh);
static inline void dg_size(Graph g[static 1], int32_t v, double w, double h) {
    g->nw[v] = w;
    g->nh[v] = h;
    g->nflags[v] |= NF_FIXED;
}
[[nodiscard]] int32_t dg_edge(Graph g[static 1], int32_t a, int32_t b, Str label);
[[nodiscard]] int32_t dg_cluster(Graph g[static 1], Str id, Str title, int32_t parent);

/* ---- SVG ---- */
constexpr BBox BB_EMPTY = {.x0 = 1e300, .y0 = 1e300, .x1 = -1e300, .y1 = -1e300};
/* bbox of laid-out nodes, edge points, edge labels and clusters */
BBox dg_bbox(const Graph g[static 1]);
/* filled 10-long arrowhead at tip, pointing away from from; half = half the base width */
void dg_arrowhead(Buf b[restrict static 1], const char cls[restrict static 1], const double tip[restrict static 2],
                  const double from[restrict static 2], double half);
/* path data for edge e (basis curve, or a loop for self edges) */
void dg_edge_d(Buf b[restrict static 1], const Graph g[restrict static 1], size_t e);
/* centred multi-line text; anchor "middle"/"start"/"end"; cls may be nullptr */
void dg_text(Buf b[restrict static 1], Str s, double fs, double x, double cy, const char anchor[restrict static 1],
             const char *restrict cls);
/* dg_text with an explicit row pitch (font size comes from the class) */
void dg_text_lh(Buf b[restrict static 1], Str s, double lh, double x, double cy, const char anchor[restrict static 1],
                const char *restrict cls);
/* svg root with viewBox, <style>, white background */
void dg_head(Buf b[restrict static 1], BBox bb, double margin, const char kind[restrict static 1], size_t ncss,
             const char css[restrict ncss]);
/* lower-level svg head pieces (dg_head is built from them): the opening <svg> tag for the explicit
 * viewBox rect (x,y,w,h), class cls, aria-roledescription suffix aria (dcfg_svg_aria closes the tag
 * and writes <title>/<desc>), then the caller's <style>… body or defs; and the background rect
 * (empty fill => "white") */
void dg_svg_open(Buf b[restrict static 1], double x, double y, double w, double h, const char cls[restrict static 1],
                 const char aria[restrict static 1]);
void dg_svg_bg(Buf b[restrict static 1], double x, double y, double w, double h, Str fill);
#define DG_HEAD(b, bb, m, kind, css) dg_head((b), (bb), (m), (kind), sizeof(css) - 1, (css))
void dg_rect(Buf b[restrict static 1], double x, double y, double w, double h, double rx, const char *restrict cls);
void dg_line(Buf b[restrict static 1], double x1, double y1, double x2, double y2, const char *restrict cls);

/* tiny line scanner shared by line-oriented diagram parsers */
typedef struct LineIt {
    const char *s;
    size_t n, i;
    bool keep_tail; /* keep a trailing ` %%…` and ';' (sankey: mermaid's CSV grammar has neither) */
} LineIt;
/* next non-empty, non-comment trimmed line; *off = offset of its first byte */
[[nodiscard]] bool dg_next_line(LineIt it[static 1], Str line[static 1], size_t off[static 1]);
/* indentation (columns, tab = 4) of the raw line starting at offset off */
unsigned dg_indent(const LineIt it[static 1], size_t off);
Str dg_word(Str s[static 1]);
/* trim, then drop one pair of matching outer quotes: '"' always, '\'' too when apos */
static inline Str dg_unquote(Str s, bool apos) {
    s = str_trim(s);
    if (s.n >= 2 && (s.p[0] == '"' || (apos && s.p[0] == '\'')) && s.p[s.n - 1] == s.p[0]) s = (Str){.p = s.p + 1, .n = s.n - 2};
    return s;
}
/* direction word, TB if unknown */
static inline Dir dg_dir(Str d) {
    Dir r;
    return graph_dir(d, &r) ? r : DIR_TB;
}
/* ---- mermaid 12's neo look (agentflow, usecase) ---- */
typedef struct NeoColor { const char *stroke, *fill; } NeoColor;
/* slot i of the redux-color palette */
NeoColor dg_redux(size_t i);
/* <defs>: drop shadow `neo-shadow` and markers dg_neo_marker() names (classes mk, mkx, mke) */
void dg_neo_defs(Buf b[static 1]);
const char *dg_neo_marker(Arrow a, bool end);
/* CSS for those marker classes and the grey edge-label plate (class elbl) */
#define DG_NEO_CSS                                                                                             \
    "#mermaid .mk{fill:#000000;stroke:#000000;stroke-width:1;}#mermaid .mkx{fill:none;stroke:#000000;stroke-width:2;}" \
    "#mermaid .mke{fill:#ffffff;stroke:#000000;stroke-width:1;}#mermaid .elbl{fill:#cccccc;}"
/* per edge end (2e: from, 2e+1: to), an offset that spreads the ends sharing a node face; nullptr on OOM */
double *dg_ports(const Graph g[static 1]);
/* path data of edge e routed orthogonally between the facing sides of its ends (moved by dg_ports'
 * offsets when given), corners rounded; mid = the point halfway along it (label anchor).
 * false (nothing written) for self-loops */
[[nodiscard]] bool dg_ortho_d(Buf b[restrict static 1], const Graph g[restrict static 1], size_t e, const double *ports,
                              double mid[restrict static 2]);
/* user-supplied CSS value safe to splice into a style attribute */
static inline bool dg_css_ok(Str v) {
    if (!v.n || v.n > 40) return false;
    for (size_t i = 0; i < v.n; i++) if (strchr(";{}<>\"'\\", v.p[i])) return false;
    return true;
}
/* classDef body into a style attribute: ',' separates declarations, '"' '<' '&' are dropped */
void dg_css_put(Buf b[static 1], Str css);
/* emit a css list "a:b,c:d" as "a:b;c:d" (buf_xml-escaped, declarations trimmed, ',' inside (...)
 * kept); text=true picks the color declarations only, as fill:. NOTE this is flowchart's escaping:
 * dg_css_put above (drop '"' '<' '&', ',' -> ';', no trimming/trailing ';') is NOT the same, so
 * d_state/d_er class CSS cannot adopt this byte-identically */
void dg_css_out(Buf b[static 1], Str css, bool text);
/* the CSS of a space-separated class list from Graph.classdefs, in order (every classDef with a
 * listed name, via dg_css_out); the class loop of flow_style_attr generalised */
void dg_class_css(Buf b[static 1], const Graph g[restrict static 1], Str classes, bool text);
[[nodiscard]] bool dg_parse_num(Str s, double out[static 1]);
/* ---- free-form (non-graph) renderers: draw into a body Buf while growing a BBox ---- */
typedef enum TBase { TB_ALPHA, TB_MIDDLE, TB_HANG } TBase;
/* mermaid drawMultilineText: lines ('\n' or <br>) as tspans, first at y (block centred when
 * centre is true); grows *bb (nullable) with an estimated text box. Returns the line count. */
unsigned dg_tspans(Buf b[restrict static 1], BBox *restrict bb, Str s, double fs, double lh, double x, double y, bool centre,
                   const char anchor[restrict static 1], TBase base, const char *restrict cls);
/* estimated bbox of such a text block (same arguments) */
BBox dg_tbox(Str s, double fs, double lh, double x, double y, bool centre, const char anchor[static 1], TBase base);
/* greedy word wrap at maxc characters per line (mermaid wrapText), '\n'-joined; {} on OOM */
[[nodiscard]] Str dg_wrapc(Arena a[static 1], Str s, size_t maxc);
/* svg head for bb + margin, then body, then </svg>; frees body */
mmd_status dg_finish(Buf out[restrict static 1], Buf body[restrict static 1], BBox bb, double m,
                                   const char kind[restrict static 1], size_t ncss, const char css[restrict ncss]);
#define DG_FINISH(o, body, bb, m, kind, css) dg_finish((o), (body), (bb), (m), (kind), sizeof(css) - 1, (css))

/* opening <text> tag (caller writes the content and "</text>") */
void dg_text_open(Buf b[restrict static 1], double x, double cy, const char anchor[restrict static 1], const char *restrict cls);
/* rect with explicit fill (nullptr = class only) */
void dg_rect_fill(Buf b[restrict static 1], double x, double y, double w, double h, double rx, const char *restrict cls,
                  const char *restrict fill);
/* normalise (<br>, quotes) then greedily word-wrap to maxw; nullptr-safe: returns {} on OOM */
[[nodiscard]] Str dg_wrap(Arena a[static 1], Str raw, double fs, double maxw);
[[nodiscard]] Str dg_wrapf(Arena a[static 1], Str raw, double fs, double maxw, double (*meas)(Str, double));
/* greedy word-wrap of an already-normalised string to maxw (no label_normalize); {} on OOM */
[[nodiscard]] Str dg_wrap_lines(Arena a[static 1], Str s, double fs, double maxw, double (*meas)(Str, double));
/* Liang-Barsky: parametric interval [t0,t1] (t[0],t[1]) of segment (x0,y0)->(x1,y1) inside the box
 * (bx0,by0)-(bx1,by1) (corners in any order); false, t untouched, when the segment misses the box */
[[nodiscard]] bool seg_box_clip(double x0, double y0, double x1, double y1, double bx0, double by0, double bx1,
                                double by1, double t[static 2]);
/* Split a Name[label]:::cls reference into its parts (all trimmed; absent parts are {}):
 *   ref   := ws id ( ws '[' label ']' )? ( ':::' cls )? ws
 *   id    := everything before '[' or ':::' or the end (may contain spaces; callers validate)
 *   label := up to the first ']' outside double quotes, one pair of outer '"' stripped;
 *            an unclosed '[' takes the rest as the label and there is no cls
 *   cls   := everything after the ':::' following the ']' (or after id when there is no bracket),
 *            up to the end (a trailing empty ':::' yields {}); a ':::' inside [...] or inside
 *            double quotes is label/id text, not the class cut */
void dg_ref_split(Str ref, Str id[static 1], Str label[static 1], Str cls[static 1]);
#endif
