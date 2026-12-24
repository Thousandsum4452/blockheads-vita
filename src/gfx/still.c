// The game keeps its geometry in its own memory and hands all of it over again with every draw. On a phone that was one memory for
// everything; on the Vita each time is a copy into memory the graphics chip reads. A big base is 4 MB of chests, benches and walls
// per picture, a large part of the time a picture may take, and nearly none of it changes from one picture to the next.
//
// The ground, what stands on it and its lamps belong to the 24 or so blocks of the world that are ready to be drawn (DrawBlock),
// each with some 40 arrays. An array gets a buffer in graphics memory and is drawn from that. How a change is noticed:
//   - the game writes these arrays in seven functions of its own; after each of them (src/game/faster.c) the arrays of that
//     block are compared again, by a sum over all their bytes, before they are drawn; those with moving water in them are known
//     to be different, and nothing is compared;
//   - with every draw eight numbers spread over the array are compared, and that the block still has it;
//   - every four seconds or so all of it is, in case something else wrote there.
// An array that changed gets a new buffer at once, unless it does so with nearly every picture: then it is sent as before, like
// everything else (people, animals, buttons, text).
#include "still.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void glBindBuffer(unsigned, unsigned); void glBufferData(unsigned, long, const void *, unsigned); void glDeleteBuffers(int, const unsigned *); void glGenBuffers(int, unsigned *);
void glDisableVertexAttribArray(unsigned); void glEnableVertexAttribArray(unsigned); void glVertexAttribPointer(unsigned, int, unsigned, unsigned char, int, const void *);
void glDrawArrays(unsigned, int, int); void glDrawElements(unsigned, int, unsigned, const void *); void glDrawRangeElements(unsigned, unsigned, unsigned, int, unsigned, const void *);

enum { ARRAY = 0x8892, ELEMENT = 0x8893, STATIC_DRAW = 0x88E4, U16 = 0x1403 };
#define NATTR 16
#define NPIECE 2048                              // a power of two
#define SMALL 1024                               // bytes; less is not worth a buffer
#define MOST (9u << 20)                          // all buffers together; the pictures leave about 20 MB of the video memory
#define PATIENCE 3                               // pictures without a change before a buffer is made, of a piece nobody tells us about
#define AGAIN 240                                // pictures between looking at a piece that nobody said has changed
#define OFTEN 3                                  // changes that follow one another within so many pictures: no buffer for now

typedef struct { int n, stride, step; unsigned type, buffer; unsigned char norm; bool on; const char *p; } Attr;       // step: bytes from one corner to the next
static Attr g_want[NATTR], g_have[NATTR];        // what the game asked for; what the graphics library was told last
static unsigned g_array, g_element;              // the game's bound buffers
static unsigned g_reads = 0xffff;                // the arrays the shader in use reads
void still_reads(unsigned a) { g_reads = a; }
unsigned still_reading(void);                    // for the bench
unsigned still_reading(void) { return g_reads; }
bool still_from_memory(void);
const char *still_last(void);
static char g_last[200];
const char *still_last(void) { return g_last; }
static bool g_from_memory;                       // the last draw: some of it was not in a buffer of ours
bool still_from_memory(void) { return g_from_memory; }
static unsigned g_ready;                         // arrays that are switched on and have been given, a bit each
typedef struct Piece {
    const char *p;                               // NULL: free
    uint32_t bytes, sum;                         // of the largest use so far
    unsigned buffer;                             // 0: not kept (yet)
    uint32_t used, looked, wait_until, differed; // pictures; differed: the last one with a change
    uint16_t calm;                               // pictures without a change
    bool changed, index, sure, summed;           // sure: it is different, no need to compare; summed: sum belongs to what the buffer holds
    const char *const *owner;                    // where the block of the world keeps this address
    uint16_t offset;                             // of that place in the block
    uint32_t sample[8];
    uint16_t *tops;                              // indices: the highest one of the first 6, 12, 18, ...
    char *copy;                                  // bench only: what the buffer holds
} Piece;
static Piece g_piece[NPIECE];
static uint32_t g_now = 1, g_total;              // pictures; bytes in buffers
static int g_count, g_verify = -1;
static uint64_t g_sent, g_saved;
void bench_watch(const void *p, unsigned n) __attribute__((weak));        // BH_STILL=2: who changes a piece that has a buffer?
void bench_unwatch(const void *p, unsigned n) __attribute__((weak));

typedef uint32_t V4 __attribute__((vector_size(16), aligned(4), may_alias));
static uint32_t sum_of(const char *p, uint32_t n) {                      // the high bits must reach the low ones: light is the top byte of a word
    const V4 m = { 0x9E3779B1u, 0x85EBCA6Bu, 0xC2B2AE35u, 0x27D4EB2Fu };
    V4 a = { 1, 2, 3, 4 }, b = { 5, 6, 7, 8 };
    uint32_t i = 0;
#define MIX(s, at) do { V4 x = *(const V4 *)(const void *)(p + (at)); s = (s ^ x ^ x >> 15) * m; } while (0)
    for (; i + 32 <= n; i += 32) { __builtin_prefetch(p + i + 256); MIX(a, i); MIX(b, i + 16); }
#undef MIX
    uint32_t s = n;
    for (int k = 0; k < 4; k++) { s = (s ^ a[k] ^ a[k] >> 13) * 0x9E3779B1u; s = (s ^ b[k] ^ b[k] >> 13) * 0x85EBCA6Bu; }
    for (; i < n; i++) s = (s ^ (unsigned char)p[i]) * 0x01000193u;
    return s ^ s >> 16;
}
uint32_t still_sum(const char *p, uint32_t n) { return sum_of(p, n); }
unsigned still_now(void) { return g_now; }
static Piece *slot_of(const char *p, bool make) {
    uint32_t h = ((uint32_t)(uintptr_t)p >> 2) * 2654435761u >> 21;      // 11 bits
    for (int k = 0; k < NPIECE; k++) {
        Piece *e = &g_piece[(h + (uint32_t)k) & (NPIECE - 1)];
        if (e->p == p) return e;
        if (!e->p) return make && g_count < NPIECE * 3 / 4 ? e : NULL;
    }
    return NULL;
}
static void drop_buffer(Piece *e) {
    if (!e->buffer) return;
    if (g_verify > 1) bench_unwatch(e->p, e->bytes);
    glDeleteBuffers(1, &e->buffer);
    for (int i = 0; i < NATTR; i++) if (g_have[i].buffer == e->buffer) g_have[i].n = 0;
    e->buffer = 0;
    g_total -= e->bytes;
    free(e->tops); e->tops = NULL;
    free(e->copy); e->copy = NULL;
}
static void sweep(void) {                        // pieces not drawn for ten seconds go; the table is made anew, as it has chains
    static Piece keep[NPIECE];
    int n = 0;
    for (int i = 0; i < NPIECE; i++) if (g_piece[i].p) { if (g_now - g_piece[i].used > 600) drop_buffer(&g_piece[i]); else keep[n++] = g_piece[i]; }
    memset(g_piece, 0, sizeof g_piece);
    g_count = 0;
    for (int i = 0; i < n; i++) { Piece *e = slot_of(keep[i].p, true); if (e) { *e = keep[i]; g_count++; } else drop_buffer(&keep[i]); }
}
static uint32_t sample(const Piece *e, int k) { return *(const uint32_t *)(const void *)(e->p + ((e->bytes - 4) / 7 * (uint32_t)k & ~3u)); }
static void make_buffer(Piece *e) {
    if (!e->buffer && g_total + e->bytes > MOST) { e->wait_until = g_now + 60; return; }
    for (int k = 0; k < 8; k++) e->sample[k] = sample(e, k);
    if (e->buffer) { g_total -= e->bytes; free(e->copy); e->copy = NULL; }                   // the same buffer with new contents
    else glGenBuffers(1, &e->buffer);
    if (!e->buffer) { e->wait_until = g_now + 60; return; }
    glBindBuffer(e->index ? ELEMENT : ARRAY, e->buffer);
    glBufferData(e->index ? ELEMENT : ARRAY, (long)e->bytes, e->p, STATIC_DRAW);
    g_total += e->bytes;
    g_sent += e->bytes;
    if (e->index) {
        const uint16_t *x = (const uint16_t *)(const void *)e->p;
        uint32_t n = e->bytes / 12;
        uint16_t top = 0;
        e->tops = malloc(n * 2 + 2);
        if (!e->tops) { drop_buffer(e); return; }
        for (uint32_t i = 0; i < n * 6; i++) { if (x[i] > top) top = x[i]; if (i % 6 == 5) e->tops[i / 6] = top; }
    }
    if (g_verify > 1) bench_watch(e->p, e->bytes);
    if (g_verify > 0) { e->copy = malloc(e->bytes); if (e->copy) memcpy(e->copy, e->p, e->bytes); }
}
// The piece at p, of which this draw needs so many bytes: with a buffer, or NULL when the game's memory has to do.
static Piece *look(const char *p, uint32_t bytes, bool index) {
    if (bytes < SMALL || (uintptr_t)p & 3) return NULL;
    Piece *e = slot_of(p, index && bytes >= 4096);                        // the list of corners all squares share is the one large list there is
    if (!e || (!e->p && !index)) return NULL;
    if (!e->p) { *e = (Piece){ .p = p, .bytes = bytes, .sum = sum_of(p, bytes), .summed = true, .used = g_now, .looked = g_now, .index = true }; g_count++; return NULL; }
    if (e->owner && *e->owner != p) { drop_buffer(e); e->owner = NULL; }  // the block has let go of it; this is something else by now
    if (!e->owner && !e->index) return NULL;
    bool first = e->used != g_now;
    e->used = g_now;
    if (bytes > e->bytes || e->index != index) {                          // more of it than before: start over with that
        drop_buffer(e);
        e->bytes = bytes; e->index = index; e->changed = e->sure = true;
    }
    if (bytes < e->bytes && first && (e->changed || e->sure)) {           // made anew with less in it: what comes after that may not even be memory any more
        if (e->buffer) g_total -= e->bytes - bytes;
        e->bytes = bytes; e->changed = e->sure = true;
    }
    if (e->buffer && !e->changed) for (int k = 0; k < 8 && !e->changed; k++) e->changed = sample(e, k) != e->sample[k];
    if (e->buffer && !e->changed && g_now - e->looked < AGAIN) return e;
    if (!e->buffer && (!first || (int32_t)(e->wait_until - g_now) > 0)) { if (e->sure) e->differed = g_now; return NULL; }
    bool same = !e->sure && !e->changed && !e->summed;                    // nobody said a thing, and there is no sum yet: make one now
    uint32_t s = e->sure ? 0 : sum_of(p, e->bytes);
    same = same || (!e->sure && e->summed && s == e->sum);
    e->summed = !e->sure; e->sum = s;
    e->changed = e->sure = false;
    e->looked = g_now - (((uint32_t)(uintptr_t)p >> 6) & 63);            // not all of them in the same picture
    if (same && e->buffer) return e;
    if (same) { if (++e->calm < PATIENCE && e->index) return NULL; }
    else {
        bool often = g_now - e->differed < OFTEN;
        if (often || e->index) drop_buffer(e);
        e->differed = g_now; e->calm = 0;
        if (often || e->index) { e->wait_until = g_now + (often ? OFTEN : 0); return NULL; }
    }
    make_buffer(e);
    return e->buffer ? e : NULL;
}
static void check(const Piece *e, uint32_t bytes) {                       // bench: is the buffer still what the game has?
    static int said;
    if (e->copy && memcmp(e->copy, e->p, bytes) && said++ < 60) { uint32_t i = 0; while (e->copy[i] == e->p[i]) i++; LOGE("still", "picture %u: old geometry drawn: block + %#x, %u bytes, from byte %u (%08x, now %08x), last looked at %u pictures ago", (unsigned)g_now, e->offset, (unsigned)bytes, (unsigned)i, *(const unsigned *)(const void *)(e->copy + (i & ~3u)), *(const unsigned *)(const void *)(e->p + (i & ~3u)), (unsigned)(g_now - e->looked)); }
}

static void tell(int i, const Attr *a) {         // the graphics library, if it does not know yet
    Attr *h = &g_have[i];
    if (h->p == a->p && h->buffer == a->buffer && h->n == a->n && h->stride == a->stride && h->type == a->type && h->norm == a->norm) return;
    glBindBuffer(ARRAY, a->buffer);
    glVertexAttribPointer((unsigned)i, a->n, a->type, a->norm, a->stride, a->p);
    bool on = h->on;
    *h = *a;
    h->on = on;
}
// Bench, BH_SENT=PICTURE: everything that is sent for that picture, one line each. BH_SENT=-KB: the first ten larger than that.
void bench_who_draws(const void *stack, char *to, int size) __attribute__((weak));
static uint32_t g_tell_at, g_tell_over;
static void *g_caller;                           // the stack at the draw
static void told_all(const char *what, const char *p, uint32_t bytes) {
    static int times;
    if (g_tell_over ? bytes < g_tell_over || times++ > 9 : !g_tell_at || g_now != g_tell_at || bytes < 2048) return;
    Piece *e = slot_of(p, false);
    char who[200] = "";
    if (bench_who_draws) bench_who_draws(g_caller, who, sizeof who);
    printf("SENT %6u %s %p owner %d off %#x calm %d differed %d wait %d %s\n", bytes, what, (const void *)p, e && e->p && e->owner, e && e->p ? e->offset : 0, e && e->p ? e->calm : 0, e && e->p ? (int)(g_now - e->differed) : 0, e && e->p ? (int32_t)(e->wait_until - g_now) : 0, who);

}
static inline void told(const char *what, const char *p, uint32_t bytes) { if (__builtin_expect(g_tell_at | g_tell_over, 0)) told_all(what, p, bytes); }
const char *still_who(void);
void still_corners(void);
void still_corners(void) {                       // bench: the first four corners of the last draw, as its shader reads them
    for (int i = 0; i < NATTR; i++) {
        const Attr *w = &g_want[i];
        if (!(g_ready & g_reads & 1u << i) || !w->p || w->buffer) continue;
        printf("CORNERS attribute %d (%d of type %#x, step %d):", i, w->n, w->type, w->step);
        for (int k = 0; k < 4; k++) { const char *q = w->p + k * w->step; printf(" |"); for (int j = 0; j < w->n; j++) printf(" %.4g", w->type == 0x1406 ? (double)((const float *)(const void *)q)[j] : w->type == 0x1401 ? (double)((const uint8_t *)q)[j] : w->type == 0x1402 ? (double)((const int16_t *)(const void *)q)[j] : (double)((const int8_t *)q)[j]); }
        printf("\n");
    }
}
const char *still_who(void) { static char who[400]; who[0] = 0; if (bench_who_draws) bench_who_draws(g_caller, who, sizeof who); return who; }
// All arrays the shader reads, for a draw of "points" corners.
static void arrays(uint32_t points) {
    unsigned todo = g_ready & g_reads;
    g_from_memory = false;
    while (todo) {
        const int i = __builtin_ctz(todo);
        const Attr *a = &g_want[i];
        if (a->buffer || !a->p) { g_from_memory = true; tell(i, a); todo &= todo - 1; continue; }     // one the game made
        // arrays that lie inside one another, as fields of the same record, are one piece
        const int step = a->step;
        const char *lo = a->p;
        for (unsigned m = todo & (todo - 1); m; m &= m - 1) { const Attr *b = &g_want[__builtin_ctz(m)]; if (!b->buffer && b->step == step && b->p < lo && b->p > a->p - step) lo = b->p; }
        const uint32_t bytes = points * (uint32_t)step;
        const Piece *e = bytes < SMALL ? NULL : look(lo, bytes, false);
        if (plat_is_bench()) snprintf(g_last, sizeof g_last, "%s, block + %#x, %u bytes, step %d, first corner %.3f %.3f %.3f", e ? "our buffer" : "memory", e ? e->offset : 0, bytes, step, (double)((const float *)(const void *)lo)[0], (double)((const float *)(const void *)lo)[1], (double)((const float *)(const void *)lo)[2]);
        if (e) { g_saved += bytes; if (g_verify > 0) check(e, bytes); } else { g_sent += bytes; g_from_memory = true; told("array", lo, bytes); }
        for (unsigned m = todo; m; m &= m - 1) {
            const int k = __builtin_ctz(m);
            const Attr *b = &g_want[k];
            if (b->buffer || b->step != step || (uintptr_t)(b->p - lo) >= (uintptr_t)step) continue;
            todo &= ~(1u << k);
            if (!e) { tell(k, b); continue; }
            Attr c = *b;
            c.buffer = e->buffer; c.p = (const char *)(uintptr_t)(b->p - lo); c.stride = step;
            tell(k, &c);
        }
    }
}

void still_pointer(unsigned i, int n, unsigned type, unsigned char norm, int stride, const void *p, unsigned buffer) {
    if (i >= NATTR) return;
    Attr *a = &g_want[i];
    a->n = n; a->stride = stride; a->type = type; a->buffer = buffer; a->norm = norm; a->p = p;
    a->step = stride ? stride : n * (type == 0x1406 ? 4 : type == U16 || type == 0x1402 ? 2 : 1);
    if (a->on && n) g_ready |= 1u << i; else g_ready &= ~(1u << i);
}
void still_array(unsigned i, bool on) {
    if (i >= NATTR) return;
    g_want[i].on = on;
    if (on && g_want[i].n) g_ready |= 1u << i; else g_ready &= ~(1u << i);
    if (on) glEnableVertexAttribArray(i); else glDisableVertexAttribArray(i);
}
void still_buffer_gone(unsigned b) { for (int i = 0; b && i < NATTR; i++) { if (g_want[i].buffer == b) g_want[i].buffer = 0, g_want[i].p = NULL; if (g_have[i].buffer == b) g_have[i].n = 0; } }
void still_bound(unsigned array, unsigned element) { g_array = array; g_element = element; }
void still_forget(void) { memset(g_have, 0, sizeof g_have); }
static void told_draw(int count) {               // bench: BH_SENT=PICTURE also lists its draws
    if (!g_tell_at || g_now != g_tell_at || !bench_who_draws) return;
    char who[200] = "";
    bench_who_draws(g_caller, who, sizeof who);
    printf("DRAW %d %s\n", count, who);
}
static bool g_time;                              // this picture is timed: one in 16, as asking for the time costs some itself
static uint32_t g_timed_us, g_timed_draws, g_timed;
static uint64_t now_us(void) { return g_time ? plat_us() : 0; }
static void drawn(uint64_t since) { if (g_time) { g_timed_us += (uint32_t)(plat_us() - since); g_timed_draws++; } }
static unsigned long g_draws;
unsigned long still_all_draws(void) { return g_draws; }
float still_draws(unsigned *draws) {
    float ms = g_timed ? (float)g_timed_us / 1000.0f / (float)g_timed : 0;
    *draws = g_timed ? g_timed_draws / g_timed : 0;
    g_timed_us = g_timed_draws = g_timed = 0;
    return ms;
}
void still_draw_arrays(unsigned mode, int first, int count) {
    g_caller = __builtin_dwarf_cfa();
    if (count <= 0) return;
    g_draws++;
    told_draw(count);
    uint64_t t = now_us();
    arrays((uint32_t)(first + count));
    glBindBuffer(ARRAY, g_array);
    glDrawArrays(mode, first, count);
    drawn(t);
}
static uint32_t highest(const uint16_t *x, int n) { uint32_t top = 0; for (int i = 0; i < n; i++) if (x[i] > top) top = x[i]; return top; }
void still_draw_elements(unsigned mode, int count, unsigned type, const void *idx) {
    g_caller = __builtin_dwarf_cfa();
    if (count <= 0) return;
    g_draws++;
    told_draw(count);
    uint64_t t = now_us();
    if (g_element || type != U16) {              // the game's own index buffer: as it is
        for (unsigned m = g_ready & g_reads; m; m &= m - 1) tell(__builtin_ctz(m), &g_want[__builtin_ctz(m)]);
        glBindBuffer(ARRAY, g_array);
        glDrawElements(mode, count, type, idx);
        drawn(t);
        return;
    }
    const uint16_t *x = idx;
    Piece *e = look(idx, (uint32_t)count * 2, true);
    uint32_t top;
    if (e) {
        top = count >= 6 ? e->tops[count / 6 - 1] : 0;
        for (int i = count - count % 6; i < count; i++) if (x[i] > top) top = x[i];
        g_saved += (uint32_t)count * 2;
        if (g_verify > 0) check(e, (uint32_t)count * 2);
    } else { top = highest(x, count); g_sent += (uint32_t)count * 2; told("index", idx, (uint32_t)count * 2); }
    arrays(top + 1);                             // may make buffers, so the index buffer is bound after it
    glBindBuffer(ELEMENT, e ? e->buffer : 0);
    glBindBuffer(ARRAY, g_array);
    glDrawRangeElements(mode, 0, top, count, type, e ? NULL : idx);
    if (e) glBindBuffer(ELEMENT, 0);
    drawn(t);
}
void still_picture(void) {
    if (g_verify < 0) g_verify = plat_is_bench() && getenv("BH_STILL") ? atoi(getenv("BH_STILL")) : 0;
    if (!g_tell_at && !g_tell_over && plat_is_bench() && getenv("BH_SENT")) { int v = atoi(getenv("BH_SENT")); if (v > 0) g_tell_at = (uint32_t)v; else g_tell_over = (uint32_t)-v << 10; }
    g_now++;
    if (g_time) g_timed++;
    g_time = g_now % 16 == 0;
    if (g_now % 256 == 0) sweep();
}
static void changed(const char *block, unsigned offset, bool sure) {
    const char *const *at = (const char *const *)(const void *)(block + offset);
    if (!*at || (uintptr_t)*at & 3) return;
    Piece *e = slot_of(*at, true);
    if (!e) return;
    if (!e->p) { *e = (Piece){ .p = *at, .used = g_now }; g_count++; }
    e->owner = at; e->offset = (uint16_t)offset;
    e->changed = true;
    e->sure = e->sure || sure;
}
void still_changed_array(const char *block, unsigned offset) { changed(block, offset, true); }
// Offsets of the arrays in a DrawBlock: the ground in all its layers, then what stands on it.
void still_changed(const char *block, bool ground) {
    static const uint16_t rest[] = { 0x190, 0x1b0, 0x1c4, 0x1d0, 0x1dc };     // not 0x1a4: flames and doors change that one while they are drawn
    int n = ground ? (0xbc - 8) / 4 : (int)(sizeof rest / sizeof rest[0]);
    for (int i = 0; i < n; i++) changed(block, ground ? 8 + (unsigned)i * 4 : rest[i], false);
}
void still_check_block(const char *block, const char *when) {              // bench: has an array changed that nobody told us about?
    static int said;
    if (g_verify < 1) return;
    for (int o = 8; o < 0x1e0; o += 4) {
        Piece *e = slot_of(*(const char *const *)(const void *)(block + o), false);
        if (e && e->p && e->copy && !e->changed && memcmp(e->copy, e->p, e->bytes) && said++ < 40) LOGE("still", "picture %u: block + %#x differs %s", (unsigned)g_now, o, when);
    }
}
void still_nothing(void) { for (int i = 0; i < NPIECE; i++) if (g_piece[i].p) drop_buffer(&g_piece[i]); memset(g_piece, 0, sizeof g_piece); g_count = 0; }
StillUse still_use(void) {
    StillUse u = { 0, g_total >> 10, (unsigned)(g_sent >> 10), (unsigned)(g_saved >> 10) };
    for (int i = 0; i < NPIECE; i++) if (g_piece[i].buffer) u.pieces++;
    g_sent = g_saved = 0;
    return u;
}
