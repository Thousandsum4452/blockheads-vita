#pragma once
// Saving without making the game wait. A save writes about 1 MB to the two databases of a world and waits for the memory card
// twice; on the Vita that stopped the picture for 0.3 to 0.8 seconds. Here the bytes are copied, and a thread of its own writes
// them, in exactly the same order and with the same waits in between. So what is on the card is at every moment something the
// game itself would have left there, only a little later: a hard stop can cost the last save, never the world.
#include <stdbool.h>
#include <stddef.h>
void late_opened(int fd, const char *host_path);  // files with a name in .mdb are written late; all others are left alone
bool late_file(int fd);
int late_write(int fd, const void *p, size_t n, long at);                 // at < 0: at the file's own position, which moves on. The bytes written, or -1
long late_position(int fd, long to);              // to >= 0: goes there; returns the position
int late_sync(int fd);                            // 0, or -1 when something before could not be written
bool late_sync_path(const char *host_path);       // any other file: the wait for the card happens in the background. false: not taken
void late_settle(void);                           // comes back when everything is on the card
void late_settle_path(const char *host_path);     // the same, if it is one of these files
void late_closed(int fd);
bool late_broken(void);                           // the card is full or gone: nothing can be saved any more in this run
unsigned late_waiting(void);                      // bytes not written yet
unsigned late_count(void);                        // grows with everything that is written to a world; odd: some of it is still on its way
int file_pwrite(int fd, const void *p, size_t n, long at);                // libc_fs.c: right now, and fills a gap after the end with zeros
