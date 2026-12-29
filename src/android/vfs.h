#pragma once
// The files inside the user's APK, read straight from game.apk on the memory card.
// On Android the game's own library (libv) maps the whole APK into memory, 99 MB the Vita does not have. Here only the
// list of names is kept (under 200 KB); a file's bytes are read when the game asks for them.
//   <APK>/x      is assets/x                    (the iOS app's folder)
//   /System/x    is com.apportable.system/x     (fonts and language data)
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VFS_FD_BASE 640                          // 640..767: open files of the APK
#define VFS_FD_MAX 128

typedef struct { bool dir; uint32_t size, id; int64_t mtime; } VfsStat;

bool vfs_init(const char *apk_host_path);        // false (and logged) if it is no APK of the game
void vfs_add_memory(const char *path, const void *data, size_t n);   // a small system file (/proc/cpuinfo, ...) kept in memory
bool vfs_owns(const char *norm);                 // is this path one of ours, there or not? (normalized Android path)
bool vfs_stat(const char *norm, VfsStat *st);
int vfs_child(const char *dir, int cursor, char *name, size_t n, VfsStat *st);   // listing: next cursor or -1; start at 0

static inline bool vfs_is_fd(int fd) { return fd >= VFS_FD_BASE && fd < VFS_FD_BASE + VFS_FD_MAX; }
// Reads a file into memory now, on the calling thread, so that opening and reading it later costs nothing. vfs_ahead_end() gives the memory
// of all of them back (what is open keeps its own until it is closed).
void vfs_ahead(const char *norm);
void vfs_ahead_end(void);
void vfs_ahead_once(const char *norm);           // the same for a packed one, given up when it is closed for the first time
int vfs_open(const char *norm);                  // a descriptor or -1
int vfs_close(int fd);
int vfs_read(int fd, void *buf, size_t n);
int vfs_pread(int fd, void *buf, size_t n, long off);
long vfs_lseek(int fd, long off, int whence);    // -1: invalid
bool vfs_fstat(int fd, VfsStat *st);
void *vfs_share(int fd);                         // a large unpacked file's bytes, to be used as a map; give back with:
bool vfs_unshare(void *p);

// Setup: unpacks one member of the APK ("lib/armeabi-v7a/libv.so") to a file; skips it if it is there with that size.
bool vfs_extract(const char *member, const char *host_path);
// Where members of the APK are and how they are packed (deflate), for whoever wants to read them himself; answers how many it found.
typedef struct { uint32_t at, csize, size; bool packed; } VfsMember;
int vfs_members(const char *const *names, int n, VfsMember *out);
bool vfs_raw(int *fd, uint32_t at, void *buf, size_t n);                  // bytes of the APK, through a descriptor of the caller's own (-1 at first)
