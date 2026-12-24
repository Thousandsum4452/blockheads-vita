#pragma once
// Writes a property list in the binary form, much faster than the original (plist.c).
#include <stdbool.h>
void plist_setup(void);                          // once CoreFoundation is running
void *plist_data(const void *allocator, const void *list);       // a CFData the caller owns; NULL: leave it to the original
void *plist_read(const void *allocator, const void *data, unsigned long options);      // the list in an XML text, for the caller to release; NULL: the same
