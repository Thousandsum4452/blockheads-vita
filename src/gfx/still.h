#pragma once
// Geometry that does not change is kept in graphics memory (still.c).
#include <stdbool.h>
#include <stdint.h>
// The game's calls, as gl_overlay.c passes them on. Pointers are only given to the graphics library when something is drawn.
void still_pointer(unsigned i, int n, unsigned type, unsigned char norm, int stride, const void *p, unsigned buffer);
void still_array(unsigned i, bool on);
void still_reads(unsigned arrays);                // the shader in use reads these, a bit each; the game leaves others switched on
// For the bench: that number, and what the game last said about an array; false: it is switched off.
unsigned still_reading(void);
typedef struct { int n, stride, step; unsigned type, norm, buffer; const void *p; } StillArray;
bool still_given(unsigned i, StillArray *a);
void still_buffer_gone(unsigned b);
void still_draw_arrays(unsigned mode, int first, int count);
void still_draw_elements(unsigned mode, int count, unsigned type, const void *idx);
void still_bound(unsigned array, unsigned element);                       // the buffers the game has bound now
void still_forget(void);                         // somebody else has used the graphics library
typedef struct { uint16_t on; unsigned reads, array, element; } StillState;
StillState still_state(void);                    // what the game has switched on and bound
void still_state_is(StillState s);
void still_switches(void);                       // tells the graphics library which arrays are switched on (the first four, more the game has not)
unsigned still_now(void);                        // the number of this picture
uint32_t still_sum(const char *p, uint32_t bytes);                         // a sum over memory; p at a multiple of 4
void still_picture(void);                        // once a picture
void still_changed(const char *draw_block);        // the game has just written the ground of this block of the world
void still_changed_array(const char *draw_block, unsigned offset);         // it has just written this one, and it is different now
void still_maybe_changed_array(const char *draw_block, unsigned offset);   // it has been written, and may be the same as before
void still_check_block(const char *draw_block, const char *when);          // bench, BH_STILL=1: complains about an array that changed without still_changed()
void still_nothing(void);                        // the world is gone
typedef struct { unsigned pieces, kb, sent_kb, saved_kb; } StillUse;
StillUse still_use(void);                        // since the last call: kilobytes sent and not sent
unsigned long still_all_draws(void);             // since the start
float still_draws(unsigned *draws);              // milliseconds a picture spends in its draws, and how many there are; since the last call
