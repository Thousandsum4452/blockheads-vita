#pragma once
// Time of day and weather as the player wants them, for each world by itself (the menu "Time & weather"). A lock keeps them as they are
// for ever. The world's own clock goes on behind it, so plants grow and Blockheads get tired as always: only what is seen of the sun is another
// moment of the same day. Without the lock the clock is put forward once, and the weather is lent for a few minutes.
#include "scene.h"
enum { SKY_MORNING, SKY_NOON, SKY_EVENING, SKY_NIGHT, SKY_TIMES };
enum { SKY_CLEAR, SKY_RAIN, SKY_STORM, SKY_WEATHERS };
void sky_setup(uintptr_t app);
void sky_tick(const Scene *s);
void sky_picture_done(void);                     // the world's clock is right again
void sky_forget(void *world);                    // it is about to go
bool sky_ready(void);
int sky_time(void), sky_weather(void);           // what is chosen; -1: nothing, it goes its own way
bool sky_time_locked(void), sky_weather_locked(void), sky_fast(void);
void sky_set_time(int time), sky_set_weather(int weather);
void sky_lock_time(bool on), sky_lock_weather(bool on);
void sky_set_fast(bool on);                      // a day in twenty seconds, for films
int sky_minutes(void);                           // on a clock of 24 hours where the view is: minutes since midnight
