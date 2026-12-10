#ifndef MMD_BASE_H
#define MMD_BASE_H
#include <locale.h>
#include <stdalign.h>
#include <stdckdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdcountof.h>
#include <string.h>

#define MMD_LIKELY(x) __builtin_expect(!!(x), 1)
#define MMD_UNLIKELY(x) __builtin_expect(!!(x), 0)

/* ---- zero-copy string view ---- */
typedef struct Str {
    const char *p;
    size_t n;
} Str;

#define S(lit) ((Str){.p = (lit), .n = sizeof(lit) - 1})

static inline bool str_eq(Str a, Str b) { return a.n == b.n && (a.n == 0 || memcmp(a.p, b.p, a.n) == 0); }
/* ASCII only, whatever the locale: mermaid syntax is ASCII and UTF-8 bytes must pass through */
static inline unsigned char ascii_lower(char c) { return (unsigned char)c + ((unsigned)(c - 'A') < 26u ? 32 : 0); }
static inline bool str_ieq(Str a, Str b) {
    if (a.n != b.n) return false;
    for (size_t i = 0; i < a.n; i++)
        if (ascii_lower(a.p[i]) != ascii_lower(b.p[i])) return false;
    return true;
}
/* control bytes XML text can't carry; \t and \n pass through */
static inline bool xml_ctl(char c) { return (unsigned char)c < 0x20 && c != '\t' && c != '\n'; }
/* ---- 16-bytes-at-a-time scanners (SSE2; scalar tail / fallback) ----
 * Each returns the first index >= i (and < n) whose byte is NOT in the class, or n. */
#if defined(__SSE2__)
#include <emmintrin.h>
#define SCAN16(cond_vec, cond_scalar)                                                       \
    for (; i + 16 <= n; i += 16) {                                                          \
        __m128i v = _mm_loadu_si128((const __m128i *)(const void *)(s + i));                \
        unsigned m = (unsigned)_mm_movemask_epi8(cond_vec) ^ 0xFFFFu;                       \
        if (m) return i + (size_t)__builtin_ctz(m);                                          \
    }                                                                                        \
    for (; i < n && (cond_scalar); i++) {}                                                   \
    return i;
/* identifier bytes: [0-9A-Za-z_] and >= 0x80 */
static inline size_t scan_id(size_t n, const char s[static n], size_t i) {
    #define C_ (unsigned char)s[i]
    SCAN16(_mm_or_si128(
               _mm_or_si128(_mm_cmplt_epi8(v, _mm_setzero_si128()), /* >= 0x80 */
                            _mm_cmpeq_epi8(v, _mm_set1_epi8('_'))),
               _mm_or_si128(
                   _mm_and_si128(_mm_cmpgt_epi8(v, _mm_set1_epi8('0' - 1)), _mm_cmplt_epi8(v, _mm_set1_epi8('9' + 1))),
                   _mm_and_si128(_mm_cmpgt_epi8(_mm_or_si128(v, _mm_set1_epi8(32)), _mm_set1_epi8('a' - 1)),
                                 _mm_cmplt_epi8(_mm_or_si128(v, _mm_set1_epi8(32)), _mm_set1_epi8('z' + 1))))),
           (C_ >= 0x80 || C_ == '_' || (unsigned)(C_ - '0') < 10u || (unsigned)((C_ | 32) - 'a') < 26u))
    #undef C_
}
/* blanks: ' ' '\t' '\r' */
static inline size_t scan_sp(size_t n, const char s[static n], size_t i) {
    if (i < n && s[i] != ' ' && s[i] != '\t' && s[i] != '\r') return i; /* common: no blank at all */
    SCAN16(_mm_or_si128(_mm_or_si128(_mm_cmpeq_epi8(v, _mm_set1_epi8(' ')), _mm_cmpeq_epi8(v, _mm_set1_epi8('\t'))),
                        _mm_cmpeq_epi8(v, _mm_set1_epi8('\r'))),
           (s[i] == ' ' || s[i] == '\t' || s[i] == '\r'))
}
/* XML-plain bytes: not < > & " # and not a control char other than \t \n */
static inline size_t scan_xml_plain(size_t n, const char s[static n], size_t i) {
    SCAN16(_mm_andnot_si128(
               _mm_or_si128(_mm_or_si128(_mm_or_si128(_mm_cmpeq_epi8(v, _mm_set1_epi8('<')), _mm_cmpeq_epi8(v, _mm_set1_epi8('>'))),
                                         _mm_or_si128(_mm_cmpeq_epi8(v, _mm_set1_epi8('&')), _mm_cmpeq_epi8(v, _mm_set1_epi8('"')))),
                            _mm_or_si128(_mm_cmpeq_epi8(v, _mm_set1_epi8('#')),
                                         _mm_andnot_si128(_mm_or_si128(_mm_cmpeq_epi8(v, _mm_set1_epi8('\t')), _mm_cmpeq_epi8(v, _mm_set1_epi8('\n'))),
                                                          _mm_and_si128(_mm_cmpgt_epi8(v, _mm_set1_epi8(-1)), _mm_cmplt_epi8(v, _mm_set1_epi8(0x20)))))),
               _mm_set1_epi8(-1)),
           !(s[i] == '<' || s[i] == '>' || s[i] == '&' || s[i] == '"' || s[i] == '#' || xml_ctl(s[i])))
}
#undef SCAN16
#else
static inline size_t scan_id(size_t n, const char s[static n], size_t i) {
    for (; i < n; i++) { unsigned char c = (unsigned char)s[i]; if (!(c >= 0x80 || c == '_' || (unsigned)(c - '0') < 10u || (unsigned)((c | 32) - 'a') < 26u)) break; }
    return i;
}
static inline size_t scan_sp(size_t n, const char s[static n], size_t i) {
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) i++;
    return i;
}
static inline size_t scan_xml_plain(size_t n, const char s[static n], size_t i) {
    for (; i < n; i++) { char c = s[i]; if (c == '<' || c == '>' || c == '&' || c == '"' || c == '#' || xml_ctl(c)) break; }
    return i;
}
#endif

static inline bool is_sp(char c) { return c == ' ' || c == '\t' || c == '\r'; }
/* ASCII word byte [0-9A-Za-z_]; bytes >= 0x80 are not word bytes here (scan_id admits them, this does not) */
static inline bool is_word_byte(unsigned char c) {
    return c == '_' || (unsigned)(c - '0') < 10u || (unsigned)((c | 32) - 'a') < 26u;
}
static inline Str str_trim(Str s) {
    while (s.n && (is_sp(s.p[0]) || s.p[0] == '\n')) s.p++, s.n--;
    while (s.n && (is_sp(s.p[s.n - 1]) || s.p[s.n - 1] == '\n')) s.n--;
    return s;
}
/* s[i] == '#': index of the ';' closing a mermaid entity #name; / #123;, or 0 */
static inline size_t ent_end(size_t n, const char s[static n], size_t i) {
    size_t j = i + 1;
    while (j < n && j - i < 12 && ((unsigned)((s[j] | 32) - 'a') < 26u || (unsigned)(s[j] - '0') < 10u)) j++;
    return j < n && s[j] == ';' && j > i + 1 ? j : 0;
}
/* s ends in an entity, so its last ';' is not a statement terminator */
static inline bool ent_tail(Str s) {
    for (size_t i = s.n; i-- > 0 && s.n - i <= 12;)
        if (s.p[i] == '#') return ent_end(s.n, s.p, i) == s.n - 1;
    return false;
}
static inline bool str_starts(Str s, Str pre) { return s.n >= pre.n && memcmp(s.p, pre.p, pre.n) == 0; }
/* s[i, j); callers guarantee i <= j <= s.n */
static inline Str str_sub(Str s, size_t i, size_t j) { return (Str){.p = s.p + i, .n = j - i}; }
static inline Str str_from(Str s, size_t i) { return (Str){.p = s.p + i, .n = s.n - i}; }

/* ---- arena ---- */
typedef struct ArenaBlock ArenaBlock;
struct ArenaBlock {
    ArenaBlock *next;
    size_t cap, used;
    alignas(max_align_t) unsigned char data[];
};
typedef struct Arena {
    ArenaBlock *head;
    void *last; /* last allocation (for in-place growth) */
    size_t last_size;
    bool oom; /* an allocation failed: sticky, so a caller's fallback cannot hide it from render() */
} Arena;

[[nodiscard, gnu::malloc, gnu::alloc_size(2)]] void *arena_alloc_slow(Arena a[static 1], size_t size, size_t align);
#ifdef MMD_FAULT_INJECT
bool mmd_fault_inject(void); /* `make oom`: tests/internal/oom.c fails chosen arena allocations */
#endif
/* fresh, unaliased storage; arena_grow is not malloc-like (it may return old in place) */
[[nodiscard, gnu::malloc, gnu::alloc_size(2)]] static inline void *arena_alloc(Arena a[static 1], size_t size, size_t align) {
#ifdef MMD_FAULT_INJECT
    if (mmd_fault_inject()) return a->oom = true, nullptr;
#endif
    ArenaBlock *b = a->head;
    if (b) { /* bump fast path */
        size_t off = (b->used + (align - 1)) & ~(align - 1);
        if (off <= b->cap && b->cap - off >= size) {
            b->used = off + size;
            a->last = b->data + off;
            a->last_size = size;
            return a->last;
        }
    }
    return arena_alloc_slow(a, size, align);
}
[[nodiscard, gnu::malloc, gnu::alloc_size(2, 3)]]
static inline void *arena_alloc_array(Arena a[static 1], size_t n, size_t size, size_t align) {
    size_t total = 0;
    if (ckd_mul(&total, n, size)) return a->oom = true, nullptr;
    return arena_alloc(a, total ? total : 1, align);
}
/* grow an array previously allocated from the arena (or nullptr). */
[[nodiscard]] void *arena_grow(Arena a[static 1], void *old, size_t cap[static 1], size_t elem, size_t align);
void arena_free(Arena a[static 1]);
static inline void arena_freep(Arena a[static 1]) { arena_free(a); }
#define AUTO_ARENA [[gnu::cleanup(arena_freep)]]
/* Drop all allocations but keep (coalesced) memory for reuse. */
void arena_reset(Arena a[static 1]);
[[nodiscard]] Str arena_strdup(Arena a[static 1], Str s);
/* concatenation of n views, NUL-terminated; {} on OOM */
[[nodiscard]] Str str_cat(Arena a[static 1], size_t n, const Str parts[static n]);
#define STR_CAT(a, ...) str_cat((a), countof(((const Str[]){__VA_ARGS__})), (const Str[]){__VA_ARGS__})

#define ANEW(a, T, n) arena_alloc_array((a), (n), sizeof(T), alignof(T))

/* ---- Str index: Str keys (in a caller-owned array) -> position, by open addressing ----
 * Slots hold position+1 (0 = empty); cap is a power of two, load <= 1/2. The first of any
 * duplicate keys wins, matching a linear scan. ix->n counts the keys indexed so far: keys are
 * appended to the caller's array first, then stridx_add() indexes keys[ix->n]. */
typedef struct StrIdx {
    uint32_t *t;
    size_t cap, n;
} StrIdx;
/* 8 bytes a step; as well spread as FNV-1a and faster on ids longer than a few bytes */
[[nodiscard]] static inline uint64_t hash_str(Str s) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ s.n;
    size_t i = 0;
    for (; i + 8 <= s.n; i += 8) {
        uint64_t w;
        memcpy(&w, s.p + i, 8);
        h = (h ^ w) * 0xff51afd7ed558ccdull;
        h ^= h >> 32;
    }
    uint64_t t = 0;
    for (size_t k = 0; i < s.n; i++, k++) t |= (uint64_t)(unsigned char)s.p[i] << (k * 8);
    h = (h ^ t) * 0xc4ceb9fe1a85ec53ull;
    return h ^ (h >> 29);
}
/* position of id among keys[0..ix->n), or -1; inline: it is the parsers' per-reference lookup */
static inline int32_t stridx_find(const StrIdx ix[static 1], const Str *keys, Str id) {
    if (!ix->cap) return -1;
    for (size_t h = hash_str(id) & (ix->cap - 1);; h = (h + 1) & (ix->cap - 1)) {
        uint32_t e = ix->t[h];
        if (!e) return -1;
        if (str_eq(keys[e - 1], id)) return (int32_t)e - 1;
    }
}
/* index keys[idx] (idx == ix->n, already stored in the caller's array); false on OOM */
[[nodiscard]] bool stridx_add(Arena a[static 1], StrIdx ix[static 1], const Str *keys, size_t idx);
/* rebuild from keys[0..n); false (old table kept) on OOM */
[[nodiscard]] bool stridx_rebuild(Arena a[static 1], StrIdx ix[static 1], size_t n, const Str *keys);

/* typed growable vector living in an arena */
#define VEC(T) struct { T *v; size_t n, cap; }
#define VEC_PUSH(A, V, ...)                                                                       \
    ({                                                                                            \
        bool ok_ = true;                                                                          \
        if ((V)->n == (V)->cap) {                                                                 \
            typeof((V)->v) nv_ = arena_grow((A), (V)->v, &(V)->cap, sizeof *(V)->v,               \
                                            alignof(typeof(*(V)->v)));                            \
            if (nv_) (V)->v = nv_; else ok_ = false;                                              \
        }                                                                                         \
        if (ok_) (V)->v[(V)->n++] = (__VA_ARGS__);                                                \
        ok_;                                                                                      \
    })

/* ---- output buffer (malloc-backed, handed to user) ---- */
typedef struct Buf {
    char *p;
    size_t n, cap;
    bool oom;
} Buf;


/* ---- scope-bound cleanup ([[gnu::cleanup]]) ----
 * AUTOFREE char *p = malloc(n);   freed when p leaves scope
 * AUTO_ARENA Arena a = {};          arena_free(&a)
 * AUTO_BUF Buf b = {};              free(b.p)
 * AUTOCLOSE FILE *f = fopen(..);    fclose(f) if non-null
 * Hand ownership out with TAKE_PTR(p) / buf_take(&b), which null the
 * local so the cleanup becomes a no-op. */
static inline void freep(void *pp) { free(*(void **)pp); }
static inline void fclosep(FILE *fp[static 1]) { if (*fp) fclose(*fp); }
static inline void buf_freep(Buf b[static 1]) { free(b->p); }
#define AUTOFREE [[gnu::cleanup(freep)]]
#define AUTOCLOSE [[gnu::cleanup(fclosep)]]
#define AUTO_BUF [[gnu::cleanup(buf_freep)]]

/* Switch this thread to the C locale (made once) for printf/strtod; uselocale() the result to switch
 * back. If the locale can't be made this is a no-op and so is switching back: uselocale(0) only asks. */
[[nodiscard]] locale_t c_locale_enter(void);
#define TAKE_PTR(p) ({ auto take_ = (p); (p) = nullptr; take_; })
[[nodiscard]] static inline Buf buf_take(Buf b[static 1]) { Buf r = *b; *b = (Buf){}; return r; }

[[nodiscard]] bool buf_reserve_slow(Buf b[static 1], size_t extra);
[[nodiscard]] static inline bool buf_reserve(Buf b[static 1], size_t extra) {
    if (MMD_LIKELY(b->cap - b->n > extra)) return true;
    return buf_reserve_slow(b, extra);
}
/* appends never take their source from inside the destination Buf (it may move on reserve) */
static inline void buf_put_(Buf b[restrict static 1], size_t n, const char s[restrict static n]) {
    if (!buf_reserve(b, n)) return;
    memcpy(b->p + b->n, s, n);
    b->n += n;
}
/* zero-length appends are common (escape runs); [static 0] would be UB, so filter here */
#define buf_put(b, n, s) do { size_t n_ = (n); if (n_) buf_put_((b), n_, (s)); } while (0)
static inline void buf_str(Buf b[restrict static 1], Str s) { if (s.n) buf_put(b, s.n, s.p); }
static inline void buf_cstr(Buf b[restrict static 1], const char s[restrict static 1]) { buf_put(b, strlen(s), s); }
/* append a string literal; countof() rejects a pointer at compile time */
#define buf_lit(b, lit) buf_put((b), countof(lit) - 1, (lit))
static inline void buf_ch(Buf b[static 1], char c) {
    if (!buf_reserve(b, 1)) return;
    b->p[b->n++] = c;
}
void buf_num(Buf b[static 1], double v); /* fast fixed 2-decimal, trimmed */
void buf_pt(Buf b[static 1], double x, double y); /* "x,y" with buf_num formatting, one reserve */
void buf_int(Buf b[static 1], int64_t v);
/* shortest decimal digits that read back as a (finite, > 0): a = 0.dig × 10^*e, no trailing zero;
 * returns the digit count (1..17) */
size_t num_shortest(double a, char dig[static 17], int e[static 1]);
/* v as JavaScript's String(v) writes it, which is how mermaid prints chart values: shortest
 * round-trip digits, positional from 1e-6 up to 1e21, an exponent outside; -0 is "0".
 * NUL-terminated; returns the length (at most 25). */
size_t fmt_js(double v, char out[static 32]);
void buf_xml(Buf b[restrict static 1], Str s); /* XML-escape text, handles mermaid #entity; */
/* Escape s as an XML attribute value: & < > " ' are replaced (&#39; for '), control bytes and DEL dropped */
void buf_xml_attr(Buf b[restrict static 1], Str s);
/* HTML named entity -> code point (0 if unknown); defined in base.c */
uint32_t ent_lookup(size_t n, const char s[static n]);
/* Next item of a sep-separated list: sep inside "…", '…' or (…) does not split, items are trimmed,
 * leading and repeated seps are skipped (no empty items). Advances list past the item and its sep. */
[[nodiscard]] bool str_next_item(Str list[static 1], char sep, Str item[static 1]);
/* 1-based line/col (byte columns) of off in s[0..n); off is clamped to n */
void src_line_col(size_t n, const char s[static n], size_t off, uint32_t line[static 1], uint32_t col[static 1]);

#ifdef MMD_PROFILE
/* per-phase cycle accounting: time since the previous mark is charged to name ("" just resets);
 * totals print at exit, divided by the number of "" marks at render start (MMD_PROFILE builds only) */
void prof_mark(const char *name);
#define PMARK(name) prof_mark(name)
#else
#define PMARK(name) do { } while (0)
#endif
#endif
