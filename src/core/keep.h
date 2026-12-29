#pragma once
// Small files of our own (settings), written by a thread of their own: the memory card can take a second for a few letters when something else is being copied, and the game
// stood still for that (1.7 s after the Controls screen, in 0.10.2). The old file stays until the new one is complete.
#include <stdbool.h>
void keep_more(const char *path, const char *text);                        // the same, but added at the end of the file
void keep_text(const char *path, const char *text);                        // text is copied; the newest text for a path counts
bool keep_wait(int ms);                          // until all of it is on the card; false: it took too long
