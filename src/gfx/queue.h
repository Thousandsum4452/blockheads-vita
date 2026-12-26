#pragma once
// Drawing on a second processor. The game says what it wants drawn, a few thousand calls a picture, and each of them kept its thread busy until the
// graphics library was done with it: 5 to 8 of the 16.7 ms in a large base. Here the calls are written down in order (a ring of 1 MB, with a copy of what they
// point to) and a thread of ours, on another processor, makes them. The game goes on at once. It only waits when it asks something (the number of a new
// texture, a picture read back), and at the end of a picture until the one before is on the screen.
//
//   game's code -> still.c / gl_overlay.c -> queue.c -> (other thread) gl_vita.c -> vitaGL
//
// Files of ours that draw include this after their own list of gl calls: the names then mean the ones here.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../loader/symbols.h"

void gq_setup(const SymEntry *const *tables, int n, const SymEntry *const *ours, int nours);        // before the game's libraries are loaded, after all tables: the game's
                                                 // gl calls (every name in tables) go through here, except those that ours took (they call us themselves)
bool gq_start(void (*first)(void));              // on the game's thread, when the graphics library is ready; first: run on the new thread before anything else
bool gq_on(void);
void gq_swap(void (*show)(void));                // the picture is complete; show: hands it to the screen, on the other thread. Waits until the one before is there
void gq_wait(void);                              // until everything asked for so far is done
void gq_call(void (*what)(void *), void *arg);   // on the drawing thread, and waits for it
const void *gq_keep(const void *p, size_t n);    // a copy that lives until the next draw is done; p itself when there is no queue. NULL: too large (then: gq_wait() after the draw)
typedef struct { unsigned pictures, busy_us, asked, waited_us; } QueueUse;  // busy_us: what the other thread worked; asked: how often the game had to wait for an answer; waited_us: at the end of a picture
QueueUse gq_use(void);                           // since the last call
unsigned gq_busy_us(void);                       // the other thread's work for the last whole picture

typedef uint32_t GqWord;
// A tape: calls that are written down apart, to be made later or more than once (behind.c, kept.c). While one runs, nothing goes to the other thread.
typedef struct GqTape GqTape;
enum { TAPE_ALL, TAPE_STATE };                   // TAPE_STATE: only what stays afterwards (what is switched on, bound, chosen), nothing is drawn
bool gq_tape_begin(int room);                    // bytes; false: not now
GqTape *gq_tape_end(bool again);                 // again: it is to be played more than once. NULL: that cannot be, or it did not fit; then all of it has been drawn already
void gq_tape_play(GqTape *t, int what);
bool gq_tape_good(const GqTape *t);              // nothing it uses has been given back since
void gq_tape_away(void);                         // stop writing: what is on the tape is drawn, and the rest goes the usual way
void gq_tape_drop(GqTape *t);                    // not needed any more
bool gq_tape_runs(void);
unsigned gq_tape_size(const GqTape *t);
void gq_post(void *fn, int n, const GqWord *a);
void gq_draw(void *fn, int n, const GqWord *a);  // the same; what gq_keep() copied before it is not needed after it
void gq_gen(bool texture, int n, unsigned *to);
void gq_data(void *fn, int n, const GqWord *a, int at, const void *p, size_t bytes);       // word number "at" is a pointer to so many bytes
#ifdef GQ_NAMES
#define GQ_W(x) ((GqWord)(uintptr_t)(x))
#define GQ_DRAW(fn, ...) do { const GqWord a_[] = { __VA_ARGS__ }; gq_draw((void *)(fn), (int)(sizeof a_ / 4), a_); } while (0)
#define GQ_POST(fn, ...) do { const GqWord a_[] = { __VA_ARGS__ }; gq_post((void *)(fn), (int)(sizeof a_ / 4), a_); } while (0)
static inline void gqn_Bind2(void (*f)(unsigned, unsigned), unsigned a, unsigned b) { GQ_POST(f, a, b); }
static inline void gqn_One(void (*f)(unsigned), unsigned a) { GQ_POST(f, a); }
#define glActiveTexture(a) gqn_One(glActiveTexture, a)
#define glBindBuffer(a, b) gqn_Bind2(glBindBuffer, a, b)
#define glBindTexture(a, b) gqn_Bind2(glBindTexture, a, b)
#define glBlendFunc(a, b) gqn_Bind2(glBlendFunc, a, b)
#define glDisable(a) gqn_One(glDisable, a)
#define glEnable(a) gqn_One(glEnable, a)
#define glDisableVertexAttribArray(a) gqn_One(glDisableVertexAttribArray, a)
#define glEnableVertexAttribArray(a) gqn_One(glEnableVertexAttribArray, a)
#define glDeleteProgram(a) gqn_One(glDeleteProgram, a)
#define glUseProgram(a) gqn_One(glUseProgram, a)
#define glBlendFuncSeparate(a, b, c, d) GQ_POST(glBlendFuncSeparate, (GqWord)(a), (GqWord)(b), (GqWord)(c), (GqWord)(d))
#define glColorMask(a, b, c, d) GQ_POST(glColorMask, (GqWord)(a), (GqWord)(b), (GqWord)(c), (GqWord)(d))
#define glViewport(a, b, c, d) GQ_POST(glViewport, (GqWord)(a), (GqWord)(b), (GqWord)(c), (GqWord)(d))
#define glScissor(a, b, c, d) GQ_POST(glScissor, (GqWord)(a), (GqWord)(b), (GqWord)(c), (GqWord)(d))
#define glClear(a) gqn_One(glClear, a)
#define glBindFramebuffer(a, b) GQ_POST(glBindFramebuffer, (GqWord)(a), (GqWord)(b))
#define glTexParameteri(a, b, c) GQ_POST(glTexParameteri, a, b, (GqWord)(c))
#define glUniform1i(a, b) GQ_POST(glUniform1i, (GqWord)(a), (GqWord)(b))
#define glDrawArrays(a, b, c) GQ_DRAW(glDrawArrays, a, (GqWord)(b), (GqWord)(c))
#define glDrawElements(a, b, c, d) GQ_DRAW(glDrawElements, a, (GqWord)(b), c, GQ_W(d))
#define glDrawRangeElements(a, b, c, d, e, f) GQ_DRAW(glDrawRangeElements, a, b, c, (GqWord)(d), e, GQ_W(f))
#define glVertexAttribPointer(a, b, c, d, e, f) GQ_POST(glVertexAttribPointer, a, (GqWord)(b), c, d, (GqWord)(e), GQ_W(f))
#define glBindAttribLocation(a, b, c) gq_data((void *)glBindAttribLocation, 3, (const GqWord[]){ a, b, GQ_W(c) }, 2, c, strlen(c) + 1)
#define glDeleteBuffers(n, b) gq_data((void *)glDeleteBuffers, 2, (const GqWord[]){ (GqWord)(n), GQ_W(b) }, 1, b, (size_t)(n) * 4)
#define glDeleteTextures(n, b) gq_data((void *)glDeleteTextures, 2, (const GqWord[]){ (GqWord)(n), GQ_W(b) }, 1, b, (size_t)(n) * 4)
#define glBufferData(t, n, p, u) gq_data((void *)glBufferData, 4, (const GqWord[]){ t, (GqWord)(n), GQ_W(p), u }, 2, p, (size_t)(n))
#define glTexImage2D(t, l, k, w, h, b, f, y, p) gq_data((void *)glTexImage2D, 9, (const GqWord[]){ t, l, (GqWord)(k), (GqWord)(w), (GqWord)(h), b, f, y, GQ_W(p) }, 8, p, (size_t)(w) * (size_t)(h) * 4)
#define glTexSubImage2D(t, l, x, y, w, h, f, k, p) gq_data((void *)glTexSubImage2D, 9, (const GqWord[]){ t, l, x, y, (GqWord)(w), (GqWord)(h), f, k, GQ_W(p) }, 8, p, (size_t)(w) * (size_t)(h) * 4)
#define glGenBuffers(n, b) gq_gen(false, n, b)
#define glGenTextures(n, b) gq_gen(true, n, b)
#endif
