// See sign_text.h. No part of the game or the Vita in here: tests/sign_test.c.
#include "sign_text.h"
#include <string.h>

static int letter_bytes(const char *s) { const unsigned char c = (unsigned char)*s; int n = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1, k = 1; while (k < n && ((unsigned char)s[k] & 0xc0) == 0x80) k++; return k; }
static int letters(const char *s, const char *end) { int n = 0; while (s < end) { s += letter_bytes(s); n++; } return n; }
static bool fits_as_it_is(const char *s) {
    int lines = 1, n = 0;
    for (; *s; s += letter_bytes(s)) {
        if (*s == '\n') { lines++; n = 0; } else if (++n > SIGN_LETTERS) return false;
    }
    return lines <= SIGN_LINES;
}
typedef struct { char *to; size_t size, n; int line, on_line; bool full; } Out;
static void put(Out *o, const char *s, int bytes) { if (o->n + (size_t)bytes < o->size) { memcpy(o->to + o->n, s, (size_t)bytes); o->n += (size_t)bytes; } else o->full = true; }
static bool next_line(Out *o) { if (o->line + 1 >= SIGN_LINES) { o->full = true; return false; } put(o, "\n", 1); o->line++; o->on_line = 0; return true; }

bool sign_text(const char *s, char *to, size_t size) {
    char clean[512];
    size_t k = 0;
    if (!size) return false;
    for (; *s && k + 1 < sizeof clean; s++) if (*s != '\r') clean[k++] = *s == '\t' ? ' ' : *s;
    while (k && (clean[k - 1] == '\n' || clean[k - 1] == ' ')) k--;          // Enter at the end is often only meant as "done"
    clean[k] = 0;
    if (fits_as_it_is(clean) && k < size) { memcpy(to, clean, k + 1); return true; }
    Out o = { to, size, 0, 0, 0, false };
    for (const char *p = clean; *p && !o.full;) {
        if (*p == '\n') { next_line(&o); p++; continue; }
        if (*p == ' ') { p++; continue; }
        const char *end = p;
        while (*end && *end != ' ' && *end != '\n') end += letter_bytes(end);
        const int n = letters(p, end);
        if (o.on_line && o.on_line + 1 + n > SIGN_LETTERS) { if (!next_line(&o)) break; }
        else if (o.on_line) { put(&o, " ", 1); o.on_line++; }
        while (p < end) {                        // a word longer than a line is cut
            if (o.on_line == SIGN_LETTERS && !next_line(&o)) break;
            const int b = letter_bytes(p);
            put(&o, p, b);
            o.on_line++;
            p += b;
        }
    }
    while (o.n && (to[o.n - 1] == '\n' || to[o.n - 1] == ' ')) o.n--;
    to[o.n] = 0;
    return !o.full;
}
