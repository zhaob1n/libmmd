/* gantt: title, dateFormat, axisFormat, tickInterval, excludes (weekends / dates), todayMarker,
 * sections, tasks "name : [done|active|crit|milestone|vert,]* [id,] [start|after a b,] end|duration|until x".
 * Time is UTC milliseconds; dates are civil (no time zones). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "dgraph.h"
#include "dcfg.h"
#include "diagrams.h"
#include "text.h"

enum : uint8_t { T_DONE = 1, T_ACTIVE = 2, T_CRIT = 4, T_MILE = 8, T_VERT = 16 };
typedef struct Task {
    Str name, id, start, end; /* raw specs */
    double t0, t1;
    uint32_t sec;
    uint8_t tags, state; /* state: 0 unresolved, 1 in progress, 2 done */
} Task;
typedef struct GCtx {
    Task *t;
    size_t nt;
    Str fmt;
    bool ex_weekends, inclusive, fri_weekend;
    uint8_t exwd; /* excluded weekday mask, bit 0 = sunday */
    int err; /* 0 none, 1 cyclic dependency, 2 time out of range */
    size_t errtask;
    VEC(double) exdays; /* excluded day numbers */
} GCtx;

constexpr double DAY = 86400000.0;
/* user times are bounded to +/-1e15 ms (~31700 years from the epoch) so every
 * (int64_t) cast below stays defined and no tick/month loop can spin */
constexpr double TLIM = 1e15;
static bool sane_t(double t) { return isfinite(t) && fabs(t) <= TLIM; }
static bool eq_ci(Str a, const char *b) {
    size_t n = strlen(b);
    if (a.n != n) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = a.p[i];
        if ((unsigned)(ch - 'A') <= 25u) ch += 32;
        if (ch != b[i]) return false;
    }
    return true;
}
static int wd_index(Str s) {
    static const char *const WD[] = {"sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday"};
    for (int k = 0; k < 7; k++) if (eq_ci(s, WD[k])) return k;
    return -1;
}

static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
static void civil_from_days(int64_t z, int64_t y[static 1], unsigned m[static 1], unsigned d[static 1]) {
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (int64_t)yoe + era * 400 + (*m <= 2);
}

/* parse s according to a dayjs-like format (YYYY YY MM M DD D HH H mm m ss s SSS X x, literals) */
static bool parse_date(Str fmt, Str s, double out[static 1]) {
    s = str_trim(s);
    int64_t y = 1970;
    unsigned mo = 1, d = 1, h = 0, mi = 0, se = 0, ms = 0;
    double tz = 0; /* offset in ms, subtracted to normalise to UTC */
    size_t i = 0, j = 0;
    while (i < fmt.n) {
        static const struct { const char *t; uint8_t len, maxd, which; } TK[] = {
            {"YYYY", 4, 4, 0}, {"SSS", 3, 3, 6}, {"YY", 2, 2, 7}, {"MM", 2, 2, 1}, {"DD", 2, 2, 2}, {"HH", 2, 2, 3},
            {"mm", 2, 2, 4}, {"ss", 2, 2, 5}, {"M", 1, 2, 1}, {"D", 1, 2, 2}, {"H", 1, 2, 3}, {"m", 1, 2, 4},
            {"s", 1, 2, 5}, {"X", 1, 12, 8}, {"x", 1, 15, 9}, {"ZZ", 2, 4, 10}, {"Z", 1, 4, 10}};
        size_t k = 0;
        for (; k < countof(TK); k++)
            if (fmt.n - i >= TK[k].len && !memcmp(fmt.p + i, TK[k].t, TK[k].len)) break;
        if (k == countof(TK)) { /* literal */
            if (j >= s.n || s.p[j] != fmt.p[i]) return false;
            i++, j++;
            continue;
        }
        i += TK[k].len;
        if (TK[k].which == 10) { /* Z | +HH:mm | -HHmm */
            if (j < s.n && s.p[j] == 'Z') { j++; continue; }
            if (j >= s.n || (s.p[j] != '+' && s.p[j] != '-')) return false;
            double sg = s.p[j++] == '-' ? -1 : 1;
            unsigned hv = 0, mv = 0, nd = 0;
            while (j < s.n && nd < 2 && (unsigned)(s.p[j] - '0') < 10u) hv = hv * 10 + (unsigned)(s.p[j++] - '0'), nd++;
            if (nd != 2) return false;
            if (j < s.n && s.p[j] == ':') j++;
            nd = 0;
            while (j < s.n && nd < 2 && (unsigned)(s.p[j] - '0') < 10u) mv = mv * 10 + (unsigned)(s.p[j++] - '0'), nd++;
            if (nd == 1 || hv > 23 || mv > 59) return false;
            tz = sg * (hv * 60.0 + mv) * 60000;
            continue;
        }
        bool neg = TK[k].which >= 8 && j < s.n && s.p[j] == '-';
        if (neg) j++;
        uint64_t v = 0;
        unsigned nd = 0;
        while (j < s.n && nd < TK[k].maxd && (unsigned)(s.p[j] - '0') < 10u) v = v * 10 + (uint64_t)(s.p[j++] - '0'), nd++;
        if (!nd) return false;
        switch (TK[k].which) {
        case 0: y = (int64_t)v; break;
        case 1: mo = (unsigned)v; break;
        case 2: d = (unsigned)v; break;
        case 3: h = (unsigned)v; break;
        case 4: mi = (unsigned)v; break;
        case 5: se = (unsigned)v; break;
        case 6: ms = (unsigned)v; break;
        case 7: y = 2000 + (int64_t)v - (v > 68 ? 100 : 0); break;
        case 8: { double r = (neg ? -1.0 : 1.0) * (double)v * 1000; if (!sane_t(r)) return false; *out = r; return j == s.n; }
        case 9: { double r = (neg ? -1.0 : 1.0) * (double)v; if (!sane_t(r)) return false; *out = r; return j == s.n; }
        }
    }
    if (j != s.n || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 24 || mi > 59 || se > 60) return false;
    *out = (double)days_from_civil(y, mo, d) * DAY + ((h * 60.0 + mi) * 60 + se) * 1000 + ms - tz;
    return sane_t(*out);
}

static bool add_months(double t, double n, double out[static 1]) {
    if (!sane_t(t) || !isfinite(n) || fabs(trunc(n)) > 1e6) return false;
    int64_t z = (int64_t)floor(t / DAY), y;
    unsigned m, d;
    civil_from_days(z, &y, &m, &d);
    int64_t mm = y * 12 + (m - 1) + (int64_t)trunc(n);
    y = mm >= 0 ? mm / 12 : (mm - 11) / 12;
    m = (unsigned)(mm - y * 12) + 1;
    static const unsigned ML[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    unsigned lim = ML[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
    if (d > lim) d = lim;
    double r = (double)days_from_civil(y, m, d) * DAY + (t - (double)z * DAY);
    if (!sane_t(r)) return false;
    *out = r;
    return true;
}

/* "3d", "1.5h", "2w", "1M", "1y", "500ms" -> adds to t; 1 ok, 0 not a duration, -1 out of range */
[[nodiscard]] static int add_duration(Str s, double t, double out[static 1]) {
    s = str_trim(s);
    size_t i = 0;
    while (i < s.n && ((unsigned)(s.p[i] - '0') < 10u || s.p[i] == '.')) i++;
    double v;
    if (!i || !dg_parse_num((Str){.p = s.p, .n = i}, &v)) return 0;
    if (!isfinite(v)) return -1;
    Str u = (Str){.p = s.p + i, .n = s.n - i};
    double unit;
    if (str_eq(u, S("ms"))) unit = 1;
    else if (str_eq(u, S("s"))) unit = 1000;
    else if (str_eq(u, S("m"))) unit = 60000;
    else if (str_eq(u, S("h"))) unit = 3600000;
    else if (str_eq(u, S("d"))) unit = DAY;
    else if (str_eq(u, S("w"))) unit = 7 * DAY;
    else if (str_eq(u, S("M"))) return add_months(t, v, out) ? 1 : -1;
    else if (str_eq(u, S("y"))) return add_months(t, v * 12, out) ? 1 : -1;
    else return 0;
    double r = t + v * unit;
    if (!sane_t(t) || !sane_t(r)) return -1;
    *out = r;
    return 1;
}
/* mermaid's fallback for an after/until naming no known task: today at 00:00 */
static double today0(void) {
    double now = (double)time(nullptr) * 1000;
    const char *env = getenv("MMD_TODAY");
    if (env) parse_date(S("YYYY-MM-DD"), (Str){.p = env, .n = strlen(env)}, &now);
    return floor(now / DAY) * DAY;
}

static bool excluded(const GCtx c[static 1], double day) {
    int64_t wd = ((int64_t)day % 7 + 7 + 4) % 7; /* 1970-01-01 was a Thursday (4) */
    if (c->exwd & (uint8_t)(1u << wd)) return true;
    if (c->ex_weekends && (c->fri_weekend ? (wd == 5 || wd == 6) : (wd == 0 || wd == 6))) return true;
    for (size_t i = 0; i < c->exdays.n; i++) if (c->exdays.v[i] == day) return true;
    return false;
}
/* mermaid pushes the end of a task forward by the excluded days inside it */
static double fix_excludes(const GCtx c[static 1], double t0, double t1) {
    if (!c->ex_weekends && !c->exwd && !c->exdays.n) return t1;
    double d = floor(t0 / DAY);
    for (int guard = 0; d * DAY < t1 && guard < 100000; d++, guard++)
        if (excluded(c, d)) t1 += DAY;
    return t1;
}

static Task *find_id(const GCtx c[static 1], Str id) {
    for (size_t i = 0; i < c->nt; i++) if (c->t[i].id.n && str_eq(c->t[i].id, id)) return &c->t[i];
    return nullptr;
}
static bool resolve(GCtx c[static 1], size_t i);
/* "after a b": latest end; "until a": earliest start. 1 resolved, 0 no known
 * id (unknown ids are skipped, as mermaid's ganttDb does), -1 failure propagated */
static int ref_time(GCtx c[static 1], Str list, bool want_end, double out[static 1]) {
    bool any = false;
    double best = want_end ? -1e300 : 1e300;
    for (Str w = dg_word(&list); w.n; w = dg_word(&list)) {
        Task *r = find_id(c, w);
        if (!r) continue;
        if (!resolve(c, (size_t)(r - c->t))) return -1;
        double v = want_end ? r->t1 : r->t0;
        if (want_end ? v > best : v < best) best = v;
        any = true;
    }
    if (any) *out = best;
    return any ? 1 : 0;
}
[[nodiscard]] static bool bad_time(GCtx c[static 1], size_t i) { c->err = 2, c->errtask = i; return false; }
[[nodiscard]] static bool resolve(GCtx c[static 1], size_t i) {
    Task *t = &c->t[i];
    if (t->state == 2) return true;
    if (t->state == 1) { c->err = 1, c->errtask = i; return false; } /* cycle */
    t->state = 1;
    double t0 = 0, t1;
    Str st = t->start;
    if (!st.n) {
        if (i == 0) t0 = (double)days_from_civil(2026, 1, 1) * DAY; /* no anchor: arbitrary */
        else if (!resolve(c, i - 1)) return false;
        else t0 = c->t[i - 1].t1;
    } else if (str_starts(st, S("after "))) {
        int r = ref_time(c, (Str){.p = st.p + 6, .n = st.n - 6}, true, &t0);
        if (r < 0) return false;
        if (!r) t0 = today0();
    } else if (!parse_date(c->fmt, st, &t0)) {
        double base = 0;
        if (i) {
            if (!resolve(c, i - 1)) return false;
            base = c->t[i - 1].t1;
        }
        int r = add_duration(st, base, &t0);
        if (r < 0) return bad_time(c, i);
        if (!r) t0 = 0;
    }
    Str en = t->end;
    if (str_starts(en, S("until "))) {
        int r = ref_time(c, (Str){.p = en.p + 6, .n = en.n - 6}, false, &t1);
        if (r < 0) return false;
        if (!r) t1 = today0();
    } else {
        int r = add_duration(en, t0, &t1);
        if (r < 0) return bad_time(c, i);
        if (r) t1 = fix_excludes(c, t0, t1);
        else if (parse_date(c->fmt, en, &t1)) { if (c->inclusive) t1 += DAY; }
        else t1 = t0 + DAY;
    }
    if (t->tags & (T_MILE | T_VERT)) t1 = t0;
    if (t1 < t0) t1 = t0;
    if (!sane_t(t0) || !sane_t(t1)) return bad_time(c, i);
    t->t0 = t0, t->t1 = t1, t->state = 2;
    return true;
}

/* strftime subset for the axis */
static size_t fmt_time(Str f, double t, size_t cap, char out[static cap]) {
    static const char *const MON[] = {"January", "February", "March", "April", "May", "June", "July",
                                      "August", "September", "October", "November", "December"};
    static const char *const WD[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    int64_t z = (int64_t)floor(t / DAY), y;
    unsigned m, d;
    civil_from_days(z, &y, &m, &d);
    double ms = t - (double)z * DAY;
    unsigned H = (unsigned)(ms / 3600000), M = (unsigned)fmod(ms / 60000, 60), Sx = (unsigned)fmod(ms / 1000, 60);
    unsigned wd = (unsigned)((z % 7 + 7 + 4) % 7);
    size_t o = 0;
    for (size_t i = 0; i < f.n && o + 24 < cap; i++) {
        if (f.p[i] != '%' || i + 1 >= f.n) { out[o++] = f.p[i]; continue; }
        char k = f.p[++i];
        int r = 0;
        switch (k) {
        case 'Y': r = snprintf(out + o, cap - o, "%lld", (long long)y); break;
        case 'y': r = snprintf(out + o, cap - o, "%02d", (int)(((y % 100) + 100) % 100)); break;
        case 'm': r = snprintf(out + o, cap - o, "%02u", m); break;
        case 'd': r = snprintf(out + o, cap - o, "%02u", d); break;
        case 'e': r = snprintf(out + o, cap - o, "%2u", d); break;
        case 'H': r = snprintf(out + o, cap - o, "%02u", H); break;
        case 'I': r = snprintf(out + o, cap - o, "%02u", H % 12 ? H % 12 : 12); break;
        case 'p': r = snprintf(out + o, cap - o, "%s", H < 12 ? "AM" : "PM"); break;
        case 'M': r = snprintf(out + o, cap - o, "%02u", M); break;
        case 'S': r = snprintf(out + o, cap - o, "%02u", Sx); break;
        case 'b': r = snprintf(out + o, cap - o, "%.3s", MON[m - 1]); break;
        case 'B': r = snprintf(out + o, cap - o, "%s", MON[m - 1]); break;
        case 'a': r = snprintf(out + o, cap - o, "%.3s", WD[wd]); break;
        case 'A': r = snprintf(out + o, cap - o, "%s", WD[wd]); break;
        case 'j': r = snprintf(out + o, cap - o, "%03lld", (long long)(z - days_from_civil(y, 1, 1) + 1)); break;
        case '%': out[o] = '%'; r = 1; break;
        default: out[o] = '%'; out[o + 1] = k; r = 2; break;
        }
        if (r > 0) o += (size_t)r < cap - o ? (size_t)r : cap - o - 1;
    }
    return o;
}

/* task states as mermaid's gantt styles colour them: a crit task strokes critBorderColor and fills
 * critBkgColor, or the active/done fill when it is active/done too. Each state rule names .task as well,
 * and a crit task's every rule .crit, so the theme's rules (dcfg_theme_css, written after these and
 * only for the variables a theme changes) keep the same order of precedence */
constexpr char CSS[] =
    "#mermaid .sec0,#mermaid .sec2{fill:#6666ff;opacity:0.2;}#mermaid .sec1,#mermaid .sec3{fill:#fff400;opacity:0.2;}"
    "#mermaid .stitle{font-size:11px;fill:#333;}#mermaid .grid{stroke:lightgrey;opacity:.8;stroke-width:1px;}"
    "#mermaid .tick{font-size:10px;fill:#000;}#mermaid .exr{fill:#eee;stroke:none;}"
    "#mermaid .task{fill:#8a90dd;stroke:#534fbc;}#mermaid .task.active{fill:#bfc7ff;stroke:#534fbc;}"
    "#mermaid .task.done{fill:#d3d3d3;stroke:grey;}#mermaid .task.crit{fill:red;stroke:#ff8888;}"
    "#mermaid .task.crit.active{fill:#bfc7ff;stroke:#ff8888;}#mermaid .task.crit.done{fill:#d3d3d3;stroke:#ff8888;}"
    "#mermaid .tin{fill:#fff;font-size:11px;}#mermaid .tout{fill:#000;font-size:11px;}"
    "#mermaid .done+.tin,#mermaid .tin.dk{fill:#000;}#mermaid .today{stroke:red;stroke-width:2px;fill:none;}"
    "#mermaid .vert{stroke:navy;stroke-width:4px;}#mermaid .vtx{fill:navy;font-size:11px;}#mermaid .ttl{font-size:18px;}";

enum : int { TU_MS, TU_SEC, TU_MIN, TU_HOUR, TU_DAY, TU_WEEK, TU_MONTH };
static int64_t gt_fdiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static int64_t gt_pmod(int64_t a, int64_t b) { int64_t r = a % b; return r < 0 ? r + b : r; }
static int64_t gt_ceil_to(int64_t tm, int64_t unit) { int64_t q = gt_fdiv(tm, unit); return tm - q * unit ? q + 1 : q; }
/* first d3 interval.every(k) boundary at or after t: the boundary field
 * (ms/second/minute/hour of its parent, day of month, week count from the
 * week containing the epoch, month index) must be a multiple of k */
static double tick_align(double t, int unit, int64_t k, int week_start) {
    int64_t tm = (int64_t)ceil(t);
    if (unit == TU_MONTH) {
        int64_t z = gt_fdiv(tm, (int64_t)DAY), y;
        unsigned mo, d;
        civil_from_days(z, &y, &mo, &d);
        int64_t mm = y * 12 + (mo - 1) + (d != 1 || tm != z * (int64_t)DAY);
        mm += (k - gt_pmod(mm, k)) % k;
        int64_t yy = mm >= 0 ? mm / 12 : (mm - 11) / 12;
        return (double)days_from_civil(yy, (unsigned)(mm - yy * 12) + 1, 1) * DAY;
    }
    if (unit == TU_DAY || unit == TU_WEEK) {
        int64_t z = gt_ceil_to(tm, (int64_t)DAY);
        if (unit == TU_WEEK) {
            int64_t wd = gt_pmod(z, 7) + 4; /* weekday of day z, 0 = sunday */
            if (wd >= 7) wd -= 7;
            z += (week_start - wd + 7) % 7;
            int64_t anchor = -((4 - week_start + 7) % 7); /* that weekday on/before the epoch */
            z += ((k - gt_pmod(gt_fdiv(z - anchor, 7), k)) % k) * 7;
            return (double)z * DAY;
        }
        int64_t y0, y1;
        unsigned m0, d0, m1, d1;
        civil_from_days(z, &y0, &m0, &d0);
        int64_t z1 = z + (k - (d0 - 1) % k) % k;
        civil_from_days(z1, &y1, &m1, &d1);
        if (y1 != y0 || m1 != m0) z1 = days_from_civil(y1, m1, 1); /* day intervals restart monthly */
        return (double)z1 * DAY;
    }
    static const int64_t UMS[] = {1, 1000, 60000, 3600000};
    static const int64_t PARENT[] = {1000, 60, 60, 24};
    int64_t u = gt_ceil_to(tm, UMS[unit]) * UMS[unit], u0 = u;
    int64_t f = gt_pmod(gt_fdiv(u, UMS[unit]), PARENT[unit]);
    if (gt_pmod(f, k)) {
        u += (k - gt_pmod(f, k)) * UMS[unit];
        if (gt_pmod(gt_pmod(gt_fdiv(u, UMS[unit]), PARENT[unit]), k)) u = gt_ceil_to(u0, UMS[unit] * PARENT[unit]) * UMS[unit] * PARENT[unit];
    }
    return (double)u;
}

DIAG_FN(gantt_render) {
    LineIt it = {.s = src, .n = n, .i = off};
    Str line;
    size_t lo;
    if (!dg_next_line(&it, &line, &lo)) return diag_fail(err_off, msg, off, "empty gantt");
    GCtx c = {.fmt = S("YYYY-MM-DD")};
    Str axis = S("%Y-%m-%d"), tick = {}, today_style = {};
    bool compact = str_starts(dcfg_get_str(S("gantt.displayMode")), S("compact")) || str_starts(dcfg_get_str(S("displayMode")), S("compact"));
    { /* config defaults; in-diagram axisFormat/tickInterval lines override */
        Str ca = dcfg_get_str(S("gantt.axisFormat")), ct = dcfg_get_str(S("gantt.tickInterval"));
        if (ca.n && ca.n <= 64) axis = ca;
        if (ct.n && ct.n <= 32) tick = ct;
    }
    int week_start = 0;
    VEC(Str) secs = {};
    VEC(Task) tv = {};
    VEC(Str) exraw = {};
    while (dg_next_line(&it, &line, &lo)) {
        Str rest = line, w = dg_word(&rest);
        rest = str_trim(rest);
        if (str_eq(w, S("title"))) { title = rest; continue; }
        if (str_eq(w, S("dateFormat"))) { c.fmt = rest; continue; }
        if (str_eq(w, S("axisFormat"))) { axis = rest; continue; }
        if (str_eq(w, S("tickInterval"))) { tick = rest; continue; }
        if (str_eq(w, S("inclusiveEndDates"))) { c.inclusive = true; continue; }
        if (str_eq(w, S("excludes"))) {
            for (Str e = rest, x; str_next_item(&e, ',', &x);) {
                for (Str ww = x; ww.n;) {
                    Str y = dg_word(&ww);
                    if (!y.n) break;
                    if (eq_ci(y, "weekends")) c.ex_weekends = true;
                    else if (wd_index(y) >= 0) c.exwd |= (uint8_t)(1u << wd_index(y));
                    else if (!VEC_PUSH(a, &exraw, y)) return MMD_ERR_NOMEM;
                }
            }
            continue;
        }
        if (str_eq(w, S("todayMarker"))) { /* mermaid accepts comma-separated declarations */
            char *st = ANEW(a, char, rest.n + 1);
            if (!st) return MMD_ERR_NOMEM;
            for (size_t k = 0; k < rest.n; k++) st[k] = rest.p[k] == ',' ? ';' : rest.p[k];
            today_style = (Str){.p = st, .n = rest.n};
            continue;
        }
        if (str_eq(w, S("weekend"))) { c.fri_weekend = str_eq(dg_word(&rest), S("friday")); continue; }
        if (str_eq(w, S("weekday"))) {
            static const Str WD[] = {S("sunday"), S("monday"), S("tuesday"), S("wednesday"), S("thursday"), S("friday"), S("saturday")};
            Str d = dg_word(&rest);
            for (int k = 0; k < (int)countof(WD); k++) if (str_eq(d, WD[k])) week_start = k;
            continue;
        }
        if (str_starts(w, S("displayMode"))) { /* "displayMode: compact" / "displayMode compact" */
            Str v = str_trim(w.n > 11 ? (Str){.p = w.p + 11, .n = w.n - 11} : rest);
            if (v.n && v.p[0] == ':') v = str_trim((Str){.p = v.p + 1, .n = v.n - 1});
            if (!v.n) v = rest;
            compact = str_starts(v, S("compact"));
            continue;
        }
        if (str_eq(w, S("click"))) continue;
        if (str_eq(w, S("section"))) { if (!VEC_PUSH(a, &secs, rest)) return MMD_ERR_NOMEM; continue; }
        const char *col = memchr(line.p, ':', line.n);
        if (!col) return diag_fail(err_off, msg, lo, "expected 'task name : spec'");
        Task t = {.name = str_trim((Str){.p = line.p, .n = (size_t)(col - line.p)}),
                  .sec = secs.n ? (uint32_t)secs.n - 1 : 0};
        Str spec = (Str){.p = col + 1, .n = line.n - (size_t)(col + 1 - line.p)};
        Str parts[3];
        size_t np = 0;
        while (spec.n) {
            const char *cm = memchr(spec.p, ',', spec.n);
            size_t k = cm ? (size_t)(cm - spec.p) : spec.n;
            Str x = str_trim((Str){.p = spec.p, .n = k});
            spec = cm ? (Str){.p = cm + 1, .n = spec.n - k - 1} : (Str){};
            if (str_eq(x, S("done"))) t.tags |= T_DONE;
            else if (str_eq(x, S("active"))) t.tags |= T_ACTIVE;
            else if (str_eq(x, S("crit"))) t.tags |= T_CRIT;
            else if (str_eq(x, S("milestone"))) t.tags |= T_MILE;
            else if (str_eq(x, S("vert"))) t.tags |= T_VERT;
            else if (np < 3) parts[np++] = x;
            else return diag_fail(err_off, msg, (size_t)(x.p - src), "too many task fields");
        }
        if (!np) return diag_fail(err_off, msg, lo, "task needs an end or duration");
        if (np == 1) t.end = parts[0];
        else if (np == 2) t.start = parts[0], t.end = parts[1];
        else t.id = parts[0], t.start = parts[1], t.end = parts[2];
        if (!t.name.n) return diag_fail(err_off, msg, lo, "empty task name");
        if (!VEC_PUSH(a, &tv, t)) return MMD_ERR_NOMEM;
    }
    if (!tv.n) { /* mermaid draws an empty 784x100 canvas (title only) */
        if (!buf_reserve(out, 2048 + title.n)) return MMD_ERR_NOMEM;
        BBox bb = {0, 0, 776, 92};
        if (title.n) { BBox tb = dg_tbox(title, 18, 27, 388, 21, true, "middle", TB_MIDDLE); bb_add(&bb, tb.x0, tb.y0, tb.x1, tb.y1); }
        DG_HEAD(out, bb, 4, "gantt", CSS);
        if (title.n) dg_text(out, title, 18, 388, 21, "middle", "ttl");
        buf_lit(out, "</svg>\n");
        return MMD_OK;
    }
    for (size_t i = 0; i < exraw.n; i++) {
        double t;
        if (parse_date(c.fmt, exraw.v[i], &t) || parse_date(S("YYYY-MM-DD"), exraw.v[i], &t))
            if (!VEC_PUSH(a, &c.exdays, floor(t / DAY))) return MMD_ERR_NOMEM;
    }
    c.t = tv.v, c.nt = tv.n;
    for (size_t i = 0; i < tv.n; i++)
        if (!resolve(&c, i))
            return diag_fail(err_off, msg, (size_t)(tv.v[c.errtask].name.p - src),
                             c.err == 2 ? "task time out of range" : "cyclic task dependency");
    double lo_t = 1e300, hi_t = -1e300;
    for (size_t i = 0; i < tv.n; i++) {
        if (tv.v[i].t0 < lo_t) lo_t = tv.v[i].t0;
        if (tv.v[i].t1 > hi_t) hi_t = tv.v[i].t1;
    }
    if (hi_t <= lo_t) hi_t = lo_t + DAY;

    /* geometry (mermaid defaults: barHeight 20, barGap 4, topPadding 50, leftPadding 75) */
    const double BH = fmin(fmax(dcfg_num("gantt.barHeight", 20), 4), 200);
    const double GAP = fmin(fmax(dcfg_num("gantt.barGap", 4), 0), 100);
    const double TOP = fmin(fmax(dcfg_num("gantt.topPadding", 50), 0), 500);
    const double LEFT = fmin(fmax(dcfg_num("gantt.leftPadding", 75), 0), 1000);
    double left = LEFT;
    for (size_t i = 0; i < secs.n; i++) {
        double tw = text_width(secs.v[i], 11) + 20;
        if (tw > left) left = tw;
    }
    /* rows: vert markers take none; compact mode packs a section's tasks into the first free row */
    uint32_t *row = ANEW(a, uint32_t, tv.n + 1);
    double *rend = ANEW(a, double, tv.n + 1);
    if (!row || !rend) return MMD_ERR_NOMEM;
    size_t nrows = 0;
    for (size_t i = 0; i < tv.n;) {
        size_t j = i, base = nrows, used = 0;
        while (j < tv.n && tv.v[j].sec == tv.v[i].sec) j++;
        for (size_t k = i; k < j; k++) {
            if (tv.v[k].tags & T_VERT) { row[k] = (uint32_t)base; continue; }
            size_t r = used;
            if (compact)
                for (r = 0; r < used; r++) if (rend[r] <= tv.v[k].t0 + 1e-6) break;
            if (r == used) used++;
            rend[r] = tv.v[k].t1 > tv.v[k].t0 ? tv.v[k].t1 : tv.v[k].t0 + 1e-3;
            row[k] = (uint32_t)(base + r);
        }
        nrows = base + (used ? used : 1);
        i = j;
    }
    /* ticks */
    /* d3 time-scale intervals (scale.ticks(10)): mermaid's default axis density */
    static const double STEPS[] = {1000, 5000, 15000, 30000, 60000, 300000, 900000, 1800000, 3600000,
                                   3 * 3600000.0, 6 * 3600000.0, 12 * 3600000.0, DAY, 2 * DAY, 7 * DAY};
    double step = 7 * DAY;
    bool months = false;
    int tunit = TU_WEEK;
    int64_t tevery = 1;
    size_t tj = 0;
    if (tick.n) { /* mermaid ignores anything but /^[1-9][0-9]*(millisecond|second|minute|hour|day|week|month)$/ */
        size_t k = 0;
        while (k < tick.n && (unsigned)(tick.p[k] - '0') < 10u) k++;
        Str u = {.p = tick.p + k, .n = tick.n - k};
        static const Str U[] = {S("millisecond"), S("second"), S("minute"), S("hour"), S("day"), S("week"), S("month")};
        bool ok = k && tick.p[0] != '0';
        tj = 0;
        while (tj < countof(U) && !str_eq(u, U[tj])) tj++;
        if (!ok || tj == countof(U)) tick = (Str){};
    }
    if (tick.n) {
        Str tk = tick;
        size_t k = 0;
        while (k < tk.n && (unsigned)(tk.p[k] - '0') < 10u) k++;
        double v = 0;
        static const double EST[] = {1, 1000, 60000, 3600000.0, DAY, 7 * DAY, 30 * DAY};
        bool ok = k && tj < 7 && dg_parse_num((Str){.p = tk.p, .n = k}, &v) && isfinite(v) && v >= 1 && v <= 1e9 && v == floor(v);
        double est = ok ? v * EST[tj] : 0;
        /* mermaid skips a custom interval that would generate over 10000 ticks */
        if (!ok || !(est > 0) || !isfinite(est) || ceil((hi_t - lo_t) / est) > 10000) tick = (Str){};
        else tunit = (int)tj, tevery = (int64_t)v, months = tj == TU_MONTH, step = tj == TU_MONTH ? v : est;
    }
    if (!tick.n) {
        /* d3 tickInterval: target span/10, take the neighbouring interval with the closer ratio */
        double target = (hi_t - lo_t) / 10;
        static const double LONG[] = {30 * DAY, 91 * DAY, 365 * DAY};
        size_t n = countof(STEPS), i = 0;
        while (i < n && STEPS[i] <= target) i++;
        if (i == 0) step = STEPS[0];
        else if (i < n) step = target / STEPS[i - 1] < STEPS[i] / target ? STEPS[i - 1] : STEPS[i];
        else {
            size_t j = 0;
            while (j < countof(LONG) && LONG[j] <= target) j++;
            double prev = j ? LONG[j - 1] : STEPS[n - 1], next = j < countof(LONG) ? LONG[j] : 0;
            double pick = next && target / prev >= next / target ? next : prev;
            if (j == countof(LONG)) { /* years: d3 picks a nice multiple */
                double yrs = target / (365 * DAY), m = pow(10, floor(log10(yrs))), f = yrs / m;
                step = 12 * m * (f < 1.5 ? 1 : f < 3.5 ? 2 : f < 7.5 ? 5 : 10), months = true;
            } else if (pick >= 30 * DAY) step = pick == 30 * DAY ? 1 : pick == 91 * DAY ? 3 : 12, months = true;
            else step = pick;
        }
        if (months) tunit = TU_MONTH, tevery = (int64_t)step;
        else if (step >= 7 * DAY && fmod(step, 7 * DAY) == 0) tunit = TU_WEEK, tevery = (int64_t)(step / (7 * DAY));
        else if (step >= DAY) tunit = TU_DAY, tevery = (int64_t)(step / DAY);
        else if (fmod(step, 3600000) == 0) tunit = TU_HOUR, tevery = (int64_t)(step / 3600000);
        else if (fmod(step, 60000) == 0) tunit = TU_MIN, tevery = (int64_t)(step / 60000);
        else if (fmod(step, 1000) == 0) tunit = TU_SEC, tevery = (int64_t)(step / 1000);
        else tunit = TU_MS, tevery = (int64_t)step;
        if (tevery < 1) tevery = 1;
    }
    /* width: mermaid-cli renders into an 800px page with an 8px body margin, so the container is 784px wide */
    char lab[96];
    double W = 784, maxlab = 0;
    { Str uw = dcfg_get_str(S("gantt.useWidth")); double v; if (uw.n && dg_parse_num(uw, &v) && v >= 100 && v <= 20000) W = v; }
    /* tick times: aligned to the interval's boundaries (d3 interval.every) */
    double TK[600];
    size_t ntk = 0;
    for (double t = tick_align(lo_t, tunit, tevery, week_start); ntk < countof(TK) && t <= hi_t + 1e-6 && sane_t(t);) {
        TK[ntk++] = t;
        double nt = tick_align(t + 1, tunit, tevery, week_start);
        if (!(nt > t)) break;
        t = nt;
    }
    for (size_t k = 0; k < ntk; k++) {
        double t = TK[k];
        double lw = text_width((Str){.p = lab, .n = fmt_time(axis, t, sizeof lab, lab)}, 10);
        if (lw > maxlab) maxlab = lw;
    }
    double plot = W - left - 75, sc = plot / (hi_t - lo_t);
    BBox bb = {0, 0, W, nrows * (BH + GAP) + 2 * TOP}; /* ganttRenderer: viewBox 0 0 w (tasks*(barHeight+barGap) + 2*topPadding) */
    const double tiy = dcfg_bool("gantt.topAxis", false) ? fmax(fmin(25, TOP - 32), 16) : 25;
    if (title.n) { BBox tb = dg_tbox(title, 18, 27, W / 2, tiy, true, "middle", TB_MIDDLE); bb_add(&bb, tb.x0, tb.y0, tb.x1, tb.y1); }
    if (!buf_reserve(out, 4096 + tv.n * 700)) return MMD_ERR_NOMEM;
    DG_HEAD(out, bb, 0, "gantt", CSS);
    /* section stripes */
    for (size_t i = 0; i < tv.n;) {
        size_t j = i;
        while (j < tv.n && tv.v[j].sec == tv.v[i].sec) j++;
        char cls[8];
        snprintf(cls, sizeof cls, "sec%u", tv.v[i].sec % 4);
        size_t r0 = row[i], r1 = r0 + 1;
        for (size_t k = i; k < j; k++) if (row[k] + 1u > r1) r1 = row[k] + 1u;
        dg_rect(out, 0, TOP + r0 * (BH + GAP) - 2, W - 75 / 2.0, (r1 - r0) * (BH + GAP), 0, cls);
        if (secs.n) dg_text(out, secs.v[tv.v[i].sec], 11, 10, TOP + (r0 + r1) * (BH + GAP) / 2.0 - 2, "start", "stitle");
        i = j;
    }
    /* excluded days (mermaid shades runs of excluded days in #eee) */
    if (c.ex_weekends || c.exwd || c.exdays.n) {
        double d0 = floor(lo_t / DAY), d1 = ceil(hi_t / DAY), gb = TOP + nrows * (BH + GAP) - 2;
        for (double d = d0; d < d1 && d - d0 < 4000;) {
            if (!excluded(&c, d)) { d++; continue; }
            double e = d;
            while (e < d1 && excluded(&c, e)) e++;
            double xa = left + (fmax(d * DAY, lo_t) - lo_t) * sc, xb = left + (fmin(e * DAY, hi_t) - lo_t) * sc;
            if (xb > xa) dg_rect(out, xa, TOP - 2, xb - xa, gb - TOP + 2, 0, "exr");
            d = e;
        }
    }
    /* grid + axis labels */
    double gy0 = TOP - 2, gy1 = TOP + nrows * (BH + GAP) - 2;
    const bool top_axis = dcfg_bool("gantt.topAxis", false);
    /* deviate from mermaid: labels wider than the tick spacing would overprint, so label every m-th tick */
    double mind = INFINITY;
    for (size_t k = 1; k < ntk; k++) mind = fmin(mind, (TK[k] - TK[k - 1]) * sc);
    size_t every = ntk > 1 && mind > 0 && maxlab + 6 > mind ? (size_t)ceil((maxlab + 6) / mind) : 1, shown = 0;
    for (size_t k = 0; k < ntk; k++) {
        double t = TK[k];
        if (t < lo_t - 1e-6) continue;
        double x = left + (t - lo_t) * sc;
        dg_line(out, x, gy0, x, gy1, "grid");
        if (shown++ % every) continue;
        size_t len = fmt_time(axis, t, sizeof lab, lab);
        dg_text(out, (Str){.p = lab, .n = len}, 10, x, gy1 + 14, "middle", "tick");
        if (top_axis) dg_text(out, (Str){.p = lab, .n = len}, 10, x, gy0 - 10, "middle", "tick");
    }
    /* tasks */
    for (size_t i = 0; i < tv.n; i++) {
        const Task *t = &tv.v[i];
        double y = TOP + row[i] * (BH + GAP), x0 = round(left + (t->t0 - lo_t) * sc), x1 = round(left + (t->t1 - lo_t) * sc); /* d3 scaleTime().rangeRound */
        char cls[40];
        int ncls = snprintf(cls, sizeof cls, "task%s%s%s", t->tags & T_CRIT ? " crit" : "", t->tags & T_DONE ? " done" : "",
                 t->tags & T_ACTIVE ? " active" : "");
        if (t->tags & T_VERT) {
            dg_line(out, x0, gy0, x0, gy1, "vert");
            dg_text(out, t->name, 11, x0, gy1 + 28, "middle", "vtx");
            continue;
        }
        if (t->tags & T_MILE) {
            double s = BH * 0.75 / 2, cy = y + BH / 2;
            buf_lit(out, "<path class=\""); buf_put(out, (size_t)ncls, cls); buf_lit(out, "\" d=\"M");
            buf_pt(out, x0, cy - s); buf_ch(out, 'L'); buf_pt(out, x0 + s, cy); buf_ch(out, 'L'); buf_pt(out, x0, cy + s);
            buf_ch(out, 'L'); buf_pt(out, x0 - s, cy); buf_lit(out, "Z\"/>");
            /* label past the right edge would be clipped: put it left of the diamond */
            if (x0 + s + 5 + text_width(t->name, 11) <= W) dg_text(out, t->name, 11, x0 + s + 5, cy, "start", "tout");
            else dg_text(out, t->name, 11, x0 - s - 5, cy, "end", "tout");
            continue;
        }
        dg_rect(out, x0, y, x1 - x0, BH, 3, cls);
        double tw = text_width(t->name, 11);
        if (tw + 8 <= x1 - x0) dg_text(out, t->name, 11, (x0 + x1) / 2, y + BH / 2, "middle", t->tags & (T_DONE | T_ACTIVE) ? "tin dk" : "tin");
        else if (x1 + 5 + tw <= W) dg_text(out, t->name, 11, x1 + 5, y + BH / 2, "start", "tout");
        else dg_text(out, t->name, 11, x0 - 5, y + BH / 2, "end", "tout");
    }
    /* today marker: MMD_TODAY=YYYY-MM-DD overrides the clock (reproducible output) */
    if (!str_eq(today_style, S("off"))) {
        double now = (double)time(nullptr) * 1000;
        const char *env = getenv("MMD_TODAY");
        if (env) parse_date(S("YYYY-MM-DD"), (Str){.p = env, .n = strlen(env)}, &now);
        if (now >= lo_t && now <= hi_t) {
            double x = left + (now - lo_t) * sc;
            buf_lit(out, "<line class=\"today\" x1=\""); buf_num(out, x); buf_lit(out, "\" x2=\""); buf_num(out, x);
            buf_lit(out, "\" y1=\""); buf_num(out, gy0 - 8); buf_lit(out, "\" y2=\""); buf_num(out, gy1 + 4);
            if (today_style.n) { buf_lit(out, "\" style=\""); buf_xml(out, today_style); }
            buf_lit(out, "\"/>");
        }
    }
    /* top axis tick labels sit at TOP-12: keep the title's descenders clear of them */
    if (title.n) dg_text(out, title, 18, W / 2, tiy, "middle", "ttl");
    buf_lit(out, "</svg>\n");
    return out->oom ? MMD_ERR_NOMEM : MMD_OK;
}
