#pragma once
// The first window with text (a sign, "Exit?", a message of the tutorial) stopped the game for a second: the iOS layer reads the font and sets up all it
// needs for text only then. Here that is done in the main menu, in four parts, in moments when nobody presses anything,
// or else while the first world is loading.
#include "scene.h"
void warm_tick(const Scene *s);
