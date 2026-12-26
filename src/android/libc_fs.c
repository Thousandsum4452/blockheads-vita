// Files, folders and memory maps.
// Every path the game gives is an Android path; bionic_path() turns it into one under our data folder.
// File descriptors: files are the host's own fds; sockets and pipes are ours (BIONIC_SOCK_FD_BASE and
// up) and go to libc_net.c; files inside the APK are vfs.c's (VFS_FD_BASE and up).
#include "bionic.h"
#include "vfs.h"
#include "writer.h"
#include "../core/log.h"
#include "../core/waits.h"
#include "../platform/platform.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

// Normalizes the path into var; true if it is one inside the APK.
#define IN_APK(var, p) char var[512]; bionic_normalize((p) ? (p) : "", var, sizeof var); if (vfs_owns(var))
#define HOSTPATH(var, p) char var[512]; bionic_path((p), var, sizeof var); late_settle_path(var)       // a database: what waits for the card goes first

// Returns -1 with the game's errno set from the host's.
static int fail(void) { bionic_errno_from_host_now(); return -1; }

// ---- Android's struct stat (32-bit ARM: the kernel's stat64, 104 bytes) -----------------------------
typedef struct {
    uint64_t st_dev;
    uint8_t pad0[4];
    uint32_t st_ino32;
    uint32_t st_mode, st_nlink, st_uid, st_gid;
    uint64_t st_rdev;
    uint8_t pad3[4];
    int64_t st_size;
    uint32_t st_blksize;
    uint64_t st_blocks;
    int32_t st_atime_s, st_atime_ns, st_mtime_s, st_mtime_ns, st_ctime_s, st_ctime_ns;
    uint64_t st_ino;
} BStat;
_Static_assert(sizeof(BStat) == 104, "bionic struct stat is 104 bytes");
_Static_assert(offsetof(BStat, st_size) == 48 && offsetof(BStat, st_blocks) == 64, "bionic stat layout");

#define B_S_IFDIR 0040000u
#define B_S_IFREG 0100000u

static void stat_to_bionic(const struct stat *h, BStat *b, uint32_t ino) {
    memset(b, 0, sizeof *b);
    b->st_dev = 1;
    b->st_ino32 = ino;
    b->st_ino = ino;
    b->st_mode = (S_ISDIR(h->st_mode) ? B_S_IFDIR : B_S_IFREG) | 0770u;
    b->st_nlink = 1;
    b->st_uid = b->st_gid = 10123;
    b->st_size = (int64_t)h->st_size;
    b->st_blksize = 4096;
    b->st_blocks = ((uint64_t)h->st_size + 511) / 512;
    b->st_atime_s = (int32_t)h->st_atime;
    b->st_mtime_s = (int32_t)h->st_mtime;
    b->st_ctime_s = (int32_t)h->st_ctime;
}

// A stable fake inode number per path, so code that compares inodes still works.
static uint32_t path_inode(const char *s) {
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h | 1u;
}

static int read_only(void) { bionic_set_errno(30 /* EROFS */); return -1; }
static int no_entry(void) { bionic_set_errno(B_ENOENT); return -1; }
static void vfs_to_bionic(const VfsStat *v, BStat *b) {
    memset(b, 0, sizeof *b);
    b->st_dev = 2;
    b->st_ino32 = v->id;
    b->st_ino = v->id;
    b->st_mode = (v->dir ? B_S_IFDIR : B_S_IFREG) | 0550u;
    b->st_nlink = 1;
    b->st_uid = b->st_gid = 10123;
    b->st_size = v->size;
    b->st_blksize = 65536;
    b->st_blocks = (v->size + 511u) / 512;
    b->st_atime_s = b->st_mtime_s = b->st_ctime_s = (int32_t)v->mtime;
}

static int bx_stat(const char *path, BStat *b) {
    IN_APK(norm, path) {
        VfsStat v;
        if (!vfs_stat(norm, &v)) return no_entry();
        vfs_to_bionic(&v, b);
        return 0;
    }
    HOSTPATH(host, path);
    struct stat st;
    if (stat(host, &st) != 0) { LOGD("file", "stat %s: none", path); return fail(); }
    LOGD("file", "stat %s", path);
    stat_to_bionic(&st, b, path_inode(host));
    return 0;
}
// Folders opened as files. The Vita cannot do that, and libv does it for every folder it lists (its DIR starts with the
// descriptor), so a folder gets a number of its own here, 800..879, and readdir() below understands libv's DIR.
#define DIR_FD_BASE 800
#define DIR_FD_MAX 80
static struct { char *path; void *list; } g_dirfd[DIR_FD_MAX];
static pthread_mutex_t g_dirfd_mtx = PTHREAD_MUTEX_INITIALIZER;
static bool is_dir_fd(int fd) { return fd >= DIR_FD_BASE && fd < DIR_FD_BASE + DIR_FD_MAX; }
static int dir_fd_open(const char *path) {
    int r = -1;
    pthread_mutex_lock(&g_dirfd_mtx);
    for (int i = 0; i < DIR_FD_MAX && r < 0; i++) if (!g_dirfd[i].path) { g_dirfd[i].path = strdup(path); r = DIR_FD_BASE + i; }
    pthread_mutex_unlock(&g_dirfd_mtx);
    if (r < 0) bionic_set_errno(24);             // EMFILE
    return r;
}
static int dir_fd_close(int fd);

static int bx_fstat(int fd, BStat *b) {
    if (late_file(fd)) late_settle();
    if (is_dir_fd(fd) && g_dirfd[fd - DIR_FD_BASE].path) return bx_stat(g_dirfd[fd - DIR_FD_BASE].path, b);
    if (vfs_is_fd(fd)) {
        VfsStat v;
        if (!vfs_fstat(fd, &v)) { bionic_set_errno(B_EBADF); return -1; }
        vfs_to_bionic(&v, b);
        return 0;
    }
    if (net_is_socket_fd(fd)) {
        memset(b, 0, sizeof *b);
        b->st_mode = 0140000u | 0777u;           // S_IFSOCK
        return 0;
    }
    struct stat st;
    if (fstat(fd, &st) != 0) return fail();
    stat_to_bionic(&st, b, 0x10000u + (uint32_t)fd);
    return 0;
}

// ---- memory maps of files --------------------------------------------------------------------------------
// The Vita has no file maps, so a map is a copy in memory. The game's database (LMDB) reads its file through a shared map
// and writes it with write(); so whatever is written to a file also goes into the shared maps of that file.
typedef struct { void *addr; size_t len; uint32_t file; long off; size_t top; } MapEntry;   // file: 0 = not a shared file map; top: nothing but zeros from there on
static MapEntry g_maps_tbl[256];
static pthread_mutex_t g_map_mtx = PTHREAD_MUTEX_INITIALIZER;
static int g_shared_maps;
static uint32_t g_fd_file[800];                  // which file an open descriptor is (path_inode of its host path)
static char *g_fd_path[800];                     // its path, when it was opened for writing

static void wrote_file(int fd, const void *buf, size_t n, long at) {   // n bytes went to the file at this place
    if (!g_shared_maps || fd < 0 || fd >= 800 || !g_fd_file[fd]) return;
    pthread_mutex_lock(&g_map_mtx);
    for (int i = 0; i < 256; i++) {
        MapEntry *m = &g_maps_tbl[i];
        if (!m->addr || m->file != g_fd_file[fd]) continue;
        long from = at > m->off ? at : m->off, to = at + (long)n < m->off + (long)m->len ? at + (long)n : m->off + (long)m->len;
        if (from < to) { memcpy((char *)m->addr + (from - m->off), (const char *)buf + (from - at), (size_t)(to - from)); if ((size_t)(to - m->off) > m->top) m->top = (size_t)(to - m->off); }
    }
    pthread_mutex_unlock(&g_map_mtx);
}

// For the bench: every large map as it is now, in DIR/commit-FILE-N.mdb.
int bionic_maps_dump(const char *dir, int n) {
    int done = 0;
    pthread_mutex_lock(&g_map_mtx);
    for (int i = 0; i < 256; i++) {
        const MapEntry *m = &g_maps_tbl[i];
        if (!m->addr || !m->file || m->len < (4u << 20) || !m->top) continue;
        char part[400], path[400];
        snprintf(path, sizeof path, "%s/commit-%08x-%d.mdb", dir, (unsigned)m->file, n);
        snprintf(part, sizeof part, "%s/part", dir);
        FILE *f = fopen(part, "wb");
        if (!f) continue;
        const bool ok = fwrite(m->addr, 1, m->top, f) == m->top;
        if (fclose(f) == 0 && ok && rename(part, path) == 0) done++;
    }
    pthread_mutex_unlock(&g_map_mtx);
    return done;
}
// For the bench: is every shared map the same as its file, once nothing waits any more? Returns the number of differences.
int bionic_maps_check(void) {
    int bad = 0;
    late_settle();
    pthread_mutex_lock(&g_map_mtx);
    for (int i = 0; i < 256; i++) {
        MapEntry *m = &g_maps_tbl[i];
        if (!m->addr || !m->file || m->len < (4u << 20)) continue;          // not the lock files: those live in memory only
        for (int fd = 3; fd < 800; fd++) {
            static char b[65536];
            struct stat st;
            if (g_fd_file[fd] != m->file || !late_file(fd) || fstat(fd, &st) != 0) continue;
            off_t was = lseek(fd, 0, SEEK_CUR), at = m->off;
            lseek(fd, at, SEEK_SET);
            for (ssize_t r; at - m->off < (off_t)m->len && (r = read(fd, b, sizeof b)) > 0; at += r) {
                size_t n = (size_t)r < m->len - (size_t)(at - m->off) ? (size_t)r : m->len - (size_t)(at - m->off);
                if (memcmp(b, (char *)m->addr + (at - m->off), n)) { bad++; LOGE("file", "map and file differ in the block at %ld", (long)at); }
            }
            lseek(fd, was, SEEK_SET);
            LOGI("file", "map %d: %ld KB of the file compared, %d differences", i, (long)(at - m->off) / 1024, bad);
            break;
        }
    }
    pthread_mutex_unlock(&g_map_mtx);
    return bad;
}

// ---- opening, reading, writing --------------------------------------------------------------------
#define RANDOM_FD 799                             // /dev/urandom and /dev/random
static int bx_open(const char *path, int flags, int mode) {
    (void)mode;
    if (path && (!strcmp(path, "/dev/urandom") || !strcmp(path, "/dev/random"))) return RANDOM_FD;
    IN_APK(norm, path) {
        VfsStat v;
        if (!vfs_stat(norm, &v)) return no_entry();
        if (flags & 3) return read_only();
        if (v.dir) return dir_fd_open(norm);
        int fd = vfs_open(norm);
        LOGD("file", "open %s -> %d (%u KB)", path, fd, v.size / 1024);
        if (fd < 0) bionic_set_errno(24);
        return fd;
    }
    HOSTPATH(host, path);
    struct stat st;
    if (!(flags & 3) && stat(host, &st) == 0 && S_ISDIR(st.st_mode)) return dir_fd_open(path);
    int fd = open(host, bionic_host_open_flags(flags), 0666);              // (the game passes any number when it only reads)
    if (flags & 0100 && bionic_is_map(host)) {
        extern unsigned g_map_files, g_map_failed;                         // map_save.c
        if (fd >= 0) g_map_files++; else if (++g_map_failed < 4) LOGW("map", "a picture could not be written (%d): %s", errno, host + strlen(plat_data_dir()));
    }
    if (fd < 0) { LOGD("file", "open %s failed", path); return fail(); }
    LOGD("file", "open %s -> %d", path, fd);
    if (fd < 800) {
        g_fd_file[fd] = path_inode(host);
        free(g_fd_path[fd]);
        g_fd_path[fd] = flags & 3 ? strdup(host) : NULL;
    }
    late_opened(fd, host);
    return fd;
}
static int bx_open_2(const char *path, int flags) { return bx_open(path, flags, 0); }

// ---- how much the card is used (bionic_file_use) ----
static FileUse g_use;
static uint64_t g_use_us, g_use_drawing_us;
static uint32_t g_drawing_thread;
void bionic_this_thread_draws(void) { g_drawing_thread = plat_thread_id(); waits_here(); }
uint64_t bionic_drawing_thread_us(void) { return plat_thread_ran_us(g_drawing_thread); }
static void used(unsigned *what, size_t bytes, uint64_t since) {
    waited(WAIT_FILES, since);
    uint64_t us = plat_us() - since;
    __atomic_fetch_add(what, 1, __ATOMIC_RELAXED);
    __atomic_fetch_add(&g_use.kb, (unsigned)bytes, __ATOMIC_RELAXED);     // bytes here, KB in bionic_file_use()
    __atomic_fetch_add(&g_use_us, us, __ATOMIC_RELAXED);
    if (plat_thread_id() == g_drawing_thread) __atomic_fetch_add(&g_use_drawing_us, us, __ATOMIC_RELAXED);
}
FileUse bionic_file_use(void) {
    FileUse u;
    u.writes = __atomic_exchange_n(&g_use.writes, 0, __ATOMIC_RELAXED); u.syncs = __atomic_exchange_n(&g_use.syncs, 0, __ATOMIC_RELAXED);
    u.reads = __atomic_exchange_n(&g_use.reads, 0, __ATOMIC_RELAXED); u.kb = __atomic_exchange_n(&g_use.kb, 0, __ATOMIC_RELAXED) >> 10;
    u.ms = (unsigned)(__atomic_exchange_n(&g_use_us, 0, __ATOMIC_RELAXED) / 1000); u.drawing_ms = (unsigned)(__atomic_exchange_n(&g_use_drawing_us, 0, __ATOMIC_RELAXED) / 1000);
    return u;
}

static int bx_read(int fd, void *buf, size_t n) {
    if (net_is_socket_fd(fd)) return net_read(fd, buf, n);
    if (vfs_is_fd(fd)) { int r = vfs_read(fd, buf, n); if (r < 0) bionic_set_errno(B_EIO); return r; }
    if (fd == RANDOM_FD) { plat_random(buf, n); return (int)n; }
    if (late_file(fd)) late_settle();
    uint64_t t = plat_us();
    ssize_t r = read(fd, buf, n);
    used(&g_use.reads, 0, t);
    return r < 0 ? fail() : (int)r;
}
static int bx_pread(int fd, void *b, size_t n, long off) {
    if (vfs_is_fd(fd)) { int r = vfs_pread(fd, b, n, off); if (r < 0) bionic_set_errno(B_EIO); return r; }
    if (late_file(fd)) late_settle();
    off_t old = lseek(fd, 0, SEEK_CUR);
    if (old < 0 || lseek(fd, off, SEEK_SET) < 0) return fail();
    int r = bx_read(fd, b, n);
    lseek(fd, old, SEEK_SET);
    return r;
}
static int write_late(int fd, const void *buf, size_t n, long at) {        // a database: the maps at once, the card in the background
    uint64_t t = plat_us();
    long to = at < 0 ? late_position(fd, -1) : at;
    if (late_write(fd, buf, n, at) < 0) { bionic_set_errno(B_EIO); return -1; }
    wrote_file(fd, buf, n, to);
    used(&g_use.writes, n, t);
    return (int)n;
}
static int bx_write(int fd, const void *buf, size_t n) {
    if (vfs_is_fd(fd)) { bionic_set_errno(B_EBADF); return -1; }
    if (net_is_socket_fd(fd)) return net_write(fd, buf, n);
    if (fd == 1 || fd == 2) {                    // the game writing to stdout/stderr by number
        LOGI(fd == 1 ? "stdout" : "stderr", "%.*s", (int)n, (const char *)buf);
        return (int)n;
    }
    if (late_file(fd)) return write_late(fd, buf, n, -1);
    long at = g_shared_maps ? (long)lseek(fd, 0, SEEK_CUR) : 0;
    uint64_t t = plat_us();
    ssize_t r = write(fd, buf, n);
    used(&g_use.writes, r > 0 ? (size_t)r : 0, t);
    if (r > 0) wrote_file(fd, buf, (size_t)r, at);
    return r < 0 ? fail() : (int)r;
}
int file_pwrite(int fd, const void *p, size_t n, long at) {               // right now; also for the writer's thread (writer.c)
    // Past the end of the file: Linux fills the gap with zeros. The memory card's file system may not, so it is done here.
    off_t end = lseek(fd, 0, SEEK_END);
    static const char zeros[4096];
    if (end < 0) return -1;
    for (off_t k; end < at; end += k) { k = at - end < 4096 ? at - end : 4096; if (write(fd, zeros, (size_t)k) != (ssize_t)k) return -1; }
    if (lseek(fd, at, SEEK_SET) < 0) return -1;
    size_t done = 0;
    while (done < n) { ssize_t r = write(fd, (const char *)p + done, n - done); if (r <= 0) break; done += (size_t)r; }
    return done || !n ? (int)done : -1;
}
static int bx_pwrite(int fd, const void *b, size_t n, long off) {
    if (vfs_is_fd(fd) || net_is_socket_fd(fd)) { bionic_set_errno(B_EBADF); return -1; }
    if (late_file(fd)) return write_late(fd, b, n, off);
    off_t old = lseek(fd, 0, SEEK_CUR);
    if (old < 0) return fail();
    uint64_t t = plat_us();
    int r = file_pwrite(fd, b, n, off);
    if (r < 0) bionic_errno_from_host_now(); else { wrote_file(fd, b, (size_t)r, off); used(&g_use.writes, (size_t)r, t); }
    lseek(fd, old, SEEK_SET);
    return r;
}
typedef struct { const void *p; size_t n; } BIovec;
static int bx_writev(int fd, const BIovec *v, int cnt) {
    int done = 0;
    for (int i = 0; i < cnt; i++) { int r = v[i].n ? bx_write(fd, v[i].p, v[i].n) : 0; if (r < 0) return done ? done : -1; done += r; if ((size_t)r < v[i].n) break; }
    return done;
}
extern bool epoll_is_fd(int fd);
extern int epoll_close(int fd);
static int bx_close(int fd) {
    if (epoll_is_fd(fd)) return epoll_close(fd);
    if (net_is_socket_fd(fd)) return net_close(fd);
    if (vfs_is_fd(fd)) { if (vfs_close(fd) == 0) return 0; bionic_set_errno(B_EBADF); return -1; }
    if (is_dir_fd(fd)) return dir_fd_close(fd);
    if (fd == RANDOM_FD) return 0;
    if (fd >= 0 && fd <= 2) return 0;
    late_closed(fd);
    return close(fd) == 0 ? 0 : fail();
}
static long bx_lseek(int fd, long off, int whence) {
    if (vfs_is_fd(fd)) { long r = vfs_lseek(fd, off, whence); if (r < 0) bionic_set_errno(B_EINVAL); return r; }
    if (is_dir_fd(fd)) return 0;
    if (net_is_socket_fd(fd)) { bionic_set_errno(29 /* ESPIPE */); return -1; }
    if (late_file(fd)) {
        if (whence == SEEK_SET || whence == SEEK_CUR) return late_position(fd, whence == SEEK_SET ? off : late_position(fd, -1) + off);
        late_settle();
        off_t end = lseek(fd, off, whence);
        return end < 0 ? fail() : late_position(fd, (long)end);
    }
    off_t r = lseek(fd, off, whence);
    return r < 0 ? fail() : (long)r;
}
static int64_t bx_lseek64(int fd, int64_t off, int whence) {
    if (vfs_is_fd(fd) || is_dir_fd(fd) || late_file(fd)) return bx_lseek(fd, (long)off, whence);
    if (net_is_socket_fd(fd)) { bionic_set_errno(29); return -1; }
    off_t r = lseek(fd, (off_t)off, whence);
    return r < 0 ? fail() : (int64_t)r;
}
static int bx_fsync(int fd) {
    if (net_is_socket_fd(fd) || vfs_is_fd(fd) || is_dir_fd(fd)) return 0;
    uint64_t t = plat_ms(), us = plat_us();
    if (fd >= 0 && fd < 800 && !late_file(fd) && g_fd_path[fd] && late_sync_path(g_fd_path[fd])) { used(&g_use.syncs, 0, us); return 0; }      // the game's settings
    if (late_file(fd)) { int r = late_sync(fd); used(&g_use.syncs, 0, us); if (r) bionic_set_errno(B_EIO); return r; }
    int r = fsync(fd);
    used(&g_use.syncs, 0, us);
    static int said;
    if ((t = plat_ms() - t) > 100 && said < 50) { said++; LOGI("file", "the memory card took %u ms to save", (unsigned)t); }
    return r == 0 ? 0 : fail();
}
static int bx_ftruncate(int fd, long len) { if (late_file(fd)) late_settle(); return ftruncate(fd, len) == 0 ? 0 : fail(); }

static int bx_fcntl(int fd, int cmd, int arg) {
    if (net_is_socket_fd(fd)) {
        extern int net_fcntl(int fd, int cmd, int arg);
        return net_fcntl(fd, cmd, arg);
    }
    switch (cmd) {
    case 1: case 2: return 0;                    // F_GETFD / F_SETFD (close-on-exec)
    case 3: return 2;                            // F_GETFL: read+write
    case 4: return 0;                            // F_SETFL
    case 5: *(short *)(uintptr_t)arg = 2; return 0;   // F_GETLK: nobody else has a lock (F_UNLCK)
    case 6: case 7: return 0;                    // F_SETLK / F_SETLKW: this is the only process there is
    default:
        LOGW("file", "fcntl(%d, %d) not supported", fd, cmd);
        bionic_set_errno(B_EINVAL);
        return -1;
    }
}
static int bx_ioctl(int fd, int req, void *arg) {
    if (net_is_socket_fd(fd)) {
        extern int net_ioctl(int fd, int req, void *arg);
        return net_ioctl(fd, req, arg);
    }
    LOGW("file", "ioctl(%d, 0x%x) not supported", fd, req);
    bionic_set_errno(B_EINVAL);
    return -1;
}
static int bx_dup2(int oldfd, int newfd) {
    LOGW("file", "dup2(%d, %d) not supported", oldfd, newfd);
    bionic_set_errno(B_EINVAL);
    return -1;
}
static int bx_sendfile(int out, int in, long *offset, size_t count) {
    char buf[16384];
    size_t done = 0;
    if (offset && lseek(in, *offset, SEEK_SET) < 0) return fail();
    while (done < count) {
        size_t want = count - done < sizeof buf ? count - done : sizeof buf;
        int r = bx_read(in, buf, want);
        if (r <= 0) break;
        if (bx_write(out, buf, (size_t)r) != r) return -1;
        done += (size_t)r;
    }
    if (offset) *offset += (long)done;
    return (int)done;
}

// ---- paths --------------------------------------------------------------------------------------------
static int bx_access(const char *path, int mode) {
    IN_APK(norm, path) return !vfs_stat(norm, NULL) ? no_entry() : mode & 2 ? read_only() : 0;
    HOSTPATH(host, path);
    struct stat st;
    (void)mode;
    bool ok = stat(host, &st) == 0;
    LOGD("file", "access %s: %s", path, ok ? "yes" : "no");
    return ok ? 0 : fail();
}
// The map's pictures are elsewhere (bionic_common.c), but their folder is also made in the world: whoever lists the world must find it.
static void map_folder(const char *path, bool make) {
    char norm[512], host[512], parent[512];
    bionic_normalize(path, norm, sizeof norm);
    char *last = strrchr(norm, '/');
    if (!last) return;
    *last = 0;                                   // saves/<ID>/map is where it always was
    snprintf(host, sizeof host, "%s/%s", bionic_path(norm, parent, sizeof parent), last + 1);
    if (!make) { rmdir(host); return; }
    mkdir(host, 0777);
    snprintf(host, sizeof host, "%s/app/maps", plat_data_dir());
    mkdir(host, 0777);
}
static int bx_mkdir(const char *path, int mode) {
    IN_APK(norm, path) return read_only();
    HOSTPATH(host, path);
    (void)mode;
    if (bionic_is_map(host)) map_folder(path, true);
    return mkdir(host, 0777) == 0 ? 0 : fail();
}
static int remove_folder(const char *path, const char *host) { if (bionic_is_map(host)) map_folder(path, false); return rmdir(host) == 0 ? 0 : fail(); }
static int bx_rmdir(const char *path) { IN_APK(norm, path) return read_only(); HOSTPATH(host, path); return remove_folder(path, host); }
static int bx_unlink(const char *path) { IN_APK(norm, path) return read_only(); HOSTPATH(host, path); return unlink(host) == 0 ? 0 : fail(); }
static int bx_remove(const char *path) {
    IN_APK(norm, path) return read_only();
    HOSTPATH(host, path);
    struct stat st;
    if (stat(host, &st) == 0 && S_ISDIR(st.st_mode)) return remove_folder(path, host);
    return unlink(host) == 0 ? 0 : fail();
}
static int bx_rename(const char *from, const char *to) {
    IN_APK(norm, from) return read_only();
    IN_APK(norm2, to) return read_only();
    late_settle();                               // a whole folder may move
    HOSTPATH(a, from);
    HOSTPATH(b, to);
    // The Vita refuses to rename onto an existing file; Android replaces it.
    struct stat st;
    if (stat(b, &st) == 0 && !S_ISDIR(st.st_mode)) unlink(b);
    if (rename(a, b) == 0) return 0;
    static int said;
    if (said++ < 5) LOGW("file", "%s could not be renamed (%d)", from, errno);
    return fail();
}
static int bx_truncate(const char *path, long len) { HOSTPATH(host, path); return truncate(host, len) == 0 ? 0 : fail(); }

// Permissions, owners and times don't exist on the Vita's file system: succeed if the file exists.
static int exists_or_fail(const char *path) { return bx_access(path, 0); }
static int bx_chmod(const char *path, int mode) { (void)mode; return exists_or_fail(path); }
static int bx_fchmod(int fd, int mode) { (void)fd; (void)mode; return 0; }
static int bx_fchmodat(int dirfd, const char *path, int mode, int flags) { (void)dirfd; (void)mode; (void)flags; return exists_or_fail(path); }
static int bx_fchown(int fd, int uid, int gid) { (void)fd; (void)uid; (void)gid; return 0; }
static int bx_utimes(const char *path, const void *tv) { (void)tv; return exists_or_fail(path); }
static int bx_utimensat(int dirfd, const char *path, const void *ts, int flags) { (void)dirfd; (void)ts; (void)flags; return exists_or_fail(path); }

static int bx_readlink(const char *path, char *buf, size_t n) {
    LOGD("file", "readlink %s", path);
    (void)path; (void)buf; (void)n;
    bionic_set_errno(B_EINVAL);                 // nothing is a symbolic link here
    return -1;
}
static int bx_symlink(const char *target, const char *path) {
    LOGW("file", "symlink %s -> %s not supported", path, target);
    bionic_set_errno(B_EPERM);
    return -1;
}
static int bx_link(const char *from, const char *to) {
    LOGW("file", "link %s -> %s not supported", to, from);
    bionic_set_errno(B_EPERM);
    return -1;
}
static long bx_pathconf(const char *path, int name) {
    (void)path;
    return name == 3 ? 255 : name == 4 ? 1024 : -1;    // _PC_NAME_MAX, _PC_PATH_MAX
}

static char *bx_realpath(const char *path, char *resolved) {
    LOGD("file", "realpath %s", path);
    char norm[512];
    bionic_normalize(path, norm, sizeof norm);
    HOSTPATH(host, norm);
    struct stat st;
    if (vfs_owns(norm)) { if (!vfs_stat(norm, NULL)) { no_entry(); return NULL; } }
    else if (stat(host, &st) != 0) { fail(); return NULL; }
    if (!resolved) return strdup(norm);
    snprintf(resolved, 4096, "%s", norm);       // PATH_MAX on Android is 4096
    return resolved;
}
static char *bx_getcwd(char *buf, size_t n) {
    const char *cwd = bionic_cwd();
    if (!buf) return strdup(cwd);
    if (strlen(cwd) + 1 > n) { bionic_set_errno(B_ERANGE); return NULL; }
    return strcpy(buf, cwd);
}
static int bx_chdir(const char *path) {
    char norm[512];
    bionic_normalize(path, norm, sizeof norm);
    HOSTPATH(host, norm);
    struct stat st;
    VfsStat v;
    if (vfs_owns(norm)) {
        if (!vfs_stat(norm, &v)) return no_entry();
        if (!v.dir) { bionic_set_errno(B_ENOTDIR); return -1; }
        bionic_set_cwd(norm);
        return 0;
    }
    if (stat(host, &st) != 0) return fail();
    if (!S_ISDIR(st.st_mode)) { bionic_set_errno(B_ENOTDIR); return -1; }
    bionic_set_cwd(norm);
    return 0;
}

// Android's statfs (32-bit ARM: the kernel's statfs64, packed to 4 bytes, 84 bytes)
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t f_type, f_bsize;
    uint64_t f_blocks, f_bfree, f_bavail, f_files, f_ffree;
    int32_t f_fsid[2];
    uint32_t f_namelen, f_frsize, f_flags, f_spare[4];
} BStatfs;
_Static_assert(sizeof(BStatfs) == 84, "bionic statfs is 84 bytes");

static int bx_statfs(const char *path, BStatfs *b) {
    HOSTPATH(host, path);
    uint64_t total = 0, avail = 0;
    if (!plat_disk_space(host, &total, &avail)) { total = 16ull << 30; avail = 8ull << 30; }
    memset(b, 0, sizeof *b);
    b->f_type = 0xEF53;                          // ext4
    b->f_bsize = b->f_frsize = 4096;
    b->f_blocks = total / 4096;
    b->f_bfree = b->f_bavail = avail / 4096;
    b->f_files = 1u << 20;
    b->f_ffree = 1u << 19;
    b->f_namelen = 255;
    return 0;
}

// ---- folders ------------------------------------------------------------------------------------------
// Android's struct dirent (280 bytes); DIR is ours.
typedef struct {
    uint64_t d_ino;
    int64_t d_off;
    uint16_t d_reclen;
    uint8_t d_type;
    char d_name[256];
} BDirent;
_Static_assert(offsetof(BDirent, d_name) == 19, "bionic dirent layout");

typedef struct {
    DIR *host;                                   // NULL: a folder of the APK
    char path[512];                              // host path of the folder, for d_type (or the Android path in the APK)
    BDirent ent;
    long pos;
} BDir;

static int bx_fstatfs(int fd, BStatfs *b) { (void)fd; return bx_statfs("/data", b); }

static BDir *bx_opendir(const char *path) {
    IN_APK(norm, path) {
        VfsStat v;
        if (!vfs_stat(norm, &v)) { no_entry(); return NULL; }
        if (!v.dir) { bionic_set_errno(B_ENOTDIR); return NULL; }
        BDir *bd = calloc(1, sizeof *bd);
        if (bd) snprintf(bd->path, sizeof bd->path, "%s", norm);
        return bd;
    }
    HOSTPATH(host, path);
    DIR *d = opendir(host);
    if (!d) { fail(); return NULL; }
    BDir *bd = calloc(1, sizeof *bd);
    bd->host = d;
    snprintf(bd->path, sizeof bd->path, "%s", host);
    return bd;
}
// A small first word is not our BDir but libv's DIR: a folder descriptor. Its listing hangs on that descriptor.
static BDir *real_dir(BDir *bd) {
    if (!bd) return NULL;
    int fd = *(const int *)(const void *)bd;
    if (!is_dir_fd(fd)) return bd;
    if (!g_dirfd[fd - DIR_FD_BASE].path) return NULL;
    void **l = &g_dirfd[fd - DIR_FD_BASE].list;
    if (!*l) *l = bx_opendir(g_dirfd[fd - DIR_FD_BASE].path);
    return *l;
}
static int bx_closedir(BDir *bd);
static int dir_fd_close(int fd) {
    int i = fd - DIR_FD_BASE;
    pthread_mutex_lock(&g_dirfd_mtx);
    if (g_dirfd[i].list) bx_closedir(g_dirfd[i].list);
    free(g_dirfd[i].path);
    g_dirfd[i].path = NULL;
    g_dirfd[i].list = NULL;
    pthread_mutex_unlock(&g_dirfd_mtx);
    return 0;
}
static BDirent *bx_readdir(BDir *bd) {
    bd = real_dir(bd);
    if (!bd) return NULL;
    if (!bd->host) {
        VfsStat v;
        int next = vfs_child(bd->path, (int)bd->pos, bd->ent.d_name, sizeof bd->ent.d_name, &v);
        if (next < 0) return NULL;
        bd->pos = next;
        bd->ent.d_type = v.dir ? 4 : 8;
        bd->ent.d_ino = v.id;
        bd->ent.d_off = next;
        bd->ent.d_reclen = sizeof bd->ent;
        return &bd->ent;
    }
    struct dirent *e = readdir(bd->host);
    if (!e) return NULL;
    memset(&bd->ent, 0, sizeof bd->ent);
    snprintf(bd->ent.d_name, sizeof bd->ent.d_name, "%s", e->d_name);
    char full[800];
    snprintf(full, sizeof full, "%s/%s", bd->path, e->d_name);
    struct stat st;
    bd->ent.d_type = stat(full, &st) == 0 ? (S_ISDIR(st.st_mode) ? 4 : 8) : 0;   // DT_DIR / DT_REG
    bd->ent.d_ino = path_inode(full);
    bd->ent.d_off = ++bd->pos;
    bd->ent.d_reclen = sizeof bd->ent;
    return &bd->ent;
}
static int bx_readdir_r(BDir *bd, BDirent *e, BDirent **res) {
    BDirent *d = bx_readdir(bd);
    if (d) *e = *d;
    *res = d ? e : NULL;
    return 0;
}
static void bx_rewinddir(BDir *bd) {
    bd = real_dir(bd);
    if (!bd) return;
    if (bd->host) rewinddir(bd->host);
    bd->pos = 0;
}
static int bx_scandir(const char *path, BDirent ***out, int (*keep)(const BDirent *), int (*cmp)(const void *, const void *)) {
    BDir *bd = bx_opendir(path);
    if (!bd) return -1;
    BDirent **v = NULL, *e;
    int n = 0, cap = 0;
    while ((e = bx_readdir(bd))) {
        if (keep && !keep(e)) continue;
        if (n == cap) {
            BDirent **w = realloc(v, (size_t)(cap = cap ? cap * 2 : 32) * sizeof *v);
            if (!w) break;
            v = w;
        }
        v[n] = malloc(sizeof *e);
        if (!v[n]) break;
        *v[n++] = *e;
    }
    bx_closedir(bd);
    if (cmp && n) qsort(v, (size_t)n, sizeof *v, cmp);
    *out = v ? v : malloc(sizeof *v);
    return n;
}
static int bx_dirfd(BDir *bd) { (void)bd; bionic_set_errno(B_EINVAL); return -1; }
static int bx_creat(const char *p, int mode) { return bx_open(p, 01 | 0100 | 01000, mode); }
static int bx_closedir(BDir *bd) {
    if (!bd) return -1;
    if (is_dir_fd(*(const int *)(const void *)bd)) return dir_fd_close(*(const int *)(const void *)bd);
    if (bd->host) closedir(bd->host);
    free(bd);
    return 0;
}

// ---- fts (walking a folder tree) ---------------------------------------------------------------------
// Android's FTSENT (32-bit). We fill the fields a caller reads: path, name, level, info, statp.
typedef struct BFtsEnt {
    struct BFtsEnt *fts_cycle, *fts_parent, *fts_link;
    long fts_number;
    void *fts_pointer;
    char *fts_accpath, *fts_path;
    int fts_errno, fts_symfd;
    size_t fts_pathlen, fts_namelen;
    uint32_t fts_ino, fts_dev, fts_nlink;
    short fts_level;
    unsigned short fts_info, fts_flags, fts_instr;
    BStat *fts_statp;
    char fts_name[256];
} BFtsEnt;
_Static_assert(offsetof(BFtsEnt, fts_level) == 56 && offsetof(BFtsEnt, fts_name) == 68, "bionic FTSENT layout");

enum { FTS_D = 1, FTS_DP = 6, FTS_F = 8, FTS_NS = 10 };

typedef struct FtsFrame { BDir *dir; char path[512]; short level; struct FtsFrame *up; } FtsFrame;
typedef struct {
    char **roots; int nroots, next_root;
    FtsFrame *top;
    BFtsEnt ent;
    BStat st;
    char path[512];
} BFts;

static BFts *bx_fts_open(char *const *paths, int options, void *compar) {
    (void)options; (void)compar;
    BFts *f = calloc(1, sizeof *f);
    while (paths && paths[f->nroots]) f->nroots++;
    f->roots = calloc((size_t)f->nroots + 1, sizeof(char *));
    for (int i = 0; i < f->nroots; i++) f->roots[i] = strdup(paths[i]);
    return f;
}

static BFtsEnt *fts_fill(BFts *f, const char *path, short level, int info_if_ok) {
    BFtsEnt *e = &f->ent;
    memset(e, 0, sizeof *e);
    snprintf(f->path, sizeof f->path, "%s", path);
    e->fts_path = e->fts_accpath = f->path;
    e->fts_pathlen = strlen(f->path);
    const char *slash = strrchr(path, '/');
    snprintf(e->fts_name, sizeof e->fts_name, "%s", slash && slash[1] ? slash + 1 : path);
    e->fts_namelen = strlen(e->fts_name);
    e->fts_level = level;
    e->fts_statp = &f->st;
    if (bx_stat(path, &f->st) != 0) e->fts_info = FTS_NS;
    else e->fts_info = (unsigned short)((f->st.st_mode & B_S_IFDIR) ? info_if_ok : FTS_F);
    return e;
}

static BFtsEnt *bx_fts_read(BFts *f) {
    for (;;) {
        if (!f->top) {
            if (f->next_root >= f->nroots) return NULL;
            const char *root = f->roots[f->next_root++];
            BFtsEnt *e = fts_fill(f, root, 0, FTS_D);
            if (e->fts_info == FTS_D) {
                FtsFrame *fr = calloc(1, sizeof *fr);
                snprintf(fr->path, sizeof fr->path, "%s", root);
                fr->dir = bx_opendir(root);
                fr->level = 0;
                f->top = fr;
                fts_fill(f, root, 0, FTS_D);   // opendir may have changed f->path's neighbours
            }
            return &f->ent;
        }
        FtsFrame *fr = f->top;
        BDirent *d = fr->dir ? bx_readdir(fr->dir) : NULL;
        if (!d) {                                // folder finished: post-order entry
            f->top = fr->up;
            if (fr->dir) bx_closedir(fr->dir);
            BFtsEnt *e = fts_fill(f, fr->path, fr->level, FTS_DP);
            free(fr);
            return e;
        }
        if (!strcmp(d->d_name, ".") || !strcmp(d->d_name, "..")) continue;
        char child[512];
        snprintf(child, sizeof child, "%s/%s", fr->path, d->d_name);
        BFtsEnt *e = fts_fill(f, child, (short)(fr->level + 1), FTS_D);
        if (e->fts_info == FTS_D) {
            FtsFrame *sub = calloc(1, sizeof *sub);
            snprintf(sub->path, sizeof sub->path, "%s", child);
            sub->dir = bx_opendir(child);
            sub->level = (short)(fr->level + 1);
            sub->up = fr;
            f->top = sub;
            fts_fill(f, child, sub->level, FTS_D);
        }
        return &f->ent;
    }
}

static int bx_fts_close(BFts *f) {
    if (!f) return 0;
    while (f->top) {
        FtsFrame *fr = f->top;
        f->top = fr->up;
        if (fr->dir) bx_closedir(fr->dir);
        free(fr);
    }
    for (int i = 0; i < f->nroots; i++) free(f->roots[i]);
    free(f->roots);
    free(f);
    return 0;
}

// ---- memory maps --------------------------------------------------------------------------------------
// There is no virtual memory to map files into: a map is plain memory, filled from the file once.
// Changes to a "shared" file map are not written back (the game only reads its maps, as far as seen).
#define B_MAP_FAILED ((void *)-1)
#define BIG_MAP (4u << 20)                       // the save databases (32 and 64 MB): not from the heap, which they would break up
// Getting 64 MB from the system and clearing them takes a third of a second, and a world's block is given back and asked for again several
// times before it is played. One block is kept; only the part that was in use has to be cleared.
static struct { void *p; size_t n, top; } g_spare;                         // with g_map_mtx held
static void *big_take(size_t n) {
    if (g_spare.p && g_spare.n == n) { void *p = g_spare.p; memset(p, 0, g_spare.top); g_spare.p = NULL; return p; }
    void *p = plat_big_alloc(n);
    if (p || !g_spare.p) return p;
    plat_big_free(g_spare.p, g_spare.n);         // it was in the way
    g_spare.p = NULL;
    return plat_big_alloc(n);
}
static void big_give(void *p, size_t n, size_t top) {
    if (g_spare.p || n < 16u << 20 || top > n / 2) { plat_big_free(p, n); return; }
    g_spare.p = p; g_spare.n = n; g_spare.top = top;
}
static void map_drop(void *p, size_t n) { if (n >= BIG_MAP) plat_big_free(p, n); else free(p); }

// When a world opens, the database maps its file, looks how large the map should be, gives it back and maps the file again. The bytes are
// kept for that moment, so that the card is read once.
#define KEEP_LEAST (1u << 20)
#define KEEP_MOST (8u << 20)
static struct { void *p; size_t n; uint32_t file; uint64_t at; } g_kept;
static size_t from_kept(uint32_t file, void *to, size_t n) {               // to NULL: only forget it. With g_map_mtx held
    size_t got = 0;
    if (to && g_kept.p && g_kept.file == file && plat_ms() - g_kept.at < 1000) memcpy(to, g_kept.p, got = g_kept.n < n ? g_kept.n : n);
    if (g_kept.p) map_drop(g_kept.p, g_kept.n);
    g_kept.p = NULL;
    return got;
}

static void *bx_mmap(void *addr, size_t len, int prot, int flags, int fd, long off) {
    (void)addr;
    if (!len) { bionic_set_errno(B_EINVAL); return B_MAP_FAILED; }
    size_t alen = (len + 4095) & ~(size_t)4095;
    if ((prot & 4) && (flags & 0x20)) {          // PROT_EXEC: code the runtime writes itself; never freed
        void *x = plat_alloc_exec(alen);
        LOGD("file", "executable map: %zu KB at %p", alen / 1024, x);
        if (x) return x;
    }
    if (!(flags & 0x20) && off == 0 && vfs_is_fd(fd)) {
        void *s = vfs_share(fd);
        if (s) return s;
    }
    void *p = alen >= BIG_MAP ? NULL : memalign(4096, alen);
    size_t got = 0;
    if (alen >= BIG_MAP) {
        const bool file = !(flags & 0x20) && off == 0 && fd >= 0 && fd < 800 && !vfs_is_fd(fd) && g_fd_file[fd];
        pthread_mutex_lock(&g_map_mtx);
        p = big_take(alen);
        if (p || !g_kept.p) got = from_kept(file ? g_fd_file[fd] : 0, file ? p : NULL, len);
        else { from_kept(0, NULL, 0); p = big_take(alen); }           // it was in the way
        pthread_mutex_unlock(&g_map_mtx);
    }
    if (!p) { LOGE("file", "no memory for a map of %zu KB", alen / 1024); bionic_set_errno(B_ENOMEM); return B_MAP_FAILED; }
    if (alen < BIG_MAP) memset(p, 0, alen);
    if (!(flags & 0x20)) {                       // not MAP_ANONYMOUS: copy the file's bytes in
        if (vfs_is_fd(fd)) {
            int r = vfs_pread(fd, p, len, off);
            LOGD("file", "map of an APK file: %zu KB", len / 1024);
            if (r < 0) { map_drop(p, alen); bionic_set_errno(B_EIO); return B_MAP_FAILED; }
        } else if (net_is_socket_fd(fd) || lseek(fd, off + (long)got, SEEK_SET) < 0) { map_drop(p, alen); bionic_set_errno(B_EBADF); return B_MAP_FAILED; }
        if (vfs_is_fd(fd)) got = len;
        const uint64_t t = plat_us();
        while (got < len) {
            ssize_t r = read(fd, (char *)p + got, len - got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        waited(WAIT_FILES, t);
        LOGD("file", "mmap fd %d: %zu KB, %zu bytes from the file", fd, len / 1024, got);
    }
    pthread_mutex_lock(&g_map_mtx);
    int slot = -1;
    for (int i = 0; i < 256; i++) if (!g_maps_tbl[i].addr) { slot = i; break; }
    if (slot >= 0) g_maps_tbl[slot] = (MapEntry){ p, alen, 0, off, (prot & 2) || (flags & 0x20) ? alen : got };
    if (slot >= 0 && !(flags & 0x20) && (flags & 1) && fd >= 0 && fd < 800) { g_maps_tbl[slot].file = g_fd_file[fd]; g_shared_maps++; }
    pthread_mutex_unlock(&g_map_mtx);
    if (slot < 0) LOGW("file", "too many memory maps; this one will never be freed");
    return p;
}
static int bx_munmap(void *addr, size_t len) {
    if (vfs_unshare(addr)) return 0;
    pthread_mutex_lock(&g_map_mtx);
    for (int i = 0; i < 256; i++) {
        if (g_maps_tbl[i].addr == addr) {
            if (((len + 4095) & ~(size_t)4095) < g_maps_tbl[i].len) LOGW("file", "partial munmap (%zu of %zu bytes) frees the whole map", len, g_maps_tbl[i].len);
            if (g_maps_tbl[i].len < KEEP_LEAST) free(addr);
            else {
                from_kept(0, NULL, 0);
                if (g_maps_tbl[i].file && !g_maps_tbl[i].off && g_maps_tbl[i].len <= KEEP_MOST) { g_kept.p = addr; g_kept.n = g_maps_tbl[i].len; g_kept.file = g_maps_tbl[i].file; g_kept.at = plat_ms(); }
                else if (g_maps_tbl[i].len < BIG_MAP) free(addr);
                else big_give(addr, g_maps_tbl[i].len, g_maps_tbl[i].top);
            }
            g_maps_tbl[i].addr = NULL;
            if (g_maps_tbl[i].file) g_shared_maps--;
            pthread_mutex_unlock(&g_map_mtx);
            return 0;
        }
    }
    pthread_mutex_unlock(&g_map_mtx);
    LOGW("file", "munmap of unknown address %p", addr);
    return 0;
}
static void *bx_mremap(void *old, size_t old_len, size_t new_len, int flags) {
    (void)flags;
    void *p = bx_mmap(NULL, new_len, 3, 0x22, -1, 0);
    if (p == B_MAP_FAILED) return p;
    memcpy(p, old, old_len < new_len ? old_len : new_len);
    bx_munmap(old, old_len);
    return p;
}
static int bx_mprotect(void *addr, size_t len, int prot) { (void)addr; (void)len; (void)prot; return 0; }
static int bx_madvise(void *addr, size_t len, int advice) { (void)addr; (void)len; (void)advice; return 0; }
static int bx_mlock(const void *addr, size_t len) { (void)addr; (void)len; return 0; }

const SymEntry g_bionic_fs_syms[] = {
    SYM_AS("writev", bx_writev), SYM_AS("readdir_r", bx_readdir_r), SYM_AS("dirfd", bx_dirfd), SYM_AS("creat", bx_creat),
    SYM_AS("fstatfs", bx_fstatfs), SYM_AS("pread", bx_pread), SYM_AS("rewinddir", bx_rewinddir), SYM_AS("scandir", bx_scandir),
    SYM_AS("stat", bx_stat), SYM_AS("lstat", bx_stat), SYM_AS("fstat", bx_fstat),
    SYM_AS("open", bx_open), SYM_AS("__open_2", bx_open_2), SYM_AS("read", bx_read), SYM_AS("write", bx_write),
    SYM_AS("close", bx_close), SYM_AS("lseek", bx_lseek), SYM_AS("lseek64", bx_lseek64), SYM_AS("fsync", bx_fsync),
    SYM_AS("ftruncate", bx_ftruncate), SYM_AS("fcntl", bx_fcntl), SYM_AS("ioctl", bx_ioctl), SYM_AS("dup2", bx_dup2),
    SYM_AS("sendfile", bx_sendfile), SYM_AS("pwrite", bx_pwrite),
    SYM_AS("access", bx_access), SYM_AS("mkdir", bx_mkdir), SYM_AS("rmdir", bx_rmdir), SYM_AS("unlink", bx_unlink),
    SYM_AS("remove", bx_remove), SYM_AS("rename", bx_rename), SYM_AS("truncate", bx_truncate),
    SYM_AS("chmod", bx_chmod), SYM_AS("fchmod", bx_fchmod), SYM_AS("fchmodat", bx_fchmodat), SYM_AS("fchown", bx_fchown),
    SYM_AS("utimes", bx_utimes), SYM_AS("utimensat", bx_utimensat), SYM_AS("readlink", bx_readlink),
    SYM_AS("symlink", bx_symlink), SYM_AS("link", bx_link), SYM_AS("pathconf", bx_pathconf),
    SYM_AS("realpath", bx_realpath), SYM_AS("getcwd", bx_getcwd), SYM_AS("chdir", bx_chdir), SYM_AS("statfs", bx_statfs),
    SYM_AS("opendir", bx_opendir), SYM_AS("readdir", bx_readdir), SYM_AS("closedir", bx_closedir),
    SYM_AS("fts_open", bx_fts_open), SYM_AS("fts_read", bx_fts_read), SYM_AS("fts_close", bx_fts_close),
    SYM_AS("mmap", bx_mmap), SYM_AS("munmap", bx_munmap), SYM_AS("mremap", bx_mremap), SYM_AS("mprotect", bx_mprotect),
    SYM_AS("madvise", bx_madvise), SYM_AS("mlock", bx_mlock),
    SYM_END
};
