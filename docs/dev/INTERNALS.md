# libmmd internals, per-type feature notes and version history

Numbers here are historical; see bench/results_v*.txt.

## Pipeline
| stage | file | notes |
|---|---|---|
| arena + views | `src/base.[ch]` | chunked bump arena, in-place growth of last alloc, zero-copy `Str` views, typed `VEC`; `StrIdx` (Str → position hash over a caller's array, first duplicate wins; node, subgraph and diagram id lookups), `is_word_byte`, `buf_xml_attr`, `str_next_item` (quote/paren-aware list splitter), `src_line_col`, `ent_lookup` |
| lexer/parser | `src/flow_parse.c` | single pass, `scan_id`/`is_word_byte` identifier class, open-addressing intern table |
| ranking | `src/nsimplex.c` | greedy FAS (Eades) cycle removal; network simplex (dagre formulation) with graphviz-style incremental cut values / `dfs_range` |
| ordering | `src/layout.c` | DFS init order, up/down barycenter sweeps (≤24, stop after 4 non-improving), Fenwick-tree crossing count, cluster-contiguous keys + dagre-style border chains |
| x coords | `src/layout.c` | Brandes–Köpf: type-1 conflicts, 4 alignments, compaction, balance |
| output | `src/flow_svg.c` | d3 `curveBasis` paths, boundary clipping per shape, markers, styles; fixed-point number formatting (no printf) |
| sequence | `src/seq.c` | participants/actors, all arrows, activations, notes, blocks, autonumber, `A->>()B` / `A()->>B` central-connection dots |
| diagram registry | `src/d_registry.c`, `src/diagrams.h` | keyword → renderer table; new types live in `src/d_*.c` |
| shared helpers | `src/dgraph.[ch]` | graph building on top of `flow_layout`, line scanner, SVG primitives (`dg_head` from `dg_svg_open`/`dg_svg_bg`), `dg_wrap_lines`, `seg_box_clip`, `dg_ref_split`, `dg_class_css`/`dg_css_out` classDef CSS; subgraph index is eager (`graph_sg_add`/`graph_sg_reindex`, `selfloop_index` in `src/graph.[ch]`) |
| sort | `src/sort.[ch]` | the shared stable sort: fluxsort over quadsort (public domain, `sort_stable`; insertion for ≤16 small records; false only when offset scratch cannot be allocated), `KeyIdx`/`key_idx_cmp` for sorting indices by a key, `cmp_u32`/`cmp_u64`/`cmp_double`. The layered layout's hot sorts (`bc_sort`, dorder's `msort`, ikey/port/crossing sorts) stay typed: through the comparator pointer they measured 1–6% slower |
| utf8 | `src/utf8.h` | scalar length/encode, strict `utf8_decode`, maximal-subpart `utf8_step` (invalid input is the caller's policy) |
| writer | `src/writer.c`, writer section of `include/mmd.h` | builds mermaid text by escape context (entities `#NN;`), shortest round-trip numbers, typed helpers for eleven diagram types; per-diagram audit in [writer.md](writer.md) |
| stateDiagram(-v2) | `src/d_state.c` | composites (recursive per-scope layout; a composite or region a transition crosses stays a cluster of its parent's graph), `--` regions, `[*]`, fork/join/choice, notes (`state.wrappingWidth`), classDef; each scope reaches dagre in mermaid's order (dataFetcher's node list, each cluster before its first member, edges touching a composite last): 96% x / 95% y of node pairs agree with mermaid-cli 12 (classic, dagre) on the docs examples and state tests (`bench/stateagree.py`) |
| classDiagram | `src/d_class.c` | members, `~generics~`, visibility/`$`/`*`, annotations, all relations + lollipop, cardinality, namespaces, notes |
| erDiagram | `src/d_er.c` | attribute tables (type/name/keys/comment), aliases, all crow's-foot cardinalities (symbolic + word forms), `:::cls` / classDef / class / style, `subgraph` clusters (relations may target a subgraph id) |
| pie | `src/d_pie.c` | slices, showData, title, legend; a percentage that does not fit its slice goes outside on a leader line (runs of them spaced along the label circle) |
| gantt | `src/d_gantt.c` | dayjs-style dateFormat (incl. Z/ZZ offsets), todayMarker (MMD_TODAY override), weekday/weekend friday, strftime axisFormat, tickInterval, excludes (weekends/dates), after/until deps, done/active/crit/milestone/vert, invalid tickInterval ignored, `gantt.useWidth` |
| journey | `src/d_journey.c` | sections, scored tasks with faces, actor legend/dots |
| mindmap | `src/d_mindmap.c` | indentation tree, all node shapes, radial layout (tidy-tree opt-in), `::icon(fa ...)` drawn as real Font Awesome paths (badge fallback), `:::class`, section colours |
| timeline | `src/d_timeline.c` | sections, periods, multi-event / continuation lines, wrapping |
| quadrantChart | `src/d_quadrant.c` | axes, quadrant labels, points with inline style and classDef |
| xychart(-beta) | `src/d_xychart.c` | vertical/horizontal, categories or numeric range, bar + line series, nice ticks, legend for titled series; `xyChart.showDataLabel` / `showDataLabelOutsideBar` (mermaid 11: value inside the bar, or past its end; each bar uses its own value, outside labels stay 12px); `xyChart.barOverlap` (libmmd only: bar series share the full band, a 0 draws no bar and no label — one series per group colours the bars; mermaid.js ignores the key and draws them side by side); `xyChart.yAxis.scale: log` (libmmd only, mermaid #5438: log10 value axis, decade ticks, values must be above zero; mermaid.js ignores the key); point labels `540 "PaLM"` past a line's point (mermaid) and past a bar's end in its own slot (libmmd only; mermaid ignores them on bars); vertical category labels wider than their band wrap at spaces, and the plot grows for the extra lines |
| gitGraph | `src/d_gitgraph.c` | LR/TB/BT, branch order, merge, cherry-pick, tags, NORMAL/REVERSE/HIGHLIGHT, lane-routed merges, mermaid lane order (unordered branches = `0.<index>`), hashed auto ids |
| sankey(-beta) | `src/d_sankey.c` | RFC-4180 CSV, d3-sankey columns (`nodeAlignment`, sinks justified by default), barycentric relaxation, `nodeColors`, links coloured by `linkColor` (one source-to-target `linearGradient` per link by default), value labels (`prefix`/`suffix`, `labelStyle: outlined` halo) with collision avoidance |
| block(-beta) | `src/d_block.c` | columns, spans, `space`, nested blocks, 10 shapes, labelled edges clipped to the true shape outline; grid layout |
| requirementDiagram | `src/d_requirement.c` | 6 requirement kinds + element, all 7 relations (grey label plates), `direction`; layered layout |
| C4* | `src/d_c4.c` | Context/Container/Component/Dynamic/Deployment, Person/System/Container/Component(+Db/Queue/_Ext), boundaries, Rel variants, `c4ShapeInRow`/`c4BoundaryInRow` grid, UpdateLayoutConfig/UpdateElementStyle/UpdateRelStyle (colours whitelisted), mermaid-11 person shape + `[Type: techn]` line |
| architecture(-beta) | `src/d_architecture.c` | groups (nested), services, junctions, port-constraint grid, orthogonal edges, non-overlapping groups, built-in icons + embedded `logos:`/`fa:` subset (src/icons_data.h via tools/genicons.js: simple-icons CC0, FA Free CC-BY-4.0) |
| packet(-beta) | `src/d_packet.c` | bit ranges, `+N`, row splitting, bit numbers, title below; mermaid's geometry and its `packet.*` keys (bitsPerRow, bitWidth, rowHeight, paddingX/Y, showBits); themeVariables.packet font sizes and block stroke width |
| radar(-beta) | `src/d_radar.c` | axes, positional/named curves, max/min/ticks, polygon graticule, legend; curves in the theme's cScale, the `radar.*` theme variables (colours, opacities, stroke widths, font sizes) |
| treemap(-beta) | `src/d_treemap.c` | squarified layout, sections, classDef/`:::`; values through `treemap.valueFormat` (default `,`) and mermaid's `$` shorthands, by `src/d3fmt.c`: d3-format 3.1 in the en-US locale, checked against the real d3 on 5216 spec/value pairs (`tests/d3fmt_cases.tsv`, regenerate with `node tools/d3fmt_cases.mjs`) |
| kanban | `src/d_kanban.c` | columns, cards, `@{assigned, ticket, priority}`; columns coloured as mermaid does in every theme (cScale[n+2] lightened by 10, darkened in dark mode, for fill and stroke; cScaleLabel titles) |
| ishikawa | `src/d_ishikawa.c` | fishbone port of mermaid's renderer: alternating up/down causes, nested sub-causes along bones, wrapped head |
| cynefin | `src/d_cynefin.c` | five domains, items (confusion capped at 3 + overflow badge), transitions; seeded wavy boundaries match mermaid-cli byte-for-byte |
| ZenUML | `src/d_zenuml.c` | native renderer in ZenUML's look: titled outer frame, boxed participant headers with `@Actor/@Database/@Boundary/@Control/@Entity/@Collections/@Queue` icons, unnamed starter column (or `@Starter(X)`), hierarchical message numbers (1, 2.1, 2.1.1), `// comments` above the next message, sync calls with `{}` bodies (activations, explicit `return` plus `x =` assignment return), `new X()` creating an `x:X` box mid-diagram, async `A->B: msg` / dashed `A-->B`, Alt/Loop/Opt/Par/Try/Critical/Section fragments (if/else if/else, while/for/forEach/loop, try/catch/finally) with numbered headers, ZenUML-style header icons and condition rows, title |
| config / a11y | `src/d_cfg.c`, `src/dcfg.h` | `%%{init}%%` (relaxed JSON) + YAML frontmatter `config:` flattened to dotted keys; a directive's `config` object lands in the diagram's section, however many directives there are (mermaid's detectInit files it under the detector id, which no renderer reads for class, state, xychart, flowchart-elk and the railroad dialects, and drops it when there are several directives); `theme`/`look` resolve as mermaid 12's resolveAppearance does: the section's (`flowchart.theme`, `sequence.look` ...) before the top-level one, names mermaid does not know passed over (the caller's `mmd_options.theme` wins over both); `nodeSpacing`/`rankSpacing` as mermaid's dagre layout reads them (`dcfg_spacing`): a top-level one first, then the diagram's section, which is `state` for class and requirement diagrams too (their own sections are ignored), 0 and negatives as unset; themeVariables mapped to CSS per type for the variables mermaid's styles read there (`TVS`, values whitelisted, `url(` rejected; `tools/css_audit.py` checks every selector lands); themes `default`/`base`/`dark`/`forest`/`neutral` through mermaid's own theme engine (`src/mtheme.c`, generated from mermaid's theme sources by `tools/gen_mtheme.mjs` into `src/mtheme_gen.h`, khroma's colour maths in `src/mcolor.c`): user themeVariables are derived as mermaid derives them (`theme: base` with a `primaryColor` recolours everything computed from it) and only where mermaid's updateCurrentConfig does: the source names a theme, or resolves to one other than the site's (default, or the caller's); otherwise they land as given, checked against mermaid's getThemeVariables on every variable of ~1000 override sets (`tests/mtheme_cases.tsv`, `node tools/mtheme_cases.mjs`); renderers get the variables that differ from what they draw on their own (`dcfg_tv`), flowcharts the ones the themeVariables change; per-diagram keys (pie.textPosition, timeline.disableMulticolor, sankey.showValues, quadrantChart.chartHeight, gantt.axisFormat/tickInterval, gantt.barHeight/barGap/topPadding/leftPadding, quadrantChart.chartWidth, xyChart.width/height, xyChart.showDataLabel/showDataLabelOutsideBar/barOverlap, sankey.width/height, packet.bitsPerRow); accTitle/accDescr (incl. `{}` block) → `<title>`/`<desc>` + aria-labelledby/describedby |
| text metrics | `src/text.c` | embedded Helvetica-compatible advance table, Unicode East Asian Width for CJK, ASCII run fast path |
| venn | `src/d_venn.c` | sets, unions with sizes, indented `text` nodes, `style`; venn.js-style area-proportional layout (lens-area bisection + stress descent), labels at each region's deepest point |
| treeView | `src/d_treeview.c` | indentation or box-drawing (`├──`/`└──`/`│`) trees, `:::highlight`, `icon(pack:name)` / showIcons file+folder icons, filename/extension icon maps, `## descriptions` |
| swimlane-beta | `src/d_swimlanes.c` (+ flowchart parser/drawer) | full-width lanes from top-level subgraphs (LR/RL rows with rotated titles, TB/BT columns), lane-aware ranking (unlabelled cross-lane hops share a column), orthogonal edge routing, all flowchart node shapes/styles |
| eventmodeling | `src/d_eventmodeling.c` | `tf`/`timeframe`, `rf`/`resetframe` frames (ui, cmd, evt, rmo, pcr + long names), `Ns.Name` stream/namespace lanes, `->> id` sources, inline `{ ... }` and `[[data]]` blocks, mermaid box sizing and relation geometry, `em*` theme variables |
| railroad | `src/d_railroad.c` | `railroad-ebnf-beta` (`=`/`::=`, `\|`, `[ ]`, `{ }`, `?*+`, `-` exception, `? special ?`, `(* *)`), `railroad-abnf-beta` (`/`, `n*m` repeats, `%x` values), `railroad-peg-beta` (`<-`, `/`, `&`/`!` lookahead, `.`), `railroad-beta` function DSL; mermaid arc geometry |
| wardley | `src/d_wardley.c` | `wardley-beta`: `title`, `size`, `evolution` stages (`@bounds`, `A / B` labels), `anchor`, `component` (`label [x, y]`, `(build\|buy\|outsource\|market\|inertia)`), `pipeline { }`, `evolve`, `note`, `(de)accelerator`, `annotation(s)`, links `->` `+>` `+<` `+<>` `-.->` `+'lbl'>` `; label` |

## Docs syntax corpus

`tests/docs/<doc>/NN.mmd`: all 432 ```` ```mermaid ```` examples from mermaid's `packages/mermaid/src/docs/syntax/*.md` (mermaid 6d8921f, extracted by `build/release/tools/docs extract`). `build/release/tools/docs status` asks mermaid.js which of them it renders and records that in `tests/docs/mermaid_status.txt`; `build/release/tools/sbs <doc>` renders side-by-sides. Every type passes 100% of the examples mermaid itself renders (432/432; examples mermaid rejects would be excluded). `make test` fails on any regression.

## Fidelity vs mermaid

Mermaid defines what a diagram's text means, not what its bugs draw. libmmd follows mermaid where
an author sees the result and builds on it: syntax, which settings take effect and where, defaults,
palettes, layout conventions. A diagram tuned in mermaid should read the same here, odd rules
included (`themeVariables` derive the rest of the theme only when the source names one). It does
not copy output that is broken or misleading in mermaid itself (invalid CSS values, data left out
or misdrawn, failed renders, a setting that undoes an unrelated one); there it draws what the source
evidently asks for, and the difference is listed here. Byte- or pixel-identical SVG is not a goal.
Exact ports (khroma, d3-format, dagre's order step) exist to agree on values and to test against the
real library, not to reproduce its accidents.

Mermaid faults libmmd does not copy:
- quadrant: mermaid derives the point colour as `quadrant1Fill` lightened (dark quadrants) or darkened,
  but calls khroma without an amount and gets `hsl(..., NaN%)`, which no viewer draws; libmmd uses 50,
  the contrast meant (dark blue in the default theme, light grey in dark); a `quadrantPointFill` the
  source sets is used as in mermaid;
- pie: mermaid (11.14 on) leaves out slices under 1% and closes the pie over the rest, so the angles
  stop matching the shares (82 and twenty slices of 0.9 draw a full disc labelled 82%); libmmd draws
  every slice;
- usecase: mermaid's parser wipes the front-matter title; libmmd draws it (see below);
- `themeVariables` khroma cannot read make mermaid fail the render; libmmd draws the theme with them as given;
- a nested `themeVariables` override (`xyChart.titleColor`) makes mermaid's `calculate()` replace the
  theme's whole `xyChart` object, and its xychart then fills the gaps from the default theme: a dark
  chart turns light. libmmd sets that one field (`src/mtheme.c`, `copy_overrides`);
- mermaid fails to render `block_full` and `radar_full` (partial named curve); libmmd draws them;
- a directive's `config` object reaches the diagram whatever its type and however many directives
  there are; mermaid loses it for class, state, xychart, flowchart-elk and the railroad dialects, and
  whenever there are several directives;
- gantt: tick positions are d3's, as in mermaid, but a tick label that would print over its neighbour
  is skipped (every m-th tick labelled); mermaid prints them all, on top of each other;
- mindmap: dark, forest, neutral and base drop the default shape's underline in mermaid 12 (a
  `.section-N line{stroke-width:0}` rule meant for the neo look leaks into classic); libmmd draws it;
- sankey: an unknown `nodeAlignment` gives NaN columns in mermaid, a `nodePadding` past the height
  zero-height nodes, a missing `height` the width; libmmd falls back to justify, keeps some height
  for the fullest column, and defaults the height to 400;
- wardley: mermaid hard-codes white annotation boxes and black stage and anchor labels, unreadable
  under dark; libmmd takes them from the theme's `wardley` object, as its styles mean to;
- packet: mermaid-cli's sanitizeDirective drops `themeVariables.packet.byteFontSize` and
  `blockStrokeWidth` (keys missing from its default config); libmmd honours them;
- state: a `direction` in the first of a composite's `--` regions turns only that region in mermaid
  (it lands in that region's doc); libmmd takes it as the block's, for every region of that block that
  does not set its own;
- state: mermaid puts a note's group at the root, so a note on a state inside a composite counts as a
  transition crossing it, and the composite drops its own direction for its parent's; libmmd keeps the
  note in the state's scope and counts only transitions.
- classic SVG declares `Arial, "Liberation Sans", sans-serif` (`MMD_FONT_FAMILY` in `src/text.h`), the face `text_width` measures. mermaid's classic stack leads with Trebuchet MS, narrower than those advances when the face is installed, so a box sized here overflows or looks thin under it. `themeVariables.fontFamily` still overrides. Neo diagrams that name Recursive keep it. The theme engine still stores mermaid's string; it is not painted unless it differs from the base theme or the source sets it.

Side-by-side renders (left: libmmd, right: mermaid 11.17) live in `samples/sbs/*.png`.
Already fixed:
- C4: grid layout, person shape, centred boundary titles, relation labels placed to avoid boxes and other labels;
- gitGraph: lane order, vivid palette, commit labels rotated -45 degrees;
- treemap and radar: cScale palettes;
- gantt: excluded days/weekends shaded, light grid;
- kanban: mermaid column/card widths;
- mindmap: compacted with a spring relaxation; section fills, bottom lines and labels (cScale, cScaleInv, cScaleLabel; root git0, gitBranchLabel0) take the theme in effect;
- pie: declaration order and palette;
- timeline: section fills, bottom lines and labels (cScale, cScaleInv, cScaleLabel) and the axis and event lines take the theme in effect;
- ishikawa and venn: bones, boxes and labels take the theme in effect (`lineColor`, `mainBkg`, the venn text colours, set labels lightened on a dark background);
- zenuml: drawn on white in its own colours under every theme, as mermaid's ZenUML plugin does;
- sequence: participant `@{type}` shapes;
- packet: title position;
- requirement: label plates.

Known remaining differences:
- mindmap: nodes keep a cScalePeer border mermaid does not draw, and the layout is still not cose-bilkent;
- architecture: its own grid layout, not fcose; edge labels sit on a plate in the background colour,
  where mermaid draws them straight over the edge;
- xychart: tick density differs from d3's.

### mermaid 12 defaults (checked against mermaid-cli 12.0.0)

mermaid 12's config schema gives flowchart, swimlane, sequence, class, state, ER, requirement,
usecase, venn and agentflow `look: neo` and `theme: redux-color`, and the global `layout` is `elk`
(bundled, so flowcharts are laid out by ELK unless `layout: dagre`). `look: classic` alone keeps the
redux palette; the classic look needs a classic theme too (`dcfg_neo()`), named in the source or by
the caller: `mmdc -t default` and `mmd -t default` are classic, no theme at all is neo. Side by side, the neo
flowchart (120px minimum label boxes, 171px diamonds for one-word labels, a monospace-looking font)
is roomier without being clearer, so flowcharts stay classic and dagre. agentflow and usecase only
exist in mermaid 12 and follow its neo default; `look: classic` with a classic theme switches them.
usecase draws the front-matter `title`. mermaid 12's renderer means to (`insertTitle` with
`usecaseDiagramTitleText`), but its parser calls `db.clear()` first and wipes the title the front matter
set, so mermaid-cli 12.0.0 shows none. The classic look takes every colour mermaid's usecase styles read
(`primaryTextColor`, `actorTextColor`, `titleColor`, `note*Color`, `actorBkg`/`actorBorder`, the
`usecase*` overrides) from the theme; checked role by role against mermaid-cli 12.0.0 in all four themes.
Compare libmmd's flowcharts with mermaid 12 under `look: classic`, `theme: default`, `layout: dagre`:
on the nested-cluster cases checked, ranks and ordering then agree and libmmd's cluster padding is the tighter of the two.

## Flowchart features (v2)
- `direction` inside subgraphs: clusters with their own direction are laid out recursively and placed as
  fixed-size proxy nodes; edges to a subgraph id attach to the cluster box; cluster titles are moved
  sideways to avoid edges crossing the title band.
- Crossing reduction: barycenter sweeps + keep-best + budgeted transpose polish (dirty-layer skipping).
- Port ordering for fan-in/fan-out and parallel edges; nested multiple self-loops.
- `mmd --avoid` (`MMD_F_ROUTE_AVOID`): detours polyline segments around nodes they pass through.
- Themes: `default`, `dark`, `forest`, `neutral` via `%%{init: {"theme": ...}}%%`, frontmatter, or `-t`.
- Markdown strings (`"`**bold** *italic*`"`) with auto-wrap at 200px, `fa:fa-name` icons
  (Font Awesome glyphs; needs the font installed to render), edge ids `A e1@--> B`, `e1@{ animate: true }`.
- Golden tests in `tests/golden` (`UPDATE_GOLDEN=1 make test` to refresh).
- Benchmarks: `bench/results_v2.txt`.

## v3: build options, batch API, routing

- Build: `make` (portable `-O2`), opt-in `-march=native` through `CFLAGS`, LTO through `CFLAGS='-flto=auto -ffat-lto-objects'`, `make pgo` (output in `build/pgo/`). `MODE=debug|asan|msan` builds the same into `build/<mode>/`.
- Shared library: `build/release/libmmd.so.0.1.0` (soname `libmmd.so.0`, only `mmd_*` exported); `make install PREFIX=/usr DESTDIR=...` also writes `mmd.pc`.
- Batch rendering: `mmd_context_new()` / `mmd_context_render_svg()` / `mmd_context_free()` reuse the arena and output buffer between calls.
  A context also keeps the theme it last derived (`DThemeMemo` in `src/dcfg.h`): mermaid's engine recomputes about 300
  variables whenever a named theme meets `themeVariables`, about 10 µs a render, twice a small flowchart's own. The key
  is the theme and the override list as written; the memo's arena holds copies of the overrides, which the theme's
  strings point into. One-shot renders derive every time; sources without overrides read the presets, constant tables
  `tools/gen_mtheme.mjs` takes from mermaid's own theme objects (`mtheme_preset`), as it takes each constructor's result.
- Obstacle routing is on by default: edges that cross a non-endpoint node get a local visibility-graph (A*) detour. Use `--no-avoid` / `MMD_F_NO_AVOID` for the fastest layout. Edge labels sit on the rendered curve.
- SVG: stroke widths and text anchoring are now CSS classes, and collinear points are dropped (about 20% smaller on medium, about 50% on large vs v1).
- Numbers: `bench/results_v3.txt`.

## v4/v5: layout quality

- Subgraph boxes never overlap: ordering uses one global key per cluster (mean member slot over all
  layers), so clusters stay contiguous in every layer; Brandes-Köpf keeps cluster border chains
  rigid (borders always align with their chain partner, segments crossing a chain are conflicts).
  Overlapping cluster pairs over the mmdr fixtures, bench inputs and tests: 12 → 0.
- Router: corners buried in obstacles are pruned with a single grid-cell lookup, and side detours
  are tested shortest-first (the first clear one wins).
- Timings (µs, one core; v1 = original): medium 404 (v1) / 534 (avoid on) / 406 (`--no-avoid`),
  xlarge 54862 / 54061 / 48932. Full numbers and the mmdr comparison: `bench/results_v4.txt`, `bench/results_v5.txt`.
- Known gap: long edges between rectangular clusters can take wide detours around them
  (e.g. `mega_event_mesh`); this comes from layout, not the router (`--no-avoid` shows the same).

## v6: speed + flowchart config parity
- Medium avoid-on 534 -> ~420 µs (v1 404); no-avoid 317 µs; large 8.3 ms (v1 8.9).
- xlarge is ~200 ms vs v1 54 ms: the round-5 DFS feedback arc set (mermaid's default acyclicer) gives
  far longer back-edge chains on the random xlarge input. Fidelity was chosen over speed here.
- Flowcharts now honour `accTitle`/`accDescr` (svg `<title>`/`<desc>` + aria) and `%%{init}%%`/frontmatter
  `themeVariables` (primaryColor, primaryBorderColor, primaryTextColor, lineColor, edgeLabelBackground,
  clusterBkg, clusterBorder, titleColor, background, fontFamily, ...) through the same d_cfg system as the other diagrams.
- Numbers and the mmdr comparison over all diagram types: `bench/results_v6.txt`.

## v7
- Hybrid cycle removal: DFS FAS by default, greedy (Eades) when N ≥ 1500 and DFS reverses ≥ N/20 edges.
  `flowchart.cycleRemoval: dfs|greedy|auto`, flags `MMD_F_FAS_DFS`/`MMD_F_FAS_GREEDY`. xlarge 50.5 ms (v1 53.8).
- `flowchart.nodeSpacing`, `flowchart.rankSpacing`, `flowchart.curve` (basis, linear, step, stepBefore, stepAfter, cardinal/catmullRom).
- Self-loops reserve side room in BK placement; multiple loop labels stack outside the outermost loop.
- Subgraph `direction` is ignored when member nodes link outside the subgraph (mermaid rule).
- Numbers: bench/results_v7.txt.

## v8
- Medium avoid-on 394.7 µs (v1 404.1): single ordering sweep for mid-size graphs (512 < segs ≤ 4096).
- Bounds check (now in `tests/internal/corpus.c`): every case and repo fixture must keep all geometry (path control points, exact arcs,
  shapes, text anchors) inside the root viewBox; self-loop curves now included in the flowchart viewBox.
- Compound ordering seeded with dagre's tie order; same-rank order agreement with mermaid 0.175 → 0.936.
- Numbers: bench/results_v8.txt.

## v10

- Faithful dagre compound ranking in dagre mode (`src/drank.c`): nesting graph (border top/bottom nodes, nodeSep weights), network simplex (graphlib iteration order), label proxies, removeEmptyRanks, cleanup, border segments.
- Ordering agreement with mermaid: 1051/1051. Rank-axis position ordering vs mermaid SVGs: 100%. Cross-axis: 99.1% (`build/release/tools/agree flow`).
- Small graphs use arena scratch in `dagre_order`. Small takes 16.9 µs in dagre mode, or 12.8 µs in fast mode. See `bench/results_v10.txt`.

## v9
- Faithful port of dagre's order step (`src/dorder.c`: initOrder DFS, layer graphs with cluster borders,
  barycenter/sortSubgraph/resolveConflicts with subgraph constraints, biased down/up sweeps, keep best by
  crossCount), reproducing graphlib key order. Default for graphs with V ≤ 512; the fast ordering is kept above.
  Override: `flowchart.order: dagre|fast` or env `MMD_ORDER`.
- Same-rank order agreement with mermaid 0.936 → 0.961 (macro 0.658 → 0.813). Numbers: bench/results_v9.txt.

## v11
Mermaid-exact text metrics (Liberation/Arial advances+kerning), mermaid node padding, self-loop helper nodes. See bench/results_v11.txt.

## v12

- Node-centre error vs mermaid: 67.7 px -> 1.61 px mean (median 0, p90 6.1). Sources fixed: double cluster
  padding in dagre mode, dagre ordering threshold (now N<=256), exact edge-label bbox sizes, and dagre's
  labelRank (proxy rank on nesting-graph ranks before removeEmptyRanks).
- Small render 15.0 us (target 11.7 us not met); medium 590 us (dagre-exact ordering now applies).
- Byte-identity harness over 400 random flowcharts (now `tests/flow/` and `tests/sums`, part of `make test`). See bench/results_v12.txt.

## v13 (speed)
Byte-identical output. medium 590.5 → 481.5 µs, small 15.1 → 14.6 µs (min, this box). v1 is at 407 / 11.9, so the targets are not met yet.
Main gains came from incremental network simplex (rank cycles 449k → 231k) and from dorder sort/crossing shortcuts.
Build with `-DMMD_PROFILE` to get per-phase cycle counters. See bench/results_v13.txt and bench/prof13/.

## Toolchain
- Builds use `-std=gnu2y -fms-extensions -Wno-microsoft-anon-tag` with gcc and clang (`make both`, warnings as errors; developed on gcc 16 and clang 23). Code must compile warning-free under both. Where no distro ships a recent gcc, a C-only build is quick: `configure --enable-languages=c --disable-bootstrap --disable-multilib --program-suffix=-16` (about 5 minutes on 8 cores). `gcc-16 -fanalyzer` is clean on `src/`; `clang --analyze` only reports leaks through `[[gnu::cleanup]]` owners, which it does not model. `make compile_commands.json` writes what clangd needs.
- Byte-identity gate: `make test` compares every output with its golden or its hash in `tests/sums`; a change that is not meant to change output must leave both alone.
- Before writing a string helper, check `src/base.h` (`str_sub`/`str_from`, `str_cat`/`STR_CAT`, `buf_cstr`), `src/text.h` (`label_br_len`) and `src/dgraph.h` (`dg_unquote`, `dg_css_ok`, `dg_arrowhead`). Literal config keys go through `dcfg_get_str(S("..."))`.
- `restrict` is a caller contract, not decoration: use it only where every caller provably passes disjoint objects (Buf appends vs. their source, independent scratch arrays). Never append a Buf into itself — `buf_reserve` may move it. `str_cat` and `arena_grow` stay unqualified (their inputs and results may legitimately share storage), and the public `include/mmd.h` stays unrestricted.
- Resource release uses `[[gnu::cleanup]]` via `src/base.h`: `AUTOFREE` (free), `AUTO_BUF` (Buf), `AUTO_ARENA` (Arena), `AUTOCLOSE` (FILE). No hand-written frees or goto-cleanup; return ownership with `TAKE_PTR(p)` / `buf_take(&b)`. Never `goto` past a cleanup variable's declaration (clang errors, gcc silently skips it): declare them before the first jump.
- Diagram code may format with printf `%g`/`%.2f` and read config numbers with `strtod`: `render()` in `src/mmd.c` switches the thread to a cached C locale for the whole render (about 5 ns), so none of them needs a locale-free twin. Code outside a render takes the same switch where it needs one: `c_locale_enter()` in `src/base.h`. `tests/locale.c` guards it.
- Output must not depend on earlier renders in the same process: arena memory is not zeroed (`ANEW`), and fresh chunks only look zero. MemorySanitizer finds reads before writes in fresh memory (`make msan`), the poisoned second half of `make asan` the ones that a zero fill hides, and the locale test's reused context the ones that only stale data from an earlier render exposes.

## Build, tests and tools

Everything is C and one Makefile; nothing in the tree needs Python or a shell script. JavaScript remains only where mermaid's own code has to run: `tools/mermaid_render.mjs` (mermaid.js in a browser), `tools/quality_scan.js` (runs inside Chrome), and the generators that take tables out of mermaid and d3 (`tools/gen_mtheme.mjs`, `tools/*_cases.mjs`, `tools/genicons.js`).

```mermaid
flowchart LR
  src[src/*.c] --> a[libmmd.a] & so[libmmd.so]
  so & cli[bin/mmd.c] --> mmd[build/release/mmd]
  qa[tools/qa/*.c] --> kit[libqa.a]
  so & kit --> t["tests/X.c → tests/X"] & b["bench/X.c → bench/X"] & d["tools/X.c → tools/X"]
  a & kit --> i["tests/internal/X.c → tests/internal/X"]
```

- **Makefile.** `CC`, `CPPFLAGS`, `CFLAGS`, `LDFLAGS`, `LDLIBS` belong to the user; what the code needs sits in front of them, so `make CFLAGS=-O3` still builds. A mode is a directory of its own (`MODE=release|debug|asan|msan`, under `build/`), and the compiler and every flag are tracked in `$(BUILD)/cflags` and `$(BUILD)/ldflags`, so changing them rebuilds and two modes never mix; `both`, `asan`, `msan`, `oom` and `pgo` are sub-makes into a `BUILD` of their own. Header dependencies come from `-MMD`. `mmd.pc` is written by `make install`, where `PREFIX` is final.
- **Layout.** `include/mmd.h` is the whole public interface, `src/` the library with its private headers beside the sources, `bin/mmd.c` the CLI. Only `src/` and `tests/internal/` are compiled with `-Isrc`; every other program is built as a user of the library is, from `include/mmd.h`, so it cannot reach a private header. Each directory holds sources of one role, so each is one `wildcard` with nothing filtered out. Every `.c` compiles to its own `.o` by one rule; programs only link, so a library change relinks them without compiling their sources again.
- **Linking.** The CLI, `tests/*.c`, the tools and the benchmarks hold `libmmd.a`; `LINK=shared` makes them use `libmmd.so` instead. `tests/internal/` always has `libmmd.a`: `corpus`, `d3fmt` and `mtheme` call hidden functions or data, and `oom` wraps `malloc` at link time, which reaches the library's calls only inside the program. A change to `libmmd.a` relinks its programs. `libmmd.so` is an order-only prerequisite, so a change to it relinks nothing; its soname is in `$(BUILD)/ldflags`, so a new one does (the old file stays in `build/` and would still be loaded). Shared programs get no RUNPATH (lintian counts one in a package an error), which keeps `make install` a plain copy; the Makefile exports `LD_LIBRARY_PATH=$(out)` to its recipes, so each build runs against its own library. `libmmd.so` is linked with `-z defs` outside the sanitizer modes, so one that does not bring in libm itself fails to link; clang leaves the sanitizer runtimes undefined in a shared library, which `-z defs` would reject.
- **`make msan` and `-mtls-dialect=gnu2`.** With `LINK=shared` and `-march=native` on an AVX-512 machine (Ryzen 7945HX, clang 23, glibc 2.44), the MSan build read every numeric theme variable as 0 (radar: `fill-opacity:0`, `font-size:1px`; five corpus failures) while the static MSan build and every other mode were right. Reading them, clang kept a double in `xmm16` across the `call __tls_get_addr` of a general-dynamic `thread_local` access, assuming the call leaves `xmm16-31` alone; MemorySanitizer's interceptor of `__tls_get_addr` does not. `-march=x86-64-v3` (no `xmm16-31`), `-ftls-model=initial-exec` and `-mtls-dialect=gnu2` each fix it; `gnu2` (TLS descriptors, no call for a library loaded at start-up) is in `mode.msan` because it changes nothing else.
- **`-ffp-contract=off`.** With `-march=native` both compilers fused multiply-adds and five outputs of the corpus changed in a late digit (`tests/docs/eventmodeling/08`, `sankey/01`, three of `tests/flow`). Without contraction gcc and clang, `-O2` and `-O3`, generic and native builds all give the same bytes, and the benchmarks do not move.
- **LTO** is a flag like any other: `make CFLAGS='-flto=auto -ffat-lto-objects'` (gcc) or `-flto=thin` (clang). `-ffat-lto-objects` keeps machine code in `libmmd.a`, so plain `ar` indexes it and a user's compiler and linker need not match ours; lld reads clang's fat objects back, mold and wild link their machine code. Without it clang's objects are bitcode alone: lld and mold link such an archive even with no symbol index (`ar rcS`), GNU ld does not, and GNU `ar` indexes bitcode only through binutils' LLVM plugin, so there it is `AR=llvm-ar` (`AR` is in the link stamp). LTO is worth about nothing here; it exists for packagers who build everything that way.
- **`make pgo`** builds twice in `build/pgo/` (gcc names each profile after the object's path, so a second directory silently finds none) and trains the CLI on every input in the tree. Trained on the flowchart benchmarks alone, the build was slower than `-O2` on every other diagram type: code the profile never saw is optimised for size. Measured over `-O2`: 5–13% with gcc 16, 1–8% with clang 23.
- **Tiers.** `make test` is the gate (about a second). `make both` is the warning check. `make asan` and `make msan` run the same tests in sanitizer builds (`-fno-sanitize-recover`, so a report fails the render that made it) and with `LINK=shared`: the gate holds `libmmd.a`, where a function that `mmd.h` declares without `MMD_API` links all the same, so these are the tiers that load `libmmd.so`. `make oom` is the allocation-failure test with the arena failing too, `make fuzz` the mutation fuzzer on the ASan build.
- **`tests/internal/corpus.c`** renders every input in the tree once through the CLI, in parallel, and checks all it can about each: status, sanitizer reports, XML, bounds, golden or hash, CSS. It pins `MMD_TODAY`, so gantt output does not depend on the day the test runs. `UPDATE_GOLDEN=1` rewrites `tests/golden/*.svg` (the 203 cases, reviewable as diffs) and `tests/sums` (a hash per other input: which outputs a change touched).
- **`tools/qa/`** is the kit the programs share (`qa.h`): child processes with captured output, a thread pool, files and globs, a small strict XML reader (`xml.c`: it is the well-formedness check, so it rejects what XML 1.0 rejects), and a bit-exact `random.Random`. The generators used to be Python; `build/release/tools/gen` reproduces `bench/inputs/` and `tests/flow/` byte for byte, and a fuzz seed still names the same inputs.
- **mermaid as reference.** `qa_mermaid()` runs `tools/mermaid_render.mjs`: one browser, mermaid-cli's own mermaid, plugins and page, results cached under `$TMPDIR/mmd-UID/`. It must load the stylesheets mermaid-cli loads: without the Recursive font mermaid measures labels in a fallback font and every node comes out a different size. mermaid-cli, its puppeteer config and Chrome come from `MMDC`, `MMDC_PUPPETEER` and `CHROME`, else `PATH`. Pictures (`build/release/tools/sbs`) are composed as an HTML page and screenshot by Chrome; there is no image library.
- **Which mermaid.** mermaid 12 draws most types in a new look and lays some out with another engine unless told otherwise; libmmd draws the classic look with dagre's layout. Every comparison of layout or pictures (`build/release/tools/agree`, `build/release/tools/sbs`) therefore renders mermaid with `QA_CLASSIC` (`look: classic, layout: dagre, theme: default`). With mermaid's defaults, flowchart node order agrees 15% instead of 99.9%.
