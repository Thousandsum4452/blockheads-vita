#pragma once
// Brings parts of the world into memory shortly before they come into view (ahead.c).
void ahead_tick(void *view_controller);          // on the game's main thread, between two pictures
