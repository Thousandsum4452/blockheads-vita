#pragma once
// What one tick of the controls works with, for the parts that share it: controls.c (the world), bag.c (the inventory),
// focus.c (menus) and hints.c. The objects are read fresh at every tick, because a world can go away at any time.
#include "controls.h"
#include "objc.h"

typedef struct {
    void *view, *world, *ui, *wui, *head;        // GameView, World, UIManager, WorldUI, the active Blockhead
    PadState pad;                                // held now
    uint32_t down;                               // pressed since the last tick, a bit per PAD_...
    float dt;                                    // seconds since the last tick
} Scene;
#define PRESSED(s, b) ((s)->down >> (b) & 1)

typedef struct { float x, y; } Dir;
typedef struct { int x, y; float wait; } Steps;  // for one use of pad_steps(); starts as zero
// Steps from the D-pad and the left stick: one at once, then after a moment a steady run. y down. False: none this time.
bool pad_steps(Steps *st, const Scene *s, int *dx, int *dy);

void game_sound(const char *name, float pitch);  // one of the game's own, such as "click.wav"
bool game_sound_ready(const char *name);         // reads it from the card, if it has not been heard yet; false: there is none
float pulse(void);                               // 0..1..0, about once a second, for things that glow
bool controls_other_head(const Scene *s, int step);                        // to the next or previous Blockhead; false: he is the only one
void controls_head_page(const Scene *s);         // opens the page of the Blockhead himself: sleep, needs, name
int controls_heads(const Scene *s);              // how many the player has
