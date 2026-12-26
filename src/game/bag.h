#pragma once
// The inventory with buttons. Triangle opens all slots, clothes and baskets at once, and a picker goes from slot to slot;
// a chest opened with a button is part of it. A stack is taken, carried and put down as in other games. All moves go through
// the game's own functions, and what is carried stays in its slot until it is put down, so nothing can get lost.
#include "scene.h"
#include <stddef.h>
bool bag_setup(uintptr_t app);
bool bag_on(void);
void bag_open(Scene *s);
void bag_close(Scene *s);                        // s may be NULL when the world is gone
void bag_forget(void);                           // the world is about to go (farewell.c)
bool bag_tick(Scene *s);                         // true: the buttons were for the inventory
void bag_draw(void);
// Beside the chest with every item (creative.c), which then has the picker until bag_enter():
void bag_enter(const Scene *s, float y);         // to his slot nearest to that height
void bag_leave(void);                            // the finger takes over: the slots stay open, as after a tap on the hand, and the picker goes
bool bag_carrying(void);
void bag_carried(char *to, size_t size);         // "99 STONE", "BASKET WITH ALL IN IT"
const char *bag_name(void);                      // what the picker is on, or what is carried
void bag_put_back(const Scene *s);               // it was never away
void bag_give_away(const Scene *s);              // what is carried is gone for good
void bag_hints(void);                            // says what the buttons do now
bool bag_hold(const Scene *s, int slot, int part);                         // that stack comes into the hand; part -1: the slot itself
bool bag_next(const Scene *s, int step);         // the next stack comes into the hand: from slot to slot, and of a basket only the first (quick.h)
void bag_undo_next(const Scene *s);              // the button was only the beginning of holding it: the item from before is back in his hand
int bag_to_shop(const Scene *s);                 // what he holds goes into the shop whose window is open; how many pieces
void bag_empty_hand(const Scene *s);             // the next bag_next() brings back what he had
int bag_take_new(const Scene *s, void *pieces);  // a list of new pieces of one kind: into his gold slots, then the blue ones; how many found room
// The same by touch, without the picker (touch_buttons.c).
bool bag_touch_open(const Scene *s, bool *chest);                          // all slots are shown, because he tapped the hand or opened a chest; also looks where they are
int bag_store_all(const Scene *s);               // into the chest; how many pieces
bool bag_slot_under(float x, float y);           // one of his own slots or of the open chest, but not the hand
void bag_throw_under(const Scene *s, float x, float y);                    // out in front of him, all of that stack
void bag_touch_show(const Scene *s);             // as a tap on the hand: all slots open
bool bag_hand_open(const Scene *s);              // they are open because he tapped the hand
void bag_slots_close(const Scene *s);            // however they were opened
void bag_glow_all(uint32_t argb);                // around all of them
typedef struct { float x, y, w, h; } Box;        // screen pixels, y down
bool bag_hand_box(const Scene *s, Box *b);       // where the hand is; false: not in this picture
#define MOST_BOXES 24
int bag_boxes(const Scene *s, Box *to, int most);                          // what stands on the screen meanwhile: the slots, the chest's window, the Blockheads, pause and crystals; leaves room for one more
