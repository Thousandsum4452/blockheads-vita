#pragma once
// Where the player looks.
// The stick that is set to "camera" moves the view over the world without walking, through the same functions of the game that a
// dragging finger uses. And the view always stands on whole pixels of the screen, so that the thin lines between blocks stay.
#include "scene.h"

bool camera_setup(uintptr_t app);                // after linking
void camera_picture(int w, int h);               // how many pixels the game's picture has now (it can be drawn smaller); any thread
void camera_picture_size(int *w, int *h);        // what it is now
float camera_speed(void);                        // the player's "stick speed" as a factor: 1 is the middle

// In a world with nothing over it, once a tick. push: the camera's stick; walking: another stick makes him walk.
void camera_tick(const Scene *s, Dir push, bool walking);
bool camera_moving(void);                        // at this moment
bool camera_away(void);                          // the player has looked away, and the view waits there
Square camera_middle(void *world);               // the square in the middle of the view
void camera_follow(void *world);                 // he walks: the view goes with him again
void camera_stay_tick(const Scene *s);           // the switch CAMERA STAYS; every tick with a world
void camera_home(const Scene *s);                // back to the Blockhead
void camera_check(void *view, float dt);         // every tick, in the menus as well: lets go of a view that nobody holds any more
void camera_forget(void);                        // no world any more
void camera_after_window(const Scene *s);        // a window or the map is closed: the view goes back to where it belongs
