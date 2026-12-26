// The game keeps its geometry in its own memory and hands all of it over again with every draw. On a phone that was one memory for
// everything; on the Vita each time is a copy into memory the graphics chip reads. A big base is 4 MB of chests, benches and walls
// per picture, a large part of the time a picture may take, and nearly none of it changes from one picture to the next.
//
// The ground, what stands on it and its lamps belong to the 24 or so blocks of the world that are ready to be drawn (DrawBlock),
// each with some 40 arrays. An array gets a buffer in graphics memory and is drawn from that. How a change is noticed:
//   - the game writes these arrays in seven functions of its own; after each of them (src/game/ground.c) what it writes is
//     compared again, by a sum over all its bytes, before it is drawn; large ones are simply sent again, which is quicker, and those
//     with moving water in them are known to be different;
//   - with every draw eight numbers spread over the array are compared, and that the block still has it;
//   - every four seconds or so all of it is, a part with every picture, in case something else wrote there.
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
#define GQ_NAMES
#include "queue.h"                               // from here on these names write the calls down
static bool g_must_wait;                         // something of this draw could not be copied: wait until it is done

enum { ARRAY = 0x8892, ELEMENT = 0x8893, STATIC_DRAW = 0x88E4, U16 = 0x1403 };
#define NATTR 16
#define NPIECE 2048                              // a power of two
#define SMALL 1024                               // bytes; less is not worth a buffer
#define MOST (9u << 20)                          // all buffers together; the pictures leave about 20 MB of the video memory
#define PATIENCE 3                               // pictures without a change before a buffer is made, of a piece nobody tells us about
#define AGAIN 240                                // pictures between looking at a piece that nobody said has changed
#define PART (64u << 10)                         // of a large piece so much is looked at in one picture: a megabyte takes 11 ms
#define LARGE (2 * PART)                         // copying it is quicker than finding out whether it is different
#define OFTEN 3                                  // changes that follow one another within so many pictures: no buffer for now

typedef struct { int n, stride, step; unsigned type, buffer; unsigned char norm; bool on; const char *p; } Attr;       // step: bytes from one corner to the next
static Attr g_want[NATTR], g_have[NATTR];        // what the game asked for; what the graphics library was told last
static unsigned g_array, g_element;              // the game's bound buffers
static unsigned g_reads = 0xffff;                // the arrays the shader in use reads
void still_reads(unsigned a) { g_reads = a; }
unsigned still_reading(void) { return g_reads; }
bool still_from_memory(void);
const char *still_last(void);
static char g_last[200];
static bool g_verbose;                           // the bench wants to know which array each draw took (BH_PIXEL)
const char *still_last(void) { return g_last; }
static bool g_from_memory;                       // the last draw: some of it was not in a buffer of ours
bool still_from_memory(void) { return g_from_memory; }
static unsigned g_ready;                         // arrays that are switched on and have been given, a bit each
typedef struct Piece {
    const char *p;                               // NULL: free
    uint32_t bytes, sum;                         // of the largest use so far
    unsigned buffer;                             // 0: not kept (yet)
    uint32_t used, looked, wait_until, differed; // pictures; differed: the last one with a change
    uint32_t at, run;                            // the look at a large piece: how far it is, and the sum so far
    uint32_t full;                               // indices: the last picture that needed all of it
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
static uint64_t g_sent, g_saved, g_sent_before;
static unsigned g_most, g_no_room;             // the fullest the table has been; pieces it had no room for
uint64_t still_all_sent(void);
uint64_t still_all_sent(void) { return g_sent_before + g_sent; }           // bench: since the start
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
static uint32_t next_part(uint32_t s, const char *p, uint32_t at, uint32_t n) { return s * 31 + sum_of(p + at, n - at < PART ? n - at : PART); }
static uint32_t sum_all(const char *p, uint32_t n) { uint32_t s = 1; for (uint32_t at = 0; at < n; at += PART) s = next_part(s, p, at, n); return s; }
unsigned still_now(void) { return g_now; }
static Piece *slot_of(const char *p, bool make) {
    uint32_t h = ((uint32_t)(uintptr_t)p >> 2) * 2654435761u >> 21;      // 11 bits
    for (int k = 0; k < NPIECE; k++) {
        Piece *e = &g_piece[(h + (uint32_t)k) & (NPIECE - 1)];
        if (e->p == p) return e;
        if (!e->p) { if (make && g_count >= NPIECE * 3 / 4) g_no_room++; return make && g_count < NPIECE * 3 / 4 ? e : NULL; }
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
// Every 256 pictures. Buffers of pieces not drawn for ten seconds go. What is known about such a piece stays as long as its block has it:
// the game does not write an array again only because the block comes back into view, and nobody would tell us about it a second time.
// (It was forgotten once: a megabyte was sent with every picture after ten seconds at the other end of the house.) Pieces their block has
// let go of leave the table, which is made anew then, as it has chains.
static void sweep(void) {
    static Piece keep[NPIECE];
    int n = 0;
    for (int i = 0; i < NPIECE; i++) {
        Piece *e = &g_piece[i];
        if (!e->p) continue;
        const bool unused = g_now - e->used > 600, gone = e->owner ? *e->owner != e->p : unused;
        if (unused || gone) drop_buffer(e);
        if (!gone) keep[n++] = *e;
    }
    memset(g_piece, 0, sizeof g_piece);
    g_count = 0;
    for (int i = 0; i < n; i++) { Piece *e = slot_of(keep[i].p, true); if (e) { *e = keep[i]; g_count++; } else drop_buffer(&keep[i]); }
}
static uint32_t sample(const Piece *e, int k) { return *(const uint32_t *)(const void *)(e->p + ((e->bytes - 4) / 7 * (uint32_t)k & ~3u)); }
static bool g_reach;
static bool reach(const char *p, uint32_t bytes);
static void make_buffer(Piece *e) {
    if (g_reach && !reach(e->p, e->bytes)) { printf("  making a buffer: block + %#x, owner %p has %p now, used %u, differed %u, calm %d\n", e->offset, (const void *)e->owner, e->owner ? (const void *)*e->owner : NULL, e->used, e->differed, e->calm); return; }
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
    if (!e->p) { *e = (Piece){ .p = p, .bytes = bytes, .sum = sum_all(p, bytes), .summed = true, .used = g_now, .looked = g_now, .index = true }; g_count++; return NULL; }
    if (e->owner && *e->owner != p) { drop_buffer(e); e->owner = NULL; }  // the block has let go of it; this is something else by now
    if (!e->owner && !e->index) return NULL;
    bool first = e->used != g_now;
    e->used = g_now;
    if (bytes > e->bytes || e->index != index) {                          // more of it than before: start over with that
        drop_buffer(e);
        e->bytes = bytes; e->index = index; e->changed = e->sure = true;
    }
    if (bytes == e->bytes) e->full = g_now;
    // Made anew with less in it: what comes after that may not even be memory any more. (Not the list all squares share: each picture has draws
    // that need a little of it and one that needs all, and it never came to rest.)
    if (bytes < e->bytes && first && (e->changed || e->sure) && (!e->index || g_now - e->full > 1)) {
        if (e->buffer) g_total -= e->bytes - bytes;
        e->bytes = bytes; e->changed = e->sure = true;
    }
    if (e->buffer && !e->changed) for (int k = 0; k < 8 && !e->changed; k++) e->changed = sample(e, k) != e->sample[k];
    if (e->changed) e->at = 0;
    if (e->changed && e->bytes > LARGE) e->sure = true;
    if (e->buffer && !e->changed && g_now - e->looked < AGAIN) return e;
    if (e->buffer && !e->changed && !e->sure && e->bytes > LARGE) {       // time to look at it once more, a part with every picture
        if (!first) return e;
        e->run = next_part(e->at ? e->run : 1, p, e->at, e->bytes);
        if ((e->at += PART) < e->bytes) return e;
        e->at = 0;
        if (!e->summed || e->run == e->sum) { e->summed = true; e->sum = e->run; e->looked = g_now - (((uint32_t)(uintptr_t)p >> 6) & 63); return e; }
        e->changed = e->sure = true;             // somebody else wrote there
    }
    if (!e->buffer && (!first || (int32_t)(e->wait_until - g_now) > 0)) { if (e->sure) e->differed = g_now; return NULL; }
    bool same = !e->sure && !e->changed && !e->summed;                    // nobody said a thing, and there is no sum yet: make one now
    uint32_t s = e->sure ? 0 : sum_all(p, e->bytes);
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
    if (g_tell_over ? bytes < g_tell_over || times++ > 9 : !g_tell_at || g_now != g_tell_at) return;
    Piece *e = slot_of(p, false);
    char who[400] = "";
    if (bench_who_draws) bench_who_draws(g_caller, who, sizeof who);
    printf("%s %6u %s %p owner %d off %#x calm %d differed %d wait %d %s\n", *what == 'K' ? "HELD" : "SENT", bytes, what, (const void *)p, e && e->p && e->owner, e && e->p ? e->offset : 0, e && e->p ? e->calm : 0, e && e->p ? (int)(g_now - e->differed) : 0, e && e->p ? (int32_t)(e->wait_until - g_now) : 0, who);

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
// Bench, BH_REACH=1: is an array as long as the draw needs it?
size_t malloc_usable_size(void *);
static bool reach(const char *p, uint32_t bytes) {
    static int said;
    extern int pipe(int *); extern int write(int, const void *, size_t), read(int, void *, size_t);
    static int ends[2];
    if (!ends[1]) pipe(ends);
    for (uintptr_t a = (uintptr_t)p; a < (uintptr_t)p + bytes; a = (a | 4095) + 1) { char c; if (write(ends[1], (void *)a, 1) == 1) { read(ends[0], &c, 1); continue; }
        if (said++ < 20) { printf("REACH: picture %u: %u bytes of %p, no memory from %#x on, %s\n", (unsigned)g_now, (unsigned)bytes, (const void *)p, (unsigned)a, still_who()); for (int i = 0; i < 8; i++) if (g_want[i].on) printf("  array %d: %d of %#x, stride %d, %p, buffer %u, read %d\n", i, g_want[i].n, g_want[i].type, g_want[i].stride, (const void *)g_want[i].p, g_want[i].buffer, g_reads >> i & 1); }
        return false; }
    const Piece *e = slot_of(p, false);
    if ((uintptr_t)p & 7 || !e || !e->p || !e->owner) return true;                            // only the arrays of the world's blocks
    const size_t has = malloc_usable_size((void *)(uintptr_t)p);
    if (has < 64u << 20 && has + 16 >= bytes) return true;
    if (said++ < 20) { printf("REACH: picture %u: %u bytes of %p, which has %zu; block + %#x %s\n", (unsigned)g_now, (unsigned)bytes, (const void *)p, has, e && e->owner ? e->offset : 0, still_who()); }
    return false;
}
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
        if (g_verbose) snprintf(g_last, sizeof g_last, "%s, block + %#x, %u bytes, step %d, first corner %.3f %.3f %.3f", e ? "our buffer" : "memory", e ? e->offset : 0, bytes, step, (double)((const float *)(const void *)lo)[0], (double)((const float *)(const void *)lo)[1], (double)((const float *)(const void *)lo)[2]);
        if (e) { g_saved += bytes; if (g_verify > 0) check(e, bytes); told("KEPT", lo, bytes); } else { g_sent += bytes; g_from_memory = true; told("array", lo, bytes); }
        if (g_reach && !e) reach(lo, bytes);
        const char *copy = e ? NULL : gq_keep(lo, bytes);
        if (!e && !copy) { copy = lo; g_must_wait = true; }
        for (unsigned m = todo; m; m &= m - 1) {
            const int k = __builtin_ctz(m);
            const Attr *b = &g_want[k];
            if (b->buffer || b->step != step || (uintptr_t)(b->p - lo) >= (uintptr_t)step) continue;
            todo &= ~(1u << k);
            Attr c = *b;
            if (!e) { c.p = copy + (b->p - lo); tell(k, &c); continue; }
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
bool still_given(unsigned i, StillArray *a) {
    const Attr *w = &g_want[i & 15];
    *a = (StillArray){ w->n, w->stride, w->step, w->type, w->norm, w->buffer, w->p };
    return w->on;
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
StillState still_state(void) {
    StillState s = { 0, g_reads, g_array, g_element };
    for (int i = 0; i < NATTR; i++) if (g_want[i].on) s.on |= (uint16_t)(1u << i);
    return s;
}
void still_state_is(StillState s) {
    g_reads = s.reads; g_array = s.array; g_element = s.element;
    g_ready = 0;
    for (int i = 0; i < NATTR; i++) { g_want[i].on = s.on >> i & 1; if (g_want[i].on && g_want[i].n) g_ready |= 1u << i; }
}
void still_switches(void) { for (unsigned i = 0; i < 4; i++) if (g_want[i].on) glEnableVertexAttribArray(i); else glDisableVertexAttribArray(i); }
static void told_draw(int count) {               // bench: BH_SENT=PICTURE also lists its draws
    if (!g_tell_at || g_now != g_tell_at || !bench_who_draws) return;
    char who[400] = "";
    bench_who_draws(g_caller, who, sizeof who);
    printf("DRAW %d %s\n", count, who);
}
static bool g_time;                              // this picture is timed: one in 16, as asking for the time costs some itself
static uint32_t g_timed_us, g_timed_draws, g_timed;
static uint64_t now_us(void) { return g_time ? plat_us() : 0; }
static void drawn(uint64_t since) { if (g_must_wait) { gq_wait(); g_must_wait = false; } if (g_time) { g_timed_us += (uint32_t)(plat_us() - since); g_timed_draws++; } }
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
        g_must_wait = true;                      // nobody knows how much of the game's memory it needs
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
        told("KEPT index", idx, (uint32_t)count * 2);
    } else { top = highest(x, count); g_sent += (uint32_t)count * 2; told("index", idx, (uint32_t)count * 2); }
    arrays(top + 1);                             // may make buffers, so the index buffer is bound after it
    glBindBuffer(ELEMENT, e ? e->buffer : 0);
    glBindBuffer(ARRAY, g_array);
    const void *list = e ? NULL : gq_keep(idx, (uint32_t)count * 2);
    if (!e && !list) { list = idx; g_must_wait = true; }
    glDrawRangeElements(mode, 0, top, count, type, list);
    if (e) glBindBuffer(ELEMENT, 0);
    drawn(t);
}
void still_table(unsigned *now, unsigned *most, unsigned *no_room);
void still_table(unsigned *now, unsigned *most, unsigned *no_room) { *now = (unsigned)g_count; *most = g_most; *no_room = g_no_room; }
void still_picture(void) {
    if ((unsigned)g_count > g_most) g_most = (unsigned)g_count;
    if (g_verify < 0) g_reach = plat_is_bench() && getenv("BH_REACH");
    if (g_verify < 0) g_verbose = plat_is_bench() && getenv("BH_PIXEL");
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
void still_maybe_changed_array(const char *block, unsigned offset) { changed(block, offset, false); }
// The arrays in a DrawBlock begin with the ground in all its layers.
void still_changed(const char *block) { for (unsigned o = 8; o < 0xbc; o += 4) changed(block, o, false); }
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
    g_sent_before += g_sent;
    g_sent = g_saved = 0;
    return u;
}
