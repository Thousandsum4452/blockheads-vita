#pragma once
// The folder for worlds: <data folder>/worlds. What the player puts in it (a world's folder, or a zip of one) is added to his
// worlds; copies of a normal worlds are kept in worlds/copies under their names. Runs before the game does.
#include "setup.h"
#include <stdint.h>
void worlds_run(SetupProgress progress);
// Copies of the worlds that have changed since the last one. For a thread of its own, while the game is in its menu: stop() says when it
// is not any more, writes() counts what the game writes to its databases. True: all are up to date; false: try again later.
bool worlds_copies(bool (*stop)(void), unsigned (*writes)(void));
void worlds_maps(void);                          // every start: the pictures of the maps are kept in app/maps (see bionic_common.c)

// Backups the player asks for (the BACKUP button of each world): <data folder>/backups. Not on the thread that draws: they take a moment.
typedef struct { char folder[80], id[33], name[64], why[24]; int64_t when; unsigned kb; bool creative; } Backup;              // when: seconds since 1970; why: "BEFORE CREATIVE", or empty
typedef enum { BACKUP_OK, BACKUP_FULL, BACKUP_FAILED } BackupResult;
int worlds_backups(const char *id, Backup *to, int most);                  // the newest first, those of that world before all others
BackupResult worlds_backup(const char *id, bool creative, const char *why, unsigned (*writes)(void));                    // writes(): as above, NULL: no world is open
BackupResult worlds_put_back(const char *folder, char id[33]);             // as a world beside the others; id: the one it got
BackupResult worlds_go_back(const char *folder, const char *id, unsigned (*writes)(void));           // the world becomes what it was in that backup of it. In the menu only, and after a backup of how it is now
void worlds_backup_remove(const char *folder);
