#pragma once
// What can be touched in the present picture: every button, slider and row of choices the game draws, with its place on the
// screen. The game's screens are all made of the same few controls, so watching those being drawn knows every menu.
#include <stdbool.h>
#include <stdint.h>

typedef enum { SPOT_BUTTON, SPOT_SLIDER, SPOT_CHOICES, SPOT_COLOR } SpotKind;
typedef struct {
    void *object, *owner;                        // owner: who is told when it is pressed. Both only to be compared: they may be gone by the time of the next tick
    const char *owner_class, *action;            // the owner's class and what it is told, "playButton:"; never NULL
    SpotKind kind;
    float x, y, w, h;                            // screen pixels, y down
    float vw, vh;                                // how large its visible part is
    float cx, cy;                                // where a finger should go: the middle of its visible part
    bool enabled, world;                         // world: belongs to the screen around the world (inventory, pause button ...)
    float shown;                                 // how much of it can be seen, 0..1
    int choices, chosen;                         // SPOT_CHOICES
} Spot;

bool spots_setup(uintptr_t app);
void spots_picture_done(void);                   // the picture is complete: spots() is now about this one
void spots_touched(void);                        // the game was told of a touch, so its screens may no longer be those of the last picture
bool spots_true(void);                           // nothing like that since the last picture
const Spot *spots(int *count);
int spots_count(void);                           // the bench: so many in this picture until now
void spots_check(void *button, const float matrix[16], int from);          // the bench: would spots_note() have written what the game's function did?
bool spots_around_world(void);                   // the game is drawing the buttons that lie around the world (not the front ones)
void spots_note(void *button, const float matrix[16]);                     // this button is in the picture, although the game's function for it is not called
const Spot *spot_of(void *object);               // where that one was drawn; NULL: not in the last picture
// Called at the end of the game's own screens, while things of the same kind can still be drawn with their matrix.
extern void (*g_spots_front)(const float matrix[16], float dt);
void spots_render_slot(void *inventory_button, const float matrix[16], float dt, float dx, float dy);         // dx, dy: that far from its own place
extern void (*g_spots_button)(void *button, const float matrix[16], float dt);                                     // after each button of a menu: another one can be drawn beside it
void spots_render_button(void *button, const float matrix[16], float dt);
void spots_log(void);                            // study aid
extern bool (*g_spots_hide)(void);               // true: what lies over the world is not drawn now
