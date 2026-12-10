/* Diagram configuration shared by the non-flowchart renderers: %%{init}%% directives and YAML frontmatter
 * (themeVariables + per-diagram keys, flattened to dotted keys) and accTitle/accDescr. */
#pragma once
#include "base.h"
#include "mtheme.h"

typedef struct DKV { Str k, v; } DKV;
typedef struct DCfg {
    size_t n;
    DKV *kv;
    Str acc_title, acc_descr;
    Str title; /* top-level front-matter title: */
} DCfg;

/* the last theme a mmd_context had the engine derive from themeVariables, kept across its renders:
 * a batch that repeats one theme and set of overrides derives them once. Its own arena holds the
 * theme and copies of the overrides the theme's strings point into. Zero-initialised: empty. */
typedef struct DThemeMemo {
    Arena a;
    const MTheme *t; /* nullptr: none kept */
    MThemeId id;
    size_t n;
    const Str *k, *v;
} DThemeMemo;

/* parse preamble src[0..off) and scan the body for acc lines; state lives until dcfg_end().
 * sect is the diagram's section of mermaid's config (diag_lookup): its theme and look win over
 * the top-level ones, and a directive's `config` object lands there. api is the MMD_THEME_* the
 * caller asked for (mmd_options.theme): it wins over the source's theme (mermaid-cli lets the file
 * win over -t), AUTO lets the source decide. memo (nullable) is the context's derived theme. */
void dcfg_begin(Arena a[static 1], size_t n, const char src[static n], size_t off, Str sect, int api,
                DThemeMemo *memo);
Str dcfg_title(void); /* top-level front-matter title, or empty */
void dcfg_end(void);
int dcfg_theme(void);           /* MMD_THEME_* in effect: the caller's, else the source's, else AUTO */
/* the renderer draws the named theme itself (flowchart): dcfg_tv then reports only what the
 * themeVariables change, and dcfg_theme() becomes AUTO */
void dcfg_theme_own(void);
/* a theme variable as mermaid derives it from the named theme and the themeVariables, when that
 * differs from what the renderer draws without them (or the source sets it); empty otherwise.
 * CSS-safe values only. */
Str dcfg_tv(const char var[static 1]);
/* a variable of the theme in effect, whatever the renderer draws on its own (CSS-safe, else empty) */
Str dcfg_theme_var(const char var[static 1]);
/* the same variable as the theme in effect has it before the source's themeVariables */
Str dcfg_preset_var(const char var[static 1]);
bool dcfg_dark(void); /* the theme in effect's darkMode */
/* palette entry <prefix><i> (pie1.., cScale0.., git0..) from themeVariables / named theme, else def */
const char *dcfg_pal(const char prefix[static 1], size_t i, const char def[static 1]);
/* the default theme's cScaleN/cScaleInvN as mermaid prints them (one copy for every renderer
 * whose fallback palette is the default theme's) */
extern const char DCFG_CSCALE[12][8], DCFG_CSCALE_INV[12][8];
/* i-th (mod count) item of a comma-separated colour list, e.g. xyChart.plotColorPalette, else def */
const char *dcfg_list(const char var[static 1], size_t i, const char def[static 1]);
Str dcfg_get(const char key[static 1]);         /* last match, or empty; "themeVariables.x" etc. */
Str dcfg_get_str(Str key);                      /* same, for a key whose length is known: dcfg_get_str(S("x")) */
double dcfg_num(const char key[static 1], double def); /* bounded number, optional "px" suffix */
/* nodeSpacing (rank: rankSpacing) as mermaid's dagre layout takes it: a top-level one, else the
 * one in config section sect (which is "state" for class and requirement diagrams too), else def;
 * 0 and negative values count as unset */
double dcfg_spacing(const char sect[static 1], bool rank, double def);
bool dcfg_bool(const char key[static 1], bool def);
/* mermaid 12's neo default (agentflow, usecase): the classic look needs `look: classic` and a
 * classic theme, named by the caller or by the source (not redux*) */
bool dcfg_neo(void);
Str dcfg_css(const char key[static 1]);         /* value only if safe inside CSS / an attribute */
Str dcfg_css_str(Str key);
bool dcfg_is_acc(Str line, bool block[static 1]); /* accTitle:/accDescr: line; *block if "accDescr {" */
void dcfg_theme_css(Buf b[static 1], const char kind[static 1]); /* CSS overrides from themeVariables */
/* the table behind it (d_cfg.c): CSS template tpl ('$' = value) for themeVariable var in diagrams of kind */
typedef struct DThemeRule { const char *kind, *var, *tpl; } DThemeRule;
extern const DThemeRule DCFG_TVS[];
extern const size_t DCFG_NTVS;
/* a CSS rule ('$' = the value) for a theme variable, and the value when the theme has none */
typedef struct DRule { const char *var, *def, *tpl; } DRule;
/* every rule with its variable's value in the theme in effect (dcfg_theme_var), for renderers that
 * take their colours from the theme in every theme rather than only where it differs */
void dcfg_rules(Buf b[static 1], size_t n, const DRule rules[static n]);
void dcfg_svg_aria(Buf b[static 1]);            /* call before the '>' of <svg ...: aria attrs, '>', title/desc */
