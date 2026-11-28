/* UTF-8 for the names and chat the server sends: text is drawn one code point at a time, and cuts keep whole code points. */
#ifndef SMZ3_UTF8_H
#define SMZ3_UTF8_H

#include <stddef.h>
#include <string.h>

/* The code point at *s, moving *s past it. A malformed or cut sequence gives one 0xFFFD and moves past the bytes it had. */
static inline unsigned smz_utf8_next(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned c = p[0];
    int need = c < 0x80 ? 0 : c < 0xC2 ? -1 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : c < 0xF5 ? 3 : -1;
    if (need < 0) { *s += 1; return 0xFFFD; }
    unsigned cp = need ? c & (0x7Fu >> (need + 1)) : c;
    for (int i = 1; i <= need; i++) {
        if ((p[i] & 0xC0) != 0x80) { *s += i; return 0xFFFD; }
        cp = cp << 6 | (p[i] & 0x3F);
    }
    *s += need + 1;
    return cp;
}

/* n moved back to the start of the code point it falls inside, so s[0..n) holds whole ones (s[n] must be readable). */
static inline size_t smz_utf8_back(const char *s, size_t n)
{
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    return n;
}

/* Drops the last code point of s when a copy cut at its buffer's size kept only part of it. */
static inline void smz_utf8_trim(char *s)
{
    size_t n = strlen(s), i = n;
    while (i > 0 && n - i < 3 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) i--;
    if (!i) return;
    unsigned char c = (unsigned char)s[i - 1];
    size_t len = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (n - (i - 1) < len) s[i - 1] = 0;
}

/* The bytes of the first max code points of s. */
static inline size_t smz_utf8_prefix(const char *s, size_t max)
{
    const char *p = s;
    while (*p && max--) smz_utf8_next(&p);
    return (size_t)(p - s);
}

#endif
