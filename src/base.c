#include "base.h"

#include <math.h>
#include <stdatomic.h>
#include <stdckdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

locale_t c_locale_enter(void) {
    static _Atomic(locale_t) cached;
    locale_t c = atomic_load_explicit(&cached, memory_order_acquire);
    if (!c) {
        locale_t made = newlocale(LC_ALL_MASK, "C", (locale_t)0), seen = nullptr;
        if (!made) return (locale_t)0;
        if (atomic_compare_exchange_strong(&cached, &seen, made)) c = made;
        else freelocale(made), c = seen; /* another thread won */
    }
    return uselocale(c);
}

constexpr size_t ARENA_MIN_BLOCK = 64 * 1024;

void *arena_alloc_slow(Arena a[static 1], size_t size, size_t align) {
    ArenaBlock *b = a->head;
    if (b) {
        size_t off = (b->used + (align - 1)) & ~(align - 1);
        if (off <= b->cap && b->cap - off >= size) {
            b->used = off + size;
            a->last = b->data + off;
            a->last_size = size;
            return a->last;
        }
    }
    size_t cap = ARENA_MIN_BLOCK;
    if (b && b->cap < (size_t)64 << 20) cap = b->cap * 2;
    size_t need = 0;
    if (ckd_add(&need, size, align)) return a->oom = true, nullptr;
    if (cap < need) cap = need;
    size_t total = 0;
    if (ckd_add(&total, cap, sizeof(ArenaBlock))) return a->oom = true, nullptr;
    ArenaBlock *nb = malloc(total);
    if (!nb) return a->oom = true, nullptr;
    nb->next = b;
    nb->cap = cap;
    nb->used = size;
    a->head = nb;
    a->last = nb->data;
    a->last_size = size;
    return nb->data;
}

void *arena_grow(Arena a[static 1], void *old, size_t cap[static 1], size_t elem, size_t align) {
#ifdef MMD_FAULT_INJECT
    if (mmd_fault_inject()) return a->oom = true, nullptr;
#endif
    size_t ncap = 0;
    if (*cap ? ckd_mul(&ncap, *cap, 2) : (ncap = 8, false)) return a->oom = true, nullptr;
    size_t oldb = 0, newb = 0;
    if (ckd_mul(&oldb, *cap, elem) || ckd_mul(&newb, ncap, elem)) return a->oom = true, nullptr;
    ArenaBlock *b = a->head;
    /* in-place growth if old is the most recent allocation */
    if (old && old == a->last && b) {
        unsigned char *op = old;
        size_t off = (size_t)(op - b->data);
        if (b->cap - off >= newb) {
            b->used = off + newb;
            a->last_size = newb;
            *cap = ncap;
            return old;
        }
    }
    void *np = arena_alloc(a, newb, align);
    if (!np) return nullptr;
    if (old && oldb) memcpy(np, old, oldb);
    *cap = ncap;
    return np;
}

void arena_free(Arena a[static 1]) {
    ArenaBlock *b = a->head;
    while (b) {
        ArenaBlock *nx = b->next;
        free(b);
        b = nx;
    }
    *a = (Arena){};
}

void arena_reset(Arena a[static 1]) {
    ArenaBlock *b = a->head;
    a->oom = false; /* both paths below start clean: a failed allocation must not stick across a reset */
    if (!b) return;
    size_t total = 0;
    unsigned nb = 0;
    for (ArenaBlock *c = b; c; c = c->next) total += c->cap, nb++;
    if (nb > 1) {
        arena_free(a);
        ArenaBlock *n = malloc(sizeof(ArenaBlock) + total);
        if (!n) return; /* fall back to lazy allocation */
        *n = (ArenaBlock){.cap = total};
        a->head = n;
    } else {
        b->used = 0;
    }
    a->last = nullptr;
    a->last_size = 0;
}

Str arena_strdup(Arena a[static 1], Str s) {
    char *p = arena_alloc(a, s.n + 1, 1);
    if (!p) return (Str){};
    if (s.n) memcpy(p, s.p, s.n);
    p[s.n] = 0;
    return (Str){.p = p, .n = s.n};
}

Str str_cat(Arena a[static 1], size_t n, const Str parts[static n]) {
    size_t len = 0;
    for (size_t i = 0; i < n; i++)
        if (ckd_add(&len, len, parts[i].n)) return (Str){};
    char *p = arena_alloc(a, len + 1, 1);
    if (!p) return (Str){};
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (parts[i].n) memcpy(p + k, parts[i].p, parts[i].n);
        k += parts[i].n;
    }
    p[k] = 0;
    return (Str){.p = p, .n = k};
}

/* insert keys[idx] into t[0..cap), unless an equal key is already there (first wins) */
static void stridx_put(uint32_t *t, size_t cap, const Str *keys, size_t idx) {
    size_t h = hash_str(keys[idx]) & (cap - 1);
    for (;; h = (h + 1) & (cap - 1)) {
        uint32_t e = t[h];
        if (!e) { t[h] = (uint32_t)idx + 1; return; }
        if (str_eq(keys[e - 1], keys[idx])) return;
    }
}

bool stridx_rebuild(Arena a[static 1], StrIdx ix[static 1], size_t n, const Str *keys) {
    size_t cap = 16;
    while (cap < 2 * n) cap *= 2;
    uint32_t *t = ANEW(a, uint32_t, cap);
    if (!t) return false;
    memset(t, 0, cap * sizeof *t);
    for (size_t v = 0; v < n; v++) stridx_put(t, cap, keys, v);
    *ix = (StrIdx){.t = t, .cap = cap, .n = n};
    return true;
}

bool stridx_add(Arena a[static 1], StrIdx ix[static 1], const Str *keys, size_t idx) {
    if ((idx + 1) * 2 > ix->cap) return stridx_rebuild(a, ix, idx + 1, keys);
    stridx_put(ix->t, ix->cap, keys, idx);
    ix->n = idx + 1;
    return true;
}

bool buf_reserve_slow(Buf b[static 1], size_t extra) {
    if (b->oom) return false;
    size_t need = 0, plus1 = 0;
    if (ckd_add(&plus1, extra, 1) || ckd_add(&need, b->n, plus1)) goto fail; /* +1: room for the terminator */
    size_t ncap = b->cap ? b->cap : 4096;
    while (ncap < need) {
        if (ckd_mul(&ncap, ncap, 2)) goto fail;
    }
    char *np = realloc(b->p, ncap);
    if (!np) goto fail;
    b->p = np;
    b->cap = ncap;
    return true;
fail:
    b->oom = true;
    return false;
}

static const char DIGITS2[201] =
    "00010203040506070809101112131415161718192021222324252627282930313233343536373839"
    "40414243444546474849505152535455565758596061626364656667686970717273747576777879"
    "8081828384858687888990919293949596979899";

static inline size_t u64_to_str(uint64_t v, char out[static 24]) {
    char tmp[24];
    size_t i = sizeof tmp;
    while (v >= 100) {
        unsigned d = (unsigned)(v % 100);
        v /= 100;
        tmp[--i] = DIGITS2[d * 2 + 1];
        tmp[--i] = DIGITS2[d * 2];
    }
    if (v >= 10) {
        tmp[--i] = DIGITS2[v * 2 + 1];
        tmp[--i] = DIGITS2[v * 2];
    } else {
        tmp[--i] = (char)('0' + v);
    }
    size_t len = sizeof tmp - i;
    memcpy(out, tmp + i, len);
    return len;
}

void buf_int(Buf b[static 1], int64_t v) {
    if (!buf_reserve(b, 24)) return;
    char *o = b->p + b->n;
    uint64_t u = (uint64_t)v;
    if (v < 0) {
        *o++ = '-';
        u = 0 - u;
        b->n++;
    }
    b->n += u64_to_str(u, o);
}

/* fixed 2-decimal, trimmed; writes at most 26 bytes, returns the count */
static size_t fmt_num_slow(char *o, double v) {
    if (!(v == v) || v > 1e15 || v < -1e15) v = 0; /* NaN / absurd guard */
    int64_t c = (int64_t)(v * 100.0 + (v < 0 ? -0.5 : 0.5));
    size_t k = 0;
    uint64_t u = (uint64_t)c;
    if (c < 0) {
        o[k++] = '-';
        u = 0 - u;
    }
    uint64_t ip = u / 100;
    unsigned fp = (unsigned)(u % 100);
    if (ip < 10) o[k++] = (char)('0' + ip);
    else if (ip < 100) { memcpy(o + k, DIGITS2 + ip * 2, 2); k += 2; }
    else if (ip < 10000) { /* typical SVG coordinate: two digit pairs, no division loop */
        unsigned hi = (unsigned)ip / 100, lo = (unsigned)ip % 100;
        if (hi >= 10) { memcpy(o + k, DIGITS2 + hi * 2, 2); k += 2; }
        else o[k++] = (char)('0' + hi);
        memcpy(o + k, DIGITS2 + lo * 2, 2); k += 2;
    } else k += u64_to_str(ip, o + k);
    if (fp) {
        o[k++] = '.';
        o[k++] = (char)('0' + fp / 10);
        if (fp % 10) o[k++] = (char)('0' + fp % 10);
    }
    return k;
}

[[gnu::always_inline]] static inline size_t fmt_num(char *o, double v) {
    double t = v * 100.0;
    if (!(t > -999999.0 && t < 999999.0)) return fmt_num_slow(o, v); /* also NaN */
    int32_t c = (int32_t)(t + (v < 0 ? -0.5 : 0.5)); /* same double expression as the slow path */
    char *p = o;
    uint32_t u = (uint32_t)c;
    if (c < 0) *p++ = '-', u = 0 - u;
    uint32_t ip = u / 100, fp = u - ip * 100;
    if (ip >= 100) {
        uint32_t hi = ip / 100, lo = ip - hi * 100;
        if (hi >= 10) memcpy(p, DIGITS2 + hi * 2, 2), p += 2;
        else *p++ = (char)('0' + hi);
        memcpy(p, DIGITS2 + lo * 2, 2), p += 2;
    } else if (ip >= 10) memcpy(p, DIGITS2 + ip * 2, 2), p += 2;
    else *p++ = (char)('0' + ip);
    if (fp) {
        *p++ = '.';
        memcpy(p, DIGITS2 + fp * 2, 2);
        p += 1 + (fp % 10 != 0);
    }
    return (size_t)(p - o);
}

#ifdef MMD_FMT_TEST
size_t mmd_fmt_fast(char *o, double v) { return fmt_num(o, v); }
size_t mmd_fmt_slow(char *o, double v) { return fmt_num_slow(o, v); }
#endif

void buf_num(Buf b[static 1], double v) {
    if (!buf_reserve(b, 26)) return;
    b->n += fmt_num(b->p + b->n, v);
}

void buf_pt(Buf b[static 1], double x, double y) {
    if (!buf_reserve(b, 54)) return;
    char *o = b->p + b->n;
    size_t k = fmt_num(o, x);
    o[k++] = ',';
    k += fmt_num(o + k, y);
    b->n += k;
}

/* Shortest digits g·10^q that read back as a, for 1e-4 <= a < 2^53 (chart and bench data), by exact
 * integer arithmetic: a = m·2^-s; scaled by 10^k to 17 or 18 digits, the decimals that round to a
 * form the integer interval [lo, hi] (ends included when m is even: round-half-even). The multiple
 * of the largest power of ten inside it, nearest a, is the answer: no trailing zero, at most 17 digits
 * (the interval at 18 digits is over 10 wide, so it always holds a multiple of ten). */
static bool shortest_fast(double a, uint64_t g[static 1], int q[static 1]) {
    static constexpr uint64_t P10[] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000,
                                       1000000000, 10000000000, 100000000000, 1000000000000};
    if (!(a >= 1e-4 && a < 0x1p53)) return false;
    uint64_t bits;
    memcpy(&bits, &a, sizeof bits);
    int ex = (int)(bits >> 52);
    uint64_t m = (bits & ((1ull << 52) - 1)) | 1ull << 52;
    unsigned sh = (unsigned)(1076 - ex);
    int e10 = ((ex - 1023) * 78913) >> 18; /* floor(log10 a) or one less */
    unsigned k = (unsigned)(16 - e10);       /* 1..21: products stay below 2^126 */
    unsigned __int128 P = (unsigned __int128)P10[k > 12 ? 12 : k] * P10[k > 12 ? k - 12 : 0];
    unsigned __int128 xl = (2 * m - 1) * P, xm = 2 * m * P, xh = (2 * m + 1) * P; /* ×2^-sh */
    if (m == 1ull << 52 && ex > 1) /* the gap below a power of two is half as wide */
        xl = (4 * m - 1) * P, xm *= 2, xh *= 2, sh++;
    bool incl = !(m & 1);
    unsigned __int128 lo = xl >> sh, hi = xh >> sh;
    if (lo << sh != xl || !incl) lo++;
    if (hi << sh == xh && !incl) hi--;
    uint64_t L = (uint64_t)lo, H = (uint64_t)hi, p10 = 1;
    unsigned t = 0;
    while ((L + 9) / 10 <= H / 10) L = (L + 9) / 10, H /= 10, p10 *= 10, t++;
    /* the multiple of p10 nearest the exact a·10^k = x + rem·2^-sh, ties to even (as JavaScript and
     * Python's repr() choose) */
    uint64_t x = (uint64_t)(xm >> sh), r2 = x % p10 * 2, c = x / p10;
    unsigned __int128 rem2 = (xm - ((unsigned __int128)x << sh)) << 1, one = (unsigned __int128)1 << sh;
    int cmp = r2 > p10 ? 1 : r2 + 1 < p10 ? -1 : r2 == p10 ? rem2 != 0 : (rem2 > one) - (rem2 < one);
    c += cmp > 0 || (cmp == 0 && (c & 1));
    *g = c < L ? L : c > H ? H : c;
    *q = (int)t - (int)k;
    return true;
}

size_t num_shortest(double a, char dig[static 17], int e[static 1]) {
    uint64_t g;
    int q;
    char t[40];
    if (shortest_fast(a, &g, &q)) {
        size_t k = u64_to_str(g, t);
        memcpy(dig, t, k);
        *e = q + (int)k;
        return k;
    }
    /* elsewhere: the shortest %.*e that reads back (round-tripping is monotonic in the precision) */
    int lo = 0, hi = 16;
    locale_t host = c_locale_enter();
    while (lo < hi) {
        int m = (lo + hi) / 2;
        snprintf(t, sizeof t, "%.*e", m, a);
        if (strtod(t, nullptr) == a) hi = m; else lo = m + 1;
    }
    snprintf(t, sizeof t, "%.*e", lo, a);
    uselocale(host);
    size_t k = 0;
    const char *x = strchr(t, 'e');
    for (const char *p = t; p < x; p++) if (*p != '.') dig[k++] = *p;
    *e = (int)strtol(x + 1, nullptr, 10) + 1;
    return k;
}

size_t fmt_js(double v, char out[static 32]) {
    char *o = out;
    if (isnan(v)) { memcpy(out, "NaN", 4); return 3; }
    if (v < 0) *o++ = '-', v = -v;
    if (isinf(v)) { memcpy(o, "Infinity", 9); return (size_t)(o - out) + 8; }
    if (v == 0) { memcpy(out, "0", 2); return 1; } /* -0 too: v < 0 is false for it */
    if (v < 0x1p53 && v == (double)(uint64_t)v) { /* the common integer, exactly */
        o += u64_to_str((uint64_t)v, o);
        *o = 0;
        return (size_t)(o - out);
    }
    char d[17];
    int e;
    size_t k = num_shortest(v, d, &e);
    if (e > 21 || e <= -6) {
        *o++ = d[0];
        if (k > 1) *o++ = '.', memcpy(o, d + 1, k - 1), o += k - 1;
        *o++ = 'e', *o++ = e > 0 ? '+' : '-';
        o += u64_to_str((uint64_t)(e > 0 ? e - 1 : 1 - e), o);
    } else if (e <= 0) {
        *o++ = '0', *o++ = '.';
        memset(o, '0', (size_t)-e), o += -e;
        memcpy(o, d, k), o += k;
    } else if ((size_t)e >= k) {
        memcpy(o, d, k), o += k;
        memset(o, '0', (size_t)e - k), o += (size_t)e - k;
    } else {
        memcpy(o, d, (size_t)e), o += e;
        *o++ = '.';
        memcpy(o, d + e, k - (size_t)e), o += k - (size_t)e;
    }
    *o = 0;
    return (size_t)(o - out);
}

typedef struct { char n[8]; uint32_t c; } Ent;
constexpr Ent ENTS[] = {
    {"AElig", 198},
    {"Aacute", 193},
    {"Acirc", 194},
    {"Agrave", 192},
    {"Alpha", 913},
    {"Aring", 197},
    {"Atilde", 195},
    {"Auml", 196},
    {"Beta", 914},
    {"Ccedil", 199},
    {"Dagger", 8225},
    {"Delta", 916},
    {"Eacute", 201},
    {"Ecirc", 202},
    {"Egrave", 200},
    {"Euml", 203},
    {"Gamma", 915},
    {"Iacute", 205},
    {"Icirc", 206},
    {"Igrave", 204},
    {"Iuml", 207},
    {"Lambda", 923},
    {"Ntilde", 209},
    {"Oacute", 211},
    {"Ocirc", 212},
    {"Ograve", 210},
    {"Omega", 937},
    {"Oslash", 216},
    {"Otilde", 213},
    {"Ouml", 214},
    {"Phi", 934},
    {"Pi", 928},
    {"Prime", 8243},
    {"Psi", 936},
    {"Sigma", 931},
    {"Theta", 920},
    {"Uacute", 218},
    {"Ucirc", 219},
    {"Ugrave", 217},
    {"Uuml", 220},
    {"aacute", 225},
    {"acirc", 226},
    {"acute", 180},
    {"aelig", 230},
    {"agrave", 224},
    {"alpha", 945},
    {"amp", 38},
    {"and", 8743},
    {"apos", 39},
    {"aring", 229},
    {"asymp", 8776},
    {"atilde", 227},
    {"auml", 228},
    {"beta", 946},
    {"brvbar", 166},
    {"bull", 8226},
    {"cap", 8745},
    {"ccedil", 231},
    {"cedil", 184},
    {"cent", 162},
    {"check", 10003},
    {"chi", 967},
    {"clubs", 9827},
    {"copy", 169},
    {"cross", 10007},
    {"cup", 8746},
    {"curren", 164},
    {"dArr", 8659},
    {"dagger", 8224},
    {"darr", 8595},
    {"deg", 176},
    {"delta", 948},
    {"diams", 9830},
    {"divide", 247},
    {"eacute", 233},
    {"ecirc", 234},
    {"egrave", 232},
    {"empty", 8709},
    {"epsilon", 949},
    {"equiv", 8801},
    {"eta", 951},
    {"euml", 235},
    {"euro", 8364},
    {"exist", 8707},
    {"forall", 8704},
    {"frac12", 189},
    {"frac14", 188},
    {"frac34", 190},
    {"gamma", 947},
    {"ge", 8805},
    {"gt", 62},
    {"hArr", 8660},
    {"harr", 8596},
    {"hearts", 9829},
    {"hellip", 8230},
    {"iacute", 237},
    {"icirc", 238},
    {"iexcl", 161},
    {"igrave", 236},
    {"infin", 8734},
    {"int", 8747},
    {"iota", 953},
    {"iquest", 191},
    {"isin", 8712},
    {"iuml", 239},
    {"kappa", 954},
    {"lArr", 8656},
    {"lambda", 955},
    {"laquo", 171},
    {"larr", 8592},
    {"lceil", 8968},
    {"ldquo", 8220},
    {"le", 8804},
    {"lfloor", 8970},
    {"loz", 9674},
    {"lsquo", 8216},
    {"lt", 60},
    {"macr", 175},
    {"mdash", 8212},
    {"micro", 181},
    {"middot", 183},
    {"minus", 8722},
    {"mu", 956},
    {"nabla", 8711},
    {"nbsp", 160},
    {"ndash", 8211},
    {"ne", 8800},
    {"not", 172},
    {"notin", 8713},
    {"ntilde", 241},
    {"nu", 957},
    {"num", 35},
    {"oacute", 243},
    {"ocirc", 244},
    {"ograve", 242},
    {"omega", 969},
    {"omicron", 959},
    {"oplus", 8853},
    {"or", 8744},
    {"ordf", 170},
    {"ordm", 186},
    {"oslash", 248},
    {"otilde", 245},
    {"otimes", 8855},
    {"ouml", 246},
    {"para", 182},
    {"part", 8706},
    {"permil", 8240},
    {"perp", 8869},
    {"phi", 966},
    {"pi", 960},
    {"plusmn", 177},
    {"pound", 163},
    {"prime", 8242},
    {"psi", 968},
    {"quot", 34},
    {"rArr", 8658},
    {"radic", 8730},
    {"raquo", 187},
    {"rarr", 8594},
    {"rceil", 8969},
    {"rdquo", 8221},
    {"reg", 174},
    {"rfloor", 8971},
    {"rho", 961},
    {"rsquo", 8217},
    {"sdot", 8901},
    {"sect", 167},
    {"semi", 59},
    {"shy", 173},
    {"sigma", 963},
    {"spades", 9824},
    {"star", 9734},
    {"starf", 9733},
    {"sub", 8834},
    {"sum", 8721},
    {"sup", 8835},
    {"sup1", 185},
    {"sup2", 178},
    {"sup3", 179},
    {"szlig", 223},
    {"tau", 964},
    {"theta", 952},
    {"times", 215},
    {"trade", 8482},
    {"uArr", 8657},
    {"uacute", 250},
    {"uarr", 8593},
    {"ucirc", 251},
    {"ugrave", 249},
    {"uml", 168},
    {"upsilon", 965},
    {"uuml", 252},
    {"xi", 958},
    {"yen", 165},
    {"yuml", 255},
    {"zeta", 950}
};

/* HTML named entity -> code point (0 if unknown); names are case-sensitive */
uint32_t ent_lookup(size_t n, const char s[static n]) {
    size_t lo = 0, hi = countof(ENTS);
    while (lo < hi) {
        size_t m = (lo + hi) / 2;
        int c = strncmp(ENTS[m].n, s, n);
        if (!c && (n >= sizeof ENTS[m].n || ENTS[m].n[n])) c = n >= sizeof ENTS[m].n ? -1 : 1;
        if (!c) return ENTS[m].c;
        if (c < 0) lo = m + 1; else hi = m;
    }
    return 0;
}
/* XML 1.0 Char production */
static inline bool xml_char(uint32_t cp) {
    return cp == 0x9 || cp == 0xA || cp == 0xD || (cp >= 0x20 && cp <= 0xD7FF) || (cp >= 0xE000 && cp <= 0xFFFD) ||
           (cp >= 0x10000 && cp <= 0x10FFFF);
}

void buf_xml(Buf b[restrict static 1], Str s) {
    size_t i = 0, run = 0;
    while (i < s.n) {
        i = scan_xml_plain(s.n, s.p, i); /* bulk-skip bytes needing no escape */
        if (i >= s.n) break;
        char c = s.p[i];
        const char *rep = nullptr;
        size_t rl = 0;
        switch (c) {
        case '<': rep = "&lt;"; rl = 4; break;
        case '>': rep = "&gt;"; rl = 4; break;
        case '&': rep = "&amp;"; rl = 5; break;
        case '"': rep = "&quot;"; rl = 6; break;
        case '#': {
            /* mermaid entity: #name; or #123; */
            size_t j = ent_end(s.n, s.p, i);
            if (j) {
                uint32_t cp = 0;
                if ((unsigned)(s.p[i + 1] - '0') < 10u) { /* #123;: all digits and a legal XML code point, else literal */
                    uint64_t v = 0;
                    bool ok = true;
                    for (size_t k = i + 1; k < j; k++) {
                        unsigned d = (unsigned)(s.p[k] - '0');
                        if (d > 9 || (v = v * 10 + d) > 0x10FFFF) { ok = false; break; }
                    }
                    if (ok && xml_char((uint32_t)v)) cp = (uint32_t)v;
                } else cp = ent_lookup(j - i - 1, s.p + i + 1);
                buf_put(b, i - run, s.p + run);
                if (!cp) buf_put(b, j - i + 1, s.p + i); /* unknown/invalid: literal */
                else {
                    char nb[16];
                    int k = snprintf(nb, sizeof nb, "&#%u;", (unsigned)cp);
                    buf_put(b, (size_t)k, nb);
                }
                i = j + 1;
                run = i;
                continue;
            }
            break;
        }
        default:
            if (xml_ctl(c)) { rep = " "; rl = 1; }
            break;
        }
        if (rep) {
            buf_put(b, i - run, s.p + run);
            buf_put(b, rl, rep);
            run = i + 1;
        }
        i++;
    }
    buf_put(b, s.n - run, s.p + run);
}

void buf_xml_attr(Buf b[restrict static 1], Str s) {
    for (size_t i = 0; i < s.n; i++) {
        unsigned char ch = (unsigned char)s.p[i];
        switch (ch) {
        case '&': buf_lit(b, "&amp;"); break;
        case '<': buf_lit(b, "&lt;"); break;
        case '>': buf_lit(b, "&gt;"); break;
        case '"': buf_lit(b, "&quot;"); break;
        case '\'': buf_lit(b, "&#39;"); break;
        default: if (ch >= 0x20 && ch != 0x7f) buf_ch(b, (char)ch); /* drop control bytes (invalid in XML) */
        }
    }
}

bool str_next_item(Str list[static 1], char sep, Str item[static 1]) {
    while (list->n && list->p[0] == sep) list->p++, list->n--;
    if (!list->n) return false;
    char q = 0;
    int depth = 0;
    size_t i = 0;
    for (; i < list->n; i++) {
        char c = list->p[i];
        if (q) { if (c == q) q = 0; continue; }
        if (c == '"' || c == '\'') q = c;
        else if (c == '(') depth++;
        else if (c == ')' && depth) depth--;
        else if (c == sep && !depth) break;
    }
    *item = str_trim((Str){.p = list->p, .n = i});
    list->p += i;
    list->n -= i;
    if (list->n && list->p[0] == sep) list->p++, list->n--;
    return true;
}

void src_line_col(size_t n, const char s[static n], size_t off, uint32_t line[static 1], uint32_t col[static 1]) {
    *line = 1, *col = 1;
    if (off > n) off = n;
    for (size_t i = 0; i < off; i++)
        if (s[i] == '\n') (*line)++, *col = 1;
        else (*col)++;
}

#ifdef MMD_PROFILE
#include <stdio.h>
#include <string.h>
#include <x86intrin.h>
static struct { const char *n; uint64_t c; } prof_tab[64];
static size_t prof_nt;
static uint64_t prof_t, prof_runs;
static void prof_dump(void) {
    uint64_t tot = 0;
    for (size_t i = 0; i < prof_nt; i++) tot += prof_tab[i].c;
    fprintf(stderr, "phase cycles/render (%llu renders)\n", (unsigned long long)prof_runs);
    for (size_t i = 0; i < prof_nt; i++)
        fprintf(stderr, "  %-10s %10.0f  %5.1f%%\n", prof_tab[i].n, (double)prof_tab[i].c / (double)prof_runs,
                100.0 * (double)prof_tab[i].c / (double)tot);
    fprintf(stderr, "  %-10s %10.0f\n", "total", (double)tot / (double)prof_runs);
}
void prof_mark(const char *name) {
    uint64_t t = __rdtsc();
    if (!*name) {
        if (!prof_runs++) atexit(prof_dump);
        prof_t = t;
        return;
    }
    size_t i = 0;
    while (i < prof_nt && strcmp(prof_tab[i].n, name)) i++;
    if (i == prof_nt && prof_nt < 64) prof_tab[prof_nt++].n = name;
    if (i < 64) prof_tab[i].c += t - prof_t;
    prof_t = __rdtsc();
}
#endif
