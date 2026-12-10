/* quality_scan: renders .mmd files with mmd, loads the SVGs in headless Chrome and reports geometric
 * defects found by tools/quality_scan.js (ll label/label overlap, le label/edge overlap, ct cluster
 * title hit by an edge, ov text overflowing its node, cl text clipped by the viewport, en edge through
 * a node), one line per file: FILE {KIND: (COUNT, [first 3 samples]), ...}.
 *
 *   build/release/tools/quality_scan [-a] [FILE...]   (default: the .mmd in tests/docs/NAME, tests/cases, bench/mmdr_fixtures)
 *
 * -a also shows the reviewed exceptions in KNOWN, otherwise reported as "FILE known: KINDS".
 * env BIN=path/to/mmd (default build/release/mmd), CHROME as tools/qa/qa.h says. */
#include "qa/qa.h"

#include <unistd.h>

/* flags that are intended (reviewed); reported as "known" and not counted */
static const struct { const char *file, *kinds[3]; } KNOWN[] = {
    /* notes/label offsets at user-given coords; the note text runs to the user-sized canvas edge (as mermaid) */
    {"tests/cases/wardley_19.mmd", {"le", "cl"}},
    /* 300x200 edge case: note and annotation pinned to nearby user coords */
    {"tests/cases/wardley_edge.mmd", {"ll"}},
    /* degenerate set A:0 has no area; its label sits on the union label by construction */
    {"tests/cases/venn_edge.mmd", {"ll"}},
};
enum { BATCH = 40 }; /* SVGs per page */

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }


typedef struct job { char **files, **svg, **fail; const char *bin; } job;

/* mmd's SVG of files[i] without its XML declaration; on failure fail[i] holds the first error line */
static void render(size_t i, void *ctx) {
    job *j = ctx;
    qa_res r = qa_exec(j->bin, j->files[i], "-o", "-");
    if (r.code) {
        j->fail[i] = strndup(r.err, strcspn(r.err, "\n"));
        qa_res_free(&r);
        return;
    }
    for (char *x; (x = strstr(r.out, "<?xml")) && strchr(x, '>');) {
        char *gt = strchr(x, '>') + 1;
        memmove(x, gt, strlen(gt) + 1);
    }
    j->svg[i] = r.out;
}

/* the root's id: re.search(r'<svg[^>]*\sid="([^"]+)"', s) */
static char *svg_id(const char *s) {
    for (const char *t = s; (t = strstr(t, "<svg")); t += 4) {
        const char *end = t + strcspn(t, ">");
        for (const char *a = t; (a = strstr(a + 1, " id=\"")) && a < end;) {
            size_t k = strcspn(a + 5, "\">");
            if (k && a[5 + k] == '"') return strndup(a + 5, k);
        }
    }
    return nullptr;
}


/* splits a record of quality_scan.js in place at its tabs, undoing \\ \t \n \r */
static size_t split(char *line, char *field[static 9]) {
    size_t n = 0;
    field[n++] = line;
    char *o = line;
    for (char *s = line; *s; s++) {
        if (*s == '\t') {
            *o++ = 0;
            if (n < 9) field[n++] = o;
        } else if (*s == '\\' && s[1]) {
            s++;
            *o++ = *s == 't' ? '\t' : *s == 'n' ? '\n' : *s == 'r' ? '\r' : *s;
        } else *o++ = *s;
    }
    *o = 0;
    return n;
}

static bool known(const char *file, const char *kind) {
    for (size_t i = 0; i < countof(KNOWN); i++)
        for (size_t k = 0; !strcmp(KNOWN[i].file, file) && k < countof(KNOWN[i].kinds) && KNOWN[i].kinds[k]; k++)
            if (!strcmp(KNOWN[i].kinds[k], kind)) return true;
    return false;
}

/* the scan of files[from, to): the records of quality_scan.js, each line ending in '\n' */
static char *scan(const job j[static 1], size_t from, size_t to, const char *js, const char *page) {
    qa_buf h = {};
    qa_puts(&h, "<html><body style=\"margin:0\">");
    size_t parts = 0;
    for (size_t i = from; i < to; i++) {
        if (!j->svg[i]) continue;
        char *s = j->svg[i], *sid = svg_id(s);
        if (sid) { /* the page holds many SVGs: make the root id (and its #id style selectors) unique */
            char *u = qa_fmt("%s-q%zu", sid, parts);
            s = qa_replace(s, qa_fmt("id=\"%s\"", sid), qa_fmt("id=\"%s\"", u));
            s = qa_replace(s, qa_fmt("#%s", sid), qa_fmt("#%s", u));
        }
        qa_puts(&h, "<div data-f=\"");
        qa_put_xml(&h, j->files[i]);
        qa_puts(&h, "\" style=\"position:relative\">");
        qa_puts(&h, s);
        qa_puts(&h, "</div>");
        parts++;
    }
    qa_puts(&h, "<pre id=\"out\"></pre><script>");
    qa_puts(&h, js);
    qa_puts(&h, "</script></body></html>");
    qa_write(page, h.n, h.p);
    free(h.p);

    char *dom = qa_dump_dom(page), *s = strstr(dom, "<pre id=\"out\">"), *e = s ? strstr(s, "</pre>") : nullptr;
    if (!e) qa_die("%s: no <pre id=\"out\"> in Chrome's DOM", page);
    *e = 0;
    /* the text as Chrome serialises it: & < > and U+00A0 escaped */
    s = qa_replace(s + strlen("<pre id=\"out\">"), "&lt;", "<");
    s = qa_replace(qa_replace(qa_replace(s, "&gt;", ">"), "&nbsp;", "\u00a0"), "&amp;", "&");
    size_t n = strlen(s);
    if (n < 4 || strcmp(s + n - 4, "end\n") || (n > 4 && s[n - 5] != '\n'))
        qa_die("%s: tools/quality_scan.js did not finish", page);
    s[n - 4] = 0;
    return s;
}

int main(int argc, char *argv[]) {
    qa_at_root(argc, argv);
    char root[4096];
    if (!getcwd(root, sizeof root)) qa_die("getcwd: %m");
    const char *bin = getenv("BIN");
    bool all = false;
    qa_strs files = {};
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-a")) all = true;
        else qa_push(&files, argv[i]);
    if (!files.n) {
        qa_glob(&files, "tests/docs/*/*.mmd");
        qa_glob(&files, "tests/cases/*.mmd");
        qa_glob(&files, "bench/mmdr_fixtures/*.mmd");
        if (files.n) qsort(files.v, files.n, sizeof *files.v, by_name);
    }
    size_t len;
    char *js = qa_read("tools/quality_scan.js", &len), *dir = qa_tmpdir("scan"), *page = qa_fmt("%s/p.html", dir);
    job j = {.files = files.v, .svg = qa_alloc((files.n + 1) * sizeof *j.svg), .fail = qa_alloc((files.n + 1) * sizeof *j.fail),
             .bin = bin && *bin ? bin : "build/release/mmd"};
    qa_parallel(files.n, render, &j);
    size_t failed = 0;
    for (size_t i = 0; i < files.n; i++)
        if (j.fail[i]) failed += printf("FAIL %s: %s\n", files.v[i], j.fail[i]) > 0;

    for (size_t i = 0; i < files.n; i += BATCH) {
        /* a record per file and kind, the kinds of a file together */
        char *rec = scan(&j, i, i + BATCH < files.n ? i + BATCH : files.n, js, page);
        while (*rec) {
            size_t flen = strcspn(rec, "\t\n");
            if (rec[flen] != '\t') { /* a line without a tab: skip it, never spin on it */
                rec += flen + (rec[flen] == '\n');
                continue;
            }
            char *file = strndup(rec, flen), *rel = file;
            if (!strncmp(file, root, strlen(root)) && file[strlen(root)] == '/') rel += strlen(root) + 1;
            qa_buf line = {};
            qa_strs hid = {};
            while (!strncmp(rec, file, flen) && rec[flen] == '\t') {
                char *field[9], *nl = strchr(rec, '\n'), *next = nl ? nl + 1 : rec + strlen(rec);
                next[-1] = 0;
                size_t n = split(rec, field);
                rec = next;
                if (n < 5) qa_die("bad record from tools/quality_scan.js: %s", field[0]);
                if (!all && known(rel, field[1])) {
                    qa_push(&hid, field[1]);
                    continue;
                }
                bool px = !strcmp(field[1], "ov") || !strcmp(field[1], "cl");
                qa_putf(&line, "%s'%s': (%s, [", line.n ? ", " : "", field[1], field[2]);
                for (size_t k = 3; k + 1 < n; k += 2) {
                    qa_puts(&line, k > 3 ? ", [" : "[");
                    qa_put_repr(&line, field[k]);
                    qa_puts(&line, ", ");
                    if (px) qa_puts(&line, field[k + 1]);
                    else qa_put_repr(&line, field[k + 1]);
                    qa_puts(&line, "]");
                }
                qa_puts(&line, "])");
            }
            if (hid.n) {
                qsort(hid.v, hid.n, sizeof *hid.v, by_name);
                printf("%s known:", rel);
                for (size_t k = 0; k < hid.n; k++) printf("%c%s", k ? ',' : ' ', hid.v[k]);
                putchar('\n');
            }
            if (line.n) printf("%s {%s}\n", rel, line.p);
        }
    }
    qa_rmtree(dir);
    return failed != 0;
}
