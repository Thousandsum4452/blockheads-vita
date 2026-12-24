#pragma once
// Packs and unpacks what the game saves, faster than the game does (pack.c).
#include <stdbool.h>
#include <stdint.h>
void pack_setup(uintptr_t app);                  // after linking
bool pack_ahead(void *world);                    // called every picture when a save is due, until it says true: the squares to be saved are packed ahead
void pack_forget(void);                          // the save is done, or the world is gone
