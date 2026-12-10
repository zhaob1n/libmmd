// utf8.h — UTF-8 scalars: length, encode, strict decode, maximal-subpart stepping.
#ifndef MMD_UTF8_H
#define MMD_UTF8_H

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// UTF-8 byte length of a scalar (1..4).
static inline uint32_t utf8_len(uint32_t cp) { return cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4; }

// Encode a scalar as UTF-8; returns the number of bytes written (1..4). A surrogate takes its 3-byte form;
// nothing above U+10FFFF has one.
static inline size_t utf8_encode(uint32_t cp, uint8_t out[static 4]) {
    assert(cp <= 0x10FFFF);
    if (cp < 0x80) { out[0] = (uint8_t)cp; return 1; }
    if (cp < 0x800) { out[0] = (uint8_t)(0xC0 | cp >> 6); out[1] = (uint8_t)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) { out[0] = (uint8_t)(0xE0 | cp >> 12); out[1] = (uint8_t)(0x80 | (cp >> 6 & 63)); out[2] = (uint8_t)(0x80 | (cp & 63)); return 3; }
    out[0] = (uint8_t)(0xF0 | cp >> 18); out[1] = (uint8_t)(0x80 | (cp >> 12 & 63)); out[2] = (uint8_t)(0x80 | (cp >> 6 & 63)); out[3] = (uint8_t)(0x80 | (cp & 63));
    return 4;
}

// Decode the scalar at hay[i..len). UINT32_MAX unless the bytes are well-formed UTF-8: truncated
// sequences, overlongs, surrogates and values above U+10FFFF are rejected, so a decoded scalar is
// exactly utf8_len(cp) bytes long. What an invalid byte means (skip it, take it as Latin-1, fail)
// is the caller's policy.
static inline uint32_t utf8_decode(size_t len, const uint8_t hay[len], size_t i) {
    if (i >= len) return UINT32_MAX;
    uint8_t b = hay[i];
    if (b < 0x80) return b;
    size_t need; uint32_t c, min;
    if (b >= 0xC2 && b <= 0xDF) { need = 1; c = b & 0x1F; min = 0x80; }
    else if (b >= 0xE0 && b <= 0xEF) { need = 2; c = b & 0x0F; min = 0x800; }
    else if (b >= 0xF0 && b <= 0xF4) { need = 3; c = b & 0x07; min = 0x10000; }
    else return UINT32_MAX;
    if (len - i <= need) return UINT32_MAX;
    for (size_t k = 1; k <= need; k++) {
        uint8_t x = hay[i + k];
        if ((x & 0xC0) != 0x80) return UINT32_MAX;
        c = c << 6 | (x & 0x3F);
    }
    if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return UINT32_MAX;
    return c;
}

// Bytes from hay[i] (i < len) to the next character under the WHATWG / Unicode "maximal subpart" rule:
// a well-formed sequence is one character, and so is each maximal invalid subpart, which a decoder
// replaces by one U+FFFD (encoding_rs, bstr). *valid says which.
static inline size_t utf8_step(size_t len, const uint8_t hay[len], size_t i, bool valid[static 1]) {
    assert(i < len);
    uint8_t c = hay[i];
    *valid = c < 0x80;
    if (c < 0x80) return 1;
    size_t need; uint8_t lo = 0x80, hi = 0xBF;
    if (c >= 0xC2 && c <= 0xDF) need = 1;
    else if (c >= 0xE0 && c <= 0xEF) { need = 2; if (c == 0xE0) lo = 0xA0; if (c == 0xED) hi = 0x9F; }
    else if (c >= 0xF0 && c <= 0xF4) { need = 3; if (c == 0xF0) lo = 0x90; if (c == 0xF4) hi = 0x8F; }
    else return 1;
    size_t j = 1;
    for (; j <= need && i + j < len; j++) {
        if (hay[i + j] < lo || hay[i + j] > hi) break;
        lo = 0x80; hi = 0xBF;
    }
    *valid = j == need + 1;
    return j;
}

#endif // MMD_UTF8_H
