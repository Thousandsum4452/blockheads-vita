// Property lists, written and read.
//
// The game writes what stands in the world as property lists: dictionaries of dictionaries, thousands of small objects in a big base. Apple's
// function looks every one of them up in a set of all the others before it writes it, which was a quarter of a save. This writes the same
// kind of file ("bplist00", the binary form) in one walk: objects are only written once if they are the same one in memory, or the same
// small number. Anything out of the ordinary is left to the original.
#include "plist.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef const void *Ref;
typedef struct { long at, n; } Range;
static struct {
    unsigned long (*kind)(Ref), (*dictionary)(void), (*array)(void), (*string)(void), (*number)(void), (*yes_no)(void), (*bytes)(void), (*date)(void);
    long (*dictionary_n)(Ref); void (*dictionary_all)(Ref, Ref *, Ref *);
    long (*array_n)(Ref); void (*array_all)(Ref, Range, Ref *);
    long (*string_n)(Ref); const char *(*string_plain)(Ref, uint32_t); long (*string_bytes)(Ref, Range, uint32_t, uint8_t, uint8_t, uint8_t *, long, long *);
    uint8_t (*number_real)(Ref); long (*number_size)(Ref); uint8_t (*number_value)(Ref, long, void *);
    uint8_t (*is_yes)(Ref);
    long (*bytes_n)(Ref); const void *(*bytes_at)(Ref);
    double (*time)(Ref) __attribute__((pcs("aapcs")));          // the answer comes the Android way
    void *(*data)(Ref, const void *, long);
} f;
static unsigned long g_dictionary, g_array, g_string, g_number, g_yes_no, g_bytes, g_date;
static bool g_ready;
enum { DICTIONARY, ARRAY, STRING, NUMBER, YES, NO, BYTES, DATE };
typedef struct { Ref o; uint32_t first, n; int kind; } Object;            // a list: its members are g_member[first ..]; a dictionary: the keys, then the values
static Object *g_object; static uint32_t g_objects, g_objects_room;
static uint32_t *g_member, g_members, g_members_room;
static struct { Ref o; uint32_t id; } *g_seen; static uint32_t g_seen_room;                     // a power of two
static uint8_t *g_out; static size_t g_n, g_room;
static uint32_t g_small[256];                    // the numbers 0 to 255: id + 1
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static bool more(void **p, uint32_t *room, uint32_t need, size_t each) {
    if (need <= *room) return true;
    uint32_t n = *room ? *room : 1024;
    while (n < need) n *= 2;
    void *q = realloc(*p, n * each);
    if (!q) return false;
    *p = q; *room = n;
    return true;
}
static bool seen_grow(void) {
    uint32_t room = g_seen_room ? g_seen_room * 2 : 4096;
    void *q = calloc(room, sizeof *g_seen);
    if (!q) return false;
    free(g_seen); g_seen = q; g_seen_room = room;
    for (uint32_t i = 0; i < g_objects; i++) { uint32_t h = (uint32_t)((uintptr_t)g_object[i].o >> 3) * 2654435761u >> 8; while (g_seen[h & (room - 1)].o) h++; g_seen[h & (room - 1)].o = g_object[i].o; g_seen[h & (room - 1)].id = i; }
    return true;
}
// The number of an object, -1: this one is not for us. Lists only get their number here; add_members() goes through them.
static int32_t add(Ref o) {
    if (!o) return -1;
    if (g_objects * 2 >= g_seen_room && !seen_grow()) return -1;
    uint32_t h = (uint32_t)((uintptr_t)o >> 3) * 2654435761u >> 8;
    for (; g_seen[h & (g_seen_room - 1)].o; h++) if (g_seen[h & (g_seen_room - 1)].o == o) return (int32_t)g_seen[h & (g_seen_room - 1)].id;
    const unsigned long k = f.kind(o);
    int kind = k == g_number ? NUMBER : k == g_string ? STRING : k == g_dictionary ? DICTIONARY : k == g_array ? ARRAY : k == g_yes_no ? (f.is_yes(o) ? YES : NO) : k == g_bytes ? BYTES : k == g_date ? DATE : -1;
    if (kind < 0) return -1;
    int64_t v = -1;
    if (kind == NUMBER && !f.number_real(o)) { if (!f.number_value(o, 4, &v)) return -1; if (v >= 0 && v < 256 && g_small[v]) return (int32_t)g_small[v] - 1; } // 4: 64 bits
    if (!more((void **)&g_object, &g_objects_room, g_objects + 1, sizeof *g_object)) return -1;
    if (v >= 0 && v < 256 && kind == NUMBER) g_small[v] = g_objects + 1;
    g_seen[h & (g_seen_room - 1)].o = o; g_seen[h & (g_seen_room - 1)].id = g_objects;
    g_object[g_objects] = (Object){ o, 0, 0, kind };
    return (int32_t)g_objects++;
}
static bool add_members(uint32_t i) {
    const Object *o = &g_object[i];
    if (o->kind != DICTIONARY && o->kind != ARRAY) return true;
    const uint32_t n = (uint32_t)(o->kind == ARRAY ? f.array_n(o->o) : f.dictionary_n(o->o)), all = o->kind == ARRAY ? n : n * 2, first = g_members;
    static Ref *list; static uint32_t room;
    if (!more((void **)&list, &room, all + 1, sizeof *list) || !more((void **)&g_member, &g_members_room, g_members + all, sizeof *g_member)) return false;
    if (n) { if (o->kind == ARRAY) f.array_all(o->o, (Range){ 0, (long)n }, list); else f.dictionary_all(o->o, list, list + n); }
    const bool keys = o->kind == DICTIONARY;
    g_object[i].first = first; g_object[i].n = n; g_members += all;
    for (uint32_t k = 0; k < all; k++) {
        int32_t id = add(list[k]);
        if (id < 0 || (keys && k < n && g_object[id].kind != STRING)) return false;
        g_member[first + k] = (uint32_t)id;
    }
    return true;
}
static uint8_t *room_for(size_t n) {
    if (g_n + n > g_room) { size_t want = (g_n + n) * 2 + 4096; uint8_t *q = realloc(g_out, want); if (!q) return NULL; g_out = q; g_room = want; }
    uint8_t *p = g_out + g_n; g_n += n;
    return p;
}
static void big_endian(uint8_t *p, uint64_t v, int n) { while (n--) { p[n] = (uint8_t)v; v >>= 8; } }
static bool whole(int64_t v) {
    int s = v < 0 ? 3 : v < 0x100 ? 0 : v < 0x10000 ? 1 : v < 0x100000000ll ? 2 : 3;
    uint8_t *p = room_for(1 + (1u << s));
    if (!p) return false;
    p[0] = (uint8_t)(0x10 | s); big_endian(p + 1, (uint64_t)v, 1 << s);
    return true;
}
static bool head(int what, size_t n) { uint8_t *p = room_for(1); if (!p) return false; *p = (uint8_t)(what | (n < 15 ? n : 15)); return n < 15 || whole((int64_t)n); }
static bool one(const Object *o, int ref) {
    uint8_t *p;
    switch (o->kind) {
    case YES: case NO: if (!(p = room_for(1))) return false; *p = o->kind == YES ? 9 : 8; return true;
    case BYTES: { size_t n = (size_t)f.bytes_n(o->o); if (!head(0x40, n) || !(p = room_for(n))) return false; memcpy(p, f.bytes_at(o->o), n); return true; }
    case DATE: { union { double v; uint64_t u; } x = { .v = f.time(o->o) }; if (!(p = room_for(9))) return false; *p = 0x33; big_endian(p + 1, x.u, 8); return true; }
    case NUMBER: {
        if (!f.number_real(o->o)) { int64_t v; return f.number_value(o->o, 4, &v) && whole(v); }
        if (f.number_size(o->o) <= 4) { union { float v; uint32_t u; } x; if (!f.number_value(o->o, 5, &x.v) || !(p = room_for(5))) return false; *p = 0x22; big_endian(p + 1, x.u, 4); return true; }     // 5: float
        union { double v; uint64_t u; } x;
        if (!f.number_value(o->o, 6, &x.v) || !(p = room_for(9))) return false;                 // 6: double
        *p = 0x23; big_endian(p + 1, x.u, 8);
        return true;
    }
    case STRING: {
        const size_t n = (size_t)f.string_n(o->o);
        const char *plain = f.string_plain(o->o, 0x600);                                        // ASCII
        if (plain) { if (!head(0x50, n) || !(p = room_for(n))) return false; memcpy(p, plain, n); return true; }
        const size_t start = g_n;
        if (!head(0x50, n) || !(p = room_for(n))) return false;
        long used = 0;
        if (f.string_bytes(o->o, (Range){ 0, (long)n }, 0x600, 0, 0, p, (long)n, &used) == (long)n && used == (long)n) return true;
        g_n = start;
        if (!head(0x60, n) || !(p = room_for(n * 2))) return false;
        return f.string_bytes(o->o, (Range){ 0, (long)n }, 0x10000100, 0, 0, p, (long)n * 2, &used) == (long)n && used == (long)n * 2;                                                             // UTF-16, big end first
    }
    default: {
        const uint32_t all = o->kind == ARRAY ? o->n : o->n * 2;
        if (!head(o->kind == ARRAY ? 0xa0 : 0xd0, o->n) || !(p = room_for((size_t)all * (size_t)ref))) return false;
        for (uint32_t k = 0; k < all; k++, p += ref) big_endian(p, g_member[o->first + k], ref);
        return true;
    }
    }
}
static bool everything(Ref top) {
    g_objects = g_members = 0; g_n = 0;
    memset(g_small, 0, sizeof g_small);
    if (g_seen) memset(g_seen, 0, g_seen_room * sizeof *g_seen);
    if (add(top) != 0) return false;
    for (uint32_t i = 0; i < g_objects; i++) if (!add_members(i) || g_objects > 2000000) return false;                                                          // the list grows while it is gone through
    const int ref = g_objects < 0x100 ? 1 : g_objects < 0x10000 ? 2 : 4;
    static uint32_t *at, room;
    if (!more((void **)&at, &room, g_objects, sizeof *at) || !room_for(8)) return false;
    memcpy(g_out, "bplist00", 8);
    for (uint32_t i = 0; i < g_objects; i++) { at[i] = (uint32_t)g_n; if (!one(&g_object[i], ref)) return false; }
    const size_t table = g_n;
    const int wide = table < 0x100 ? 1 : table < 0x10000 ? 2 : 4;
    uint8_t *p = room_for((size_t)g_objects * (size_t)wide + 32);
    if (!p) return false;
    for (uint32_t i = 0; i < g_objects; i++, p += wide) big_endian(p, at[i], wide);
    memset(p, 0, 32);
    p[6] = (uint8_t)wide; p[7] = (uint8_t)ref;
    big_endian(p + 8, g_objects, 8); big_endian(p + 24, table, 8);
    return true;
}
void *plist_data(const void *allocator, const void *list) {
    if (!g_ready || !list) return NULL;
    pthread_mutex_lock(&g_m);
    void *made = everything(list) ? f.data(allocator, g_out, (long)g_n) : NULL;
    if (g_room > 4 << 20) { free(g_out); g_out = NULL; g_room = 0; }
    pthread_mutex_unlock(&g_m);
    return made;
}
static void reading_setup(void);
void plist_setup(void) {
    static const struct { void *to; const char *name; } all[] = {
        { &f.kind, "CFGetTypeID" }, { &f.dictionary, "CFDictionaryGetTypeID" }, { &f.array, "CFArrayGetTypeID" }, { &f.string, "CFStringGetTypeID" }, { &f.number, "CFNumberGetTypeID" }, { &f.yes_no, "CFBooleanGetTypeID" },
        { &f.bytes, "CFDataGetTypeID" }, { &f.date, "CFDateGetTypeID" }, { &f.dictionary_n, "CFDictionaryGetCount" }, { &f.dictionary_all, "CFDictionaryGetKeysAndValues" }, { &f.array_n, "CFArrayGetCount" }, { &f.array_all, "CFArrayGetValues" },
        { &f.string_n, "CFStringGetLength" }, { &f.string_plain, "CFStringGetCStringPtr" }, { &f.string_bytes, "CFStringGetBytes" }, { &f.number_real, "CFNumberIsFloatType" }, { &f.number_size, "CFNumberGetByteSize" }, { &f.number_value, "CFNumberGetValue" },
        { &f.is_yes, "CFBooleanGetValue" }, { &f.bytes_n, "CFDataGetLength" }, { &f.bytes_at, "CFDataGetBytePtr" }, { &f.data, "CFDataCreate" }, { &f.time, "CFDateGetAbsoluteTime" } };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
        void *p = so_symbol_any(all[i].name);
        if (!p) { LOGW("save", "%s is not there; lists are written as before", all[i].name); return; }
        memcpy(all[i].to, &p, sizeof p);
    }
    g_dictionary = f.dictionary(); g_array = f.array(); g_string = f.string(); g_number = f.number(); g_yes_no = f.yes_no(); g_bytes = f.bytes(); g_date = f.date();
    g_ready = true;
    reading_setup();
}

// ---- reading --------------------------------------------------------------------------------------------------------
// Everything the phone game ever saved is XML text; opening a big base reads a megabyte or two of it. Apple's parser goes over it letter by
// letter through many functions. This one makes the same objects. What it does not know (or a mistake in the text) goes to the original.
static struct {
    void *(*dictionary)(Ref, long, Ref, Ref), *(*array)(Ref, long, Ref); void (*set)(void *, Ref, Ref), (*append)(void *, Ref);
    void *(*string)(Ref, const uint8_t *, long, uint32_t, uint8_t), *(*number)(Ref, long, const void *), *(*data)(Ref, const void *, long); void *(*date)(Ref, double) __attribute__((pcs("aapcs")));
    void (*release)(Ref); Ref (*retain)(Ref);
    Ref key_calls, value_calls, array_calls, yes, no;
} m;
static bool g_reads;
typedef struct { const char *p, *end; Ref alloc; int deep; } Text;
#define NKEYS 512
static struct { uint32_t hash; uint32_t n; void *made; } g_keys[NKEYS];   // the keys of this text: there are few different ones
static char g_key_text[NKEYS][32];
static bool is(Text *t, const char *what, size_t n) { return (size_t)(t->end - t->p) >= n && !memcmp(t->p, what, n); }
#define IS(what) is(t, what, sizeof what - 1)
#define SKIP(what) (IS(what) && (t->p += sizeof what - 1))
static void blank(Text *t) { while (t->p < t->end && (*t->p == ' ' || *t->p == '\n' || *t->p == '\t' || *t->p == '\r')) t->p++; }
static const char *until(Text *t, size_t *n) { const char *s = t->p, *q = memchr(s, '<', (size_t)(t->end - s)); if (!q) return NULL; *n = (size_t)(q - s); t->p = q; return s; }
static void *text(Text *t, bool key) {           // up to the next '<'
    size_t n;
    const char *s = until(t, &n);
    if (!s) return NULL;
    const char *amp = n ? memchr(s, '&', n) : NULL;
    if (amp) {
        char *b = malloc(n), *o = b;
        if (!b) return NULL;
        for (const char *q = s, *e = s + n; q < e;) {
            if (*q != '&') { *o++ = *q++; continue; }
            static const struct { const char *name; size_t n; char is; } all[] = { { "&lt;", 4, '<' }, { "&gt;", 4, '>' }, { "&amp;", 5, '&' }, { "&quot;", 6, '"' }, { "&apos;", 6, '\'' } };
            size_t k = 0;
            while (k < 5 && ((size_t)(e - q) < all[k].n || memcmp(q, all[k].name, all[k].n))) k++;
            if (k == 5) { free(b); return NULL; }
            *o++ = all[k].is; q += all[k].n;
        }
        void *made = m.string(t->alloc, (const uint8_t *)b, o - b, 0x08000100, 0);              // UTF-8
        free(b);
        return made;
    }
    if (!key || n > 32) return m.string(t->alloc, (const uint8_t *)s, (long)n, 0x08000100, 0);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
    for (uint32_t i = h, k = 0; k < 8; i++, k++) {
        const uint32_t at = i & (NKEYS - 1);
        if (g_keys[at].made) { if (g_keys[at].hash == h && g_keys[at].n == n && !memcmp(g_key_text[at], s, n)) return (void *)m.retain(g_keys[at].made); continue; }
        void *made = m.string(t->alloc, (const uint8_t *)s, (long)n, 0x08000100, 0);
        if (!made) return NULL;
        g_keys[at].hash = h; g_keys[at].n = (uint32_t)n; g_keys[at].made = (void *)m.retain(made); memcpy(g_key_text[at], s, n);
        return made;
    }
    return m.string(t->alloc, (const uint8_t *)s, (long)n, 0x08000100, 0);
}
static void *base64(Text *t) {
    size_t n;
    const char *s = until(t, &n);
    uint8_t *b = s ? malloc(n / 4 * 3 + 4) : NULL, *o = b;
    if (!b) return NULL;
    uint32_t v = 0; int have = 0, pads = 0;
    bool ok = true;
    static signed char code[256];
    if (!code['B']) { memset(code, -1, sizeof code); for (int i = 0; i < 64; i++) code[(uint8_t)"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[i]] = (signed char)i; code[' '] = code['\n'] = code['\t'] = code['\r'] = -2; code['='] = -3; }
    for (size_t i = 0; i < n && ok; i++) {
        const int c = code[(uint8_t)s[i]];
        if (c >= 0) { ok = !pads; v = v << 6 | (uint32_t)c; if (++have == 4) { *o++ = (uint8_t)(v >> 16); *o++ = (uint8_t)(v >> 8); *o++ = (uint8_t)v; have = 0; v = 0; } }
        else if (c == -3) pads++;
        else if (c == -1) ok = false;
    }
    if (have) { ok = ok && have + pads == 4 && have > 1; if (have == 2) *o++ = (uint8_t)(v >> 4); if (have == 3) { *o++ = (uint8_t)(v >> 10); *o++ = (uint8_t)(v >> 2); } }
    else ok = ok && !pads;
    void *made = ok ? m.data(t->alloc, b, o - b) : NULL;
    free(b);
    return made;
}
static void *value(Text *t) {
    void *made = NULL;
    blank(t);
    if (t->deep > 60) return NULL;
    if (SKIP("<dict/>")) return m.dictionary(t->alloc, 0, m.key_calls, m.value_calls);
    if (SKIP("<array/>")) return m.array(t->alloc, 0, m.array_calls);
    if (SKIP("<string/>")) return m.string(t->alloc, (const uint8_t *)"", 0, 0x08000100, 0);
    if (SKIP("<true/>")) return (void *)m.retain(m.yes);
    if (SKIP("<false/>")) return (void *)m.retain(m.no);
    if (SKIP("<string>")) { made = text(t, false); if (made && SKIP("</string>")) return made; }
    else if (SKIP("<integer>")) {
        size_t n; char b[24]; const char *s = until(t, &n);
        if (!s || !n || n > 19 || !SKIP("</integer>")) return NULL;
        for (size_t i = 0; i < n; i++) if ((s[i] < '0' || s[i] > '9') && !(i == 0 && s[i] == '-' && n > 1)) return NULL;
        memcpy(b, s, n); b[n] = 0;
        long long v = strtoll(b, NULL, 10);
        return m.number(t->alloc, 4, &v);
    } else if (SKIP("<real>")) {
        size_t n; char b[48]; const char *s = until(t, &n);
        if (!s || !n || n > 40 || !SKIP("</real>")) return NULL;
        for (size_t i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) return NULL;                       // "nan" and "infinity" too
        memcpy(b, s, n); b[n] = 0;
        char *stop; double v = strtod(b, &stop);
        return *stop ? NULL : m.number(t->alloc, 6, &v);
    } else if (SKIP("<data>")) { made = base64(t); if (made && SKIP("</data>")) return made; }
    else if (SKIP("<date>")) {
        size_t n; const char *s = until(t, &n);
        int y, mo, d, h, mi, se; char b[24];
        if (!s || n != 20 || !SKIP("</date>")) return NULL;
        memcpy(b, s, n); b[n] = 0;
        if (sscanf(b, "%4d-%2d-%2dT%2d:%2d:%2dZ", &y, &mo, &d, &h, &mi, &se) != 6 || mo < 1 || mo > 12) return NULL;
        const int a = (14 - mo) / 12, yy = y + 4800 - a, mm = mo + 12 * a - 3;                  // the day's number, counted from 1 January 2001
        const long day = d + (153 * mm + 2) / 5 + 365L * yy + yy / 4 - yy / 100 + yy / 400 - 32045 - 2451911;
        return m.date(t->alloc, (double)day * 86400.0 + h * 3600 + mi * 60 + se);
    } else if (SKIP("<array>")) {
        made = m.array(t->alloc, 0, m.array_calls);
        t->deep++;
        while (made) {
            blank(t);
            if (SKIP("</array>")) { t->deep--; return made; }
            void *v = value(t);
            if (!v) break;
            m.append(made, v); m.release(v);
        }
    } else if (SKIP("<dict>")) {
        made = m.dictionary(t->alloc, 0, m.key_calls, m.value_calls);
        t->deep++;
        while (made) {
            blank(t);
            if (SKIP("</dict>")) { t->deep--; return made; }
            void *k = SKIP("<key>") ? text(t, true) : NULL, *v = k && SKIP("</key>") ? value(t) : NULL;
            if (v) { m.set(made, k, v); m.release(v); }
            if (k) m.release(k);
            if (!v) break;
        }
    }
    if (made) m.release(made);
    return NULL;
}
void *plist_read(const void *allocator, const void *data, unsigned long options) {
    if (!g_ready || !g_reads || options || !data) return NULL;
    const long n = f.bytes_n(data);
    Text at = { f.bytes_at(data), NULL, allocator, 0 }, *t = &at;
    if (n < 60 || !at.p) return NULL;
    at.end = at.p + n;
    if (!SKIP("<?xml version=\"1.0\" encoding=\"UTF-8\"?>")) return NULL;
    blank(t);
    if (IS("<!DOCTYPE ")) { const char *q = memchr(t->p, '>', (size_t)(t->end - t->p)); if (!q || memchr(t->p, '[', (size_t)(q - t->p))) return NULL; t->p = q + 1; blank(t); }
    if (!SKIP("<plist version=\"1.0\">")) return NULL;
    pthread_mutex_lock(&g_m);
    void *made = value(t);
    blank(t);
    if (made && !SKIP("</plist>")) { m.release(made); made = NULL; }
    for (int i = 0; i < NKEYS; i++) if (g_keys[i].made) { m.release(g_keys[i].made); g_keys[i].made = NULL; }
    pthread_mutex_unlock(&g_m);
    return made;
}
static void reading_setup(void) {
    static const struct { void *to; const char *name; bool points; } all[] = {
        { &m.dictionary, "CFDictionaryCreateMutable", 0 }, { &m.array, "CFArrayCreateMutable", 0 }, { &m.set, "CFDictionarySetValue", 0 }, { &m.append, "CFArrayAppendValue", 0 }, { &m.string, "CFStringCreateWithBytes", 0 },
        { &m.number, "CFNumberCreate", 0 }, { &m.data, "CFDataCreate", 0 }, { &m.date, "CFDateCreate", 0 }, { &m.release, "CFRelease", 0 }, { &m.retain, "CFRetain", 0 }, { &m.key_calls, "kCFTypeDictionaryKeyCallBacks", 0 },
        { &m.value_calls, "kCFTypeDictionaryValueCallBacks", 0 }, { &m.array_calls, "kCFTypeArrayCallBacks", 0 }, { &m.yes, "kCFBooleanTrue", 1 }, { &m.no, "kCFBooleanFalse", 1 } };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
        void *p = so_symbol_any(all[i].name);
        if (p && all[i].points) p = *(void **)p;
        if (!p) { LOGW("save", "%s is not there; lists are read as before", all[i].name); return; }
        memcpy(all[i].to, &p, sizeof p);
    }
    g_reads = true;
}
