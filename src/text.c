#include <stdlib.h>
#include "text.h"
#include "eaw_tbl.inc"
#include <math.h>

/* Liberation Sans (metric-compatible with Arial, the face MMD_FONT_FAMILY declares)
 * advance widths in 1/2048 em for U+0020..U+007E and U+00A0..U+00FF.
 * Generated from the font's hmtx. */
constexpr uint16_t ASCII_W[95] = {
    569, 569, 727, 1139, 1139, 1821, 1366, 391, 682, 682, 797, 1196, 569, 682, 569, 569,
    1139, 1139, 1139, 1139, 1139, 1139, 1139, 1139, 1139, 1139, 569, 569, 1196, 1196, 1196, 1139,
    2079, 1366, 1366, 1479, 1479, 1366, 1251, 1593, 1479, 569, 1024, 1366, 1139, 1706, 1479, 1593,
    1366, 1593, 1479, 1366, 1251, 1479, 1366, 1933, 1366, 1366, 1251, 569, 569, 569, 961, 1139,
    682, 1139, 1139, 1024, 1139, 1139, 569, 1139, 1139, 455, 455, 1024, 455, 1706, 1139, 1139,
    1139, 1139, 682, 1024, 569, 1139, 1024, 1479, 1024, 1024, 1024, 684, 532, 684, 1196,
};
constexpr uint16_t LAT1_W[96] = {
    569, 682, 1139, 1139, 1139, 1139, 532, 1139, 682, 1509, 758, 1139, 1196, 682, 1509, 1131,
    819, 1124, 682, 682, 682, 1180, 1100, 682, 682, 682, 748, 1139, 1708, 1708, 1708, 1251,
    1366, 1366, 1366, 1366, 1366, 1366, 2048, 1479, 1366, 1366, 1366, 1366, 569, 569, 569, 569,
    1479, 1479, 1593, 1593, 1593, 1593, 1593, 1196, 1593, 1479, 1479, 1479, 1479, 1366, 1366, 1251,
    1139, 1139, 1139, 1139, 1139, 1139, 1821, 1024, 1139, 1139, 1139, 1139, 569, 569, 569, 569,
    1139, 1139, 1139, 1139, 1139, 1139, 1139, 1124, 1251, 1139, 1139, 1139, 1139, 1024, 1139, 1024,
};
/* kern-table pairs among printable ASCII (Chromium applies them by default):
 * KL maps a left char to its KT row (0 = no pairs), KT[row-1][right-32] in 1/2048 em. */
constexpr uint8_t KL[95] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 5, 0, 0, 0, 6, 0, 7, 0, 8, 0, 9, 10, 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 13, 0, 0, 0, 14, 15, 0, 16, 0, 0, 0, 0, 0};
constexpr int16_t KT[16][95] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -113, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -37, 0, 0, 0, 0, -37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {-113, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, -152, -76, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -37, -37, 0, -37, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -227, 0, -227, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -113, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {-76, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, -152, -152, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -76, 0, 0, 0, 0, 0},
    {-37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -264, 0, -264, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -37, 0, -37, -37, 0, -37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {-37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -227, -113, -227, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -227, -227, 0, 0, 0, 0, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -227, 0, -227, 0, -227, 0, 0, 0, -76, 0, 0, 0, 0, 0, -227, 0, 0, -76, -227, 0, -76, 0, -113, 0, -113, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -188, -113, -188, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -76, -76, 0, 0, 0, 0, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, 0, 0, -113, 0, 0, 0, -37, 0, 0, 0, 0, 0, -113, 0, 0, -76, 0, 0, -76, 0, 0, 0, -76, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -113, -37, -113, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -37, -37, 0, 0, 0, 0, 0, -76, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -76, 0, 0, 0, -37, 0, 0, 0, 0, 0, 0, 0, 0, 0, -37, 0, 0, -37, 0, 0, -37, 0, 0, 0, -18, 0, 0, 0, 0, 0},
    {-37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -264, -188, -264, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -113, -133, 0, 0, 0, 0, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, 0, 0, -188, 0, 0, 0, -76, 0, 0, 0, 0, 0, -188, -152, -188, 0, 0, 0, -113, -113, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -113, 0, -113, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -113, 0, -113, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -152, 0, -152, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};

static bool rng_has(size_t n, const uint32_t r[static n][2], uint32_t cp) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < r[mid][0]) hi = mid;
        else if (cp > r[mid][1]) lo = mid + 1;
        else return true;
    }
    return false;
}

/* Advances in 1/2048 em. ASCII/Latin-1 come from Liberation Sans (Arial-compatible).
 * Wide/fullwidth code points use 1em, matching Noto Sans CJK / YaHei / PingFang for
 * Han, kana and fullwidth forms. Nonspacing marks are 0. Halfwidth forms are 1/2 em.
 * Remaining code points use a Latin average (~0.58em). */
static inline unsigned cp_width(uint32_t cp) {
    if (cp >= 32 && cp < 127) return ASCII_W[cp - 32];
    if (cp < 32) return 0;
    if (cp >= 0xA0 && cp <= 0xFF) return LAT1_W[cp - 0xA0];
    /* CJK Unified Ideographs and Hangul Syllables: wide, no marks among them */
    if ((cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7A3)) return 2048;
    if (rng_has(countof(COMB_MN), COMB_MN, cp)) return 0;
    if (cp >= 0x1F300 && cp <= 0x1FAFF) return 2048; /* emoji pictographs, incl. East_Asian_Width=N */
    if ((cp >= 0xFF61 && cp <= 0xFFDC) || (cp >= 0xFFE8 && cp <= 0xFFEE)) return 1024;
    if (rng_has(countof(EAW_WF), EAW_WF, cp)) return 2048;
    return 1188;
}
/* mermaid entity #name; / #123; at s[i]=='#': decoded codepoint and byte length, 0 when not an entity */
static bool decode_ent(Str s, size_t i, uint32_t cp[static 1], size_t len[static 1]) {
    const unsigned char *p = (const unsigned char *)s.p;
    size_t j = ent_end(s.n, s.p, i);
    if (!j) return false;
    uint32_t e = (unsigned)(p[i + 1] - '0') < 10u ? (uint32_t)strtoul((const char *)p + i + 1, nullptr, 10)
                                                  : ent_lookup(j - i - 1, (const char *)p + i + 1);
    if (!e) return false;
    *cp = e, *len = j + 1 - i;
    return true;
}

/* Sum of advances plus kerning (1/2048 em), then Chromium's LayoutUnit snap: ceil to 1/64 px. */
double text_width(Str s, double fs) {
    int64_t acc = 0;
    const unsigned char *p = (const unsigned char *)s.p;
    size_t i = 0, n = s.n;
    uint32_t prev = 0;
    while (i < n) {
        unsigned c = p[i];
        if (c >= 32 && c < 127 && c != '#') { /* ASCII fast path: advance + kerning, as cp_width would */
            acc += ASCII_W[c - 32];
            if (prev && KL[prev - 32]) acc += KT[KL[prev - 32] - 1][c - 32];
            prev = c;
            i++;
            continue;
        }
        uint32_t cp = c;
        size_t len = 1;
        if (c == '#') { /* mermaid entity renders as one glyph */
            uint32_t e;
            size_t el;
            if (decode_ent(s, i, &e, &el)) { cp = e; len = el; goto have; }
        }
        if (c >= 0xF0 && i + 3 < n) { cp = ((c & 7u) << 18) | ((p[i + 1] & 63u) << 12) | ((p[i + 2] & 63u) << 6) | (p[i + 3] & 63u); len = 4; }
        else if (c >= 0xE0 && i + 2 < n) { cp = ((c & 15u) << 12) | ((p[i + 1] & 63u) << 6) | (p[i + 2] & 63u); len = 3; }
        else if (c >= 0xC0 && i + 1 < n) { cp = ((c & 31u) << 6) | (p[i + 1] & 63u); len = 2; }
    have:
        acc += cp_width(cp);
        if (cp >= 32 && cp < 127 && prev && KL[prev - 32]) acc += KT[KL[prev - 32] - 1][cp - 32];
        prev = cp >= 32 && cp < 127 ? cp : 0;
        i += len;
    }
    if (acc <= 0) return 0;
    return ceil((double)acc * fs * 64.0 / 2048.0 - 1e-9) / 64.0;
}

size_t label_br_len(Str s, size_t i) {
    if (i + 4 > s.n || s.p[i] != '<' || (s.p[i + 1] | 32) != 'b' || (s.p[i + 2] | 32) != 'r') return 0;
    size_t j = i + 3;
    while (j < s.n && (s.p[j] == ' ' || s.p[j] == '\t')) j++;
    if (j < s.n && s.p[j] == '/') j++;
    return j < s.n && s.p[j] == '>' ? j + 1 - i : 0;
}

Str label_normalize(Arena a[static 1], Str raw, bool ok[static 1]) {
    *ok = true;
    Str s = str_trim(raw);
    bool md = false;
    if (s.n >= 2 && s.p[0] == '"' && s.p[s.n - 1] == '"') {
        s.p++, s.n -= 2;
        if (s.n >= 2 && s.p[0] == '`' && s.p[s.n - 1] == '`') { s.p++, s.n -= 2; md = true; }
    }
    bool need = false;
    for (size_t i = 0; i < s.n; i++) {
        char c = s.p[i];
        if (c == '<' || (md && (c == '*' || c == '_' || c == '\n'))) { need = true; break; }
    }
    if (!need) return s;
    char *o = arena_alloc(a, s.n + 1, 1);
    if (!o) { *ok = false; return (Str){}; }
    size_t k = 0;
    for (size_t i = 0; i < s.n; i++) {
        size_t bl = 0;
        char c = s.p[i];
        if (c == '<' && (bl = label_br_len(s, i))) { o[k++] = '\n'; i += bl - 1; continue; }
        if (md && (c == '*' || c == '_')) continue; /* basic markdown: drop emphasis markers */
        if (md && c == '\n') {
            while (k && o[k - 1] == ' ') k--;
            o[k++] = '\n';
            while (i + 1 < s.n && is_sp(s.p[i + 1])) i++;
            continue;
        }
        o[k++] = c;
    }
    o[k] = 0;
    return (Str){.p = o, .n = k};
}

bool label_next_line(Str s, size_t pos[static 1], Str line[static 1]) {
    if (*pos > s.n) return false;
    const char *st = s.p + *pos;
    const char *nl = s.n > *pos ? memchr(st, '\n', s.n - *pos) : nullptr;
    size_t len = nl ? (size_t)(nl - st) : s.n - *pos;
    *line = (Str){.p = st, .n = len};
    *pos += len + 1;
    return true;
}

/* "Open Sans" (C4 labels) ASCII advances in 1/1000 em, measured in Chromium; kerning ignored.
 * Non-ASCII falls back to the default face's advance. */
constexpr unsigned short OS_ADV[95] = {260,264,398,646,572,827,729,219,295,295,551,572,259,322,263,367,572,572,572,572,572,572,572,572,572,572,263,263,572,572,572,432,896,632,646,630,726,556,516,727,737,279,269,612,522,899,753,778,602,778,617,548,551,729,596,923,578,559,572,327,367,327,572,438,277,556,612,479,612,562,336,543,613,252,252,525,252,926,613,602,612,612,409,477,356,613,500,775,523,501,469,375,549,375,572};
double text_width_os(Str s, double fs) {
    double acc = 0;
    size_t i = 0;
    while (i < s.n) {
        unsigned char c = (unsigned char)s.p[i];
        if (c == '#') { /* entities render as one glyph, as text_width measures them */
            uint32_t cp;
            size_t el;
            if (decode_ent(s, i, &cp, &el)) {
                if (cp >= 32 && cp < 127) acc += OS_ADV[cp - 32] * fs / 1000.0;
                else if (cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                    char u[4];
                    size_t k = 0;
                    if (cp < 0x80) u[k++] = (char)cp;
                    else if (cp < 0x800) u[k++] = (char)(0xC0 | cp >> 6), u[k++] = (char)(0x80 | (cp & 63));
                    else if (cp < 0x10000) u[k++] = (char)(0xE0 | cp >> 12), u[k++] = (char)(0x80 | ((cp >> 6) & 63)), u[k++] = (char)(0x80 | (cp & 63));
                    else u[k++] = (char)(0xF0 | cp >> 18), u[k++] = (char)(0x80 | ((cp >> 12) & 63)), u[k++] = (char)(0x80 | ((cp >> 6) & 63)), u[k++] = (char)(0x80 | (cp & 63));
                    acc += text_width((Str){.p = u, .n = k}, fs);
                } else acc += cp_width(cp) * fs / 2048.0;
                i += el;
                continue;
            }
        }
        if (c >= 32 && c < 127) { acc += OS_ADV[c - 32] * fs / 1000.0; i++; continue; }
        size_t j = i + 1;
        while (j < s.n && ((unsigned char)s.p[j] & 0xC0) == 0x80) j++;
        acc += text_width((Str){.p = s.p + i, .n = j - i}, fs);
        i = j;
    }
    return acc;
}

void label_measure_f(Str s, double fs, double (*meas)(Str, double), double w[static 1], unsigned lines[static 1]) {
    size_t pos = 0;
    Str ln;
    double mw = 0;
    unsigned k = 0;
    if (s.n == 0) { *w = 0, *lines = 0; return; }
    while (label_next_line(s, &pos, &ln)) mw = fmax(mw, meas(ln, fs)), k++;
    *w = mw, *lines = k;
}

void label_measure(Str s, double fs, double w[static 1], unsigned lines[static 1]) { label_measure_f(s, fs, text_width, w, lines); }
