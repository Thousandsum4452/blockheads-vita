// See vfs.h. The APK is a zip: its central directory (at the end) lists every member; pictures and sounds are stored as
// they are, so reading them is a seek and a read. The few packed members in use are unpacked when opened.
#include "vfs.h"
#include "../../libs/libdeflate/libdeflate.h"
#include "../core/log.h"
#include "../core/waits.h"
#include "../platform/platform.h"
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>
#include "bionic.h"

typedef struct {
    const char *path;                            // the Android path, normalized
    uint32_t csize, size, header;                // header: where the member's local header starts in the APK
    uint32_t data;                               // where its bytes start (0: not looked up yet)
    int32_t mtime;
    uint8_t dir, packed, ahead;                  // ahead: vfs_ahead() is one of the users of mem
    uint16_t refs;                               // users of mem
    uint8_t *mem;                                // unpacked bytes while in use
} Entry;

static Entry *g_e;
static int g_n;
static int g_fd = -1;
static char g_apk[256];
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static struct { Entry *e; uint32_t pos; bool held; } g_open[VFS_FD_MAX];               // held: it is one of the users of mem

#define SYSTEM_DIR "/System"
static const struct { const char *zip, *path; } g_roots[] = { { "assets/", BIONIC_APK_PATH "/" }, { "com.apportable.system/", SYSTEM_DIR "/" } };

// System files the game likes to read, some of them for every picture: kept in memory.
#define NMEM 16
static Entry g_mem[NMEM];
static int g_nmem;
void vfs_add_memory(const char *path, const void *data, size_t n) {
    Entry *e = NULL;
    for (int i = 0; i < g_nmem; i++) if (!strcmp(g_mem[i].path, path)) return;
    if (g_nmem == NMEM) { LOGE("vfs", "no room for %s", path); return; }
    e = &g_mem[g_nmem++];
    *e = (Entry){ .path = strdup(path), .size = (uint32_t)n, .packed = 1, .data = 1, .refs = 1, .mtime = 1500000000, .mem = malloc(n ? n : 1) };
    memcpy(e->mem, data, n);
}
static Entry *find_mem(const char *norm) { for (int i = 0; i < g_nmem; i++) if (!strcmp(g_mem[i].path, norm)) return &g_mem[i]; return NULL; }

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

// Reads exactly n bytes at a place in the APK (call with g_m held: the position belongs to the descriptor).
static bool read_at(uint32_t at, void *buf, size_t n) {
    if (lseek(g_fd, (off_t)at, SEEK_SET) < 0) return false;
    for (size_t got = 0; got < n;) {
        ssize_t r = read(g_fd, (char *)buf + got, n - got);
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
}

static uint8_t *central_directory(uint32_t *count, uint32_t *bytes) {
    struct stat st;
    uint8_t tail[1024 + 22];
    if (fstat(g_fd, &st) != 0 || st.st_size < 1000) return NULL;
    size_t n = sizeof tail;
    if (!read_at((uint32_t)st.st_size - (uint32_t)n, tail, n)) return NULL;
    for (int i = (int)n - 22; i >= 0; i--) {
        if (le32(tail + i) != 0x06054b50) continue;
        uint32_t size = le32(tail + i + 12), at = le32(tail + i + 16);
        if ((uint64_t)at + size > (uint64_t)st.st_size || size > 4u << 20) return NULL;
        uint8_t *cd = malloc(size);
        if (cd && !read_at(at, cd, size)) { free(cd); return NULL; }
        *count = le16(tail + i + 10);
        *bytes = size;
        return cd;
    }
    return NULL;
}
// One central directory record; returns the next one, or NULL at the end or if it is damaged.
static const uint8_t *record(const uint8_t *p, const uint8_t *end, Entry *e, const char **name, uint32_t *name_len) {
    if (p + 46 > end || le32(p) != 0x02014b50) return NULL;
    uint32_t nl = le16(p + 28), xl = le16(p + 30), cl = le16(p + 32);
    if (p + 46 + nl + xl + cl > end) return NULL;
    memset(e, 0, sizeof *e);
    uint32_t method = le16(p + 10), t = le16(p + 12), d = le16(p + 14);
    e->packed = method == 8;
    e->csize = le32(p + 20);
    e->size = le32(p + 24);
    e->header = le32(p + 42);
    struct tm tm = { .tm_sec = (int)(t & 31) * 2, .tm_min = (int)(t >> 5 & 63), .tm_hour = (int)(t >> 11), .tm_mday = (int)(d & 31) ? (int)(d & 31) : 1,
                     .tm_mon = (int)(d >> 5 & 15) ? (int)(d >> 5 & 15) - 1 : 0, .tm_year = (int)(d >> 9) + 80 };
    e->mtime = (int32_t)mktime(&tm);
    *name = (const char *)p + 46;
    *name_len = method == 0 || method == 8 ? nl : 0;
    return p + 46 + nl + xl + cl;
}

static int by_path(const void *a, const void *b) { return strcmp(((const Entry *)a)->path, ((const Entry *)b)->path); }
static Entry *find(const char *norm) {
    Entry *m = find_mem(norm);
    if (m) return m;
    Entry key = { .path = norm };
    return g_n ? bsearch(&key, g_e, (size_t)g_n, sizeof *g_e, by_path) : NULL;
}

bool vfs_init(const char *apk) {
    if (g_fd >= 0) return true;
    snprintf(g_apk, sizeof g_apk, "%s", apk);
    g_fd = open(apk, O_RDONLY);
    if (g_fd < 0) { LOGE("vfs", "cannot open %s", apk); return false; }
    uint32_t count = 0, bytes = 0;
    pthread_mutex_lock(&g_m);
    uint8_t *cd = central_directory(&count, &bytes);
    pthread_mutex_unlock(&g_m);
    if (!cd) { LOGE("vfs", "%s is not a complete APK", apk); close(g_fd); g_fd = -1; return false; }

    // Names go into one block. Folders are not listed in an APK, so each file adds the folders above it.
    size_t cap_e = 2048, cap_s = 160 * 1024, used = 0;
    g_e = malloc(cap_e * sizeof *g_e);
    char *pool = malloc(cap_s);
    if (!g_e || !pool) { free(cd); return false; }
    const uint8_t *p = cd, *end = cd + bytes;
    Entry e;
    const char *name;
    uint32_t nl;
    for (uint32_t i = 0; i < count && (p = record(p, end, &e, &name, &nl)); i++) {
        for (size_t r = 0; r < sizeof g_roots / sizeof g_roots[0]; r++) {
            size_t zl = strlen(g_roots[r].zip);
            if (nl <= zl || memcmp(name, g_roots[r].zip, zl) || name[nl - 1] == '/') continue;
            char path[512];
            int len = snprintf(path, sizeof path, "%s%.*s", g_roots[r].path, (int)(nl - zl), name + zl);
            if (len <= 0 || len >= (int)sizeof path) continue;
            for (int cut = len; cut > 0;) {                    // the file, then its folders up to the root folder
                size_t floor = strlen(g_roots[r].path) - 1;
                if ((size_t)cut < floor) break;
                path[cut] = 0;
                bool dir = cut != len, known = false;
                if (dir) for (int k = g_n - 1; k >= 0 && !known; k--) known = g_e[k].dir && !strcmp(g_e[k].path, path);
                if (known) break;
                if ((size_t)g_n == cap_e || used + (size_t)cut + 1 > cap_s) { LOGE("vfs", "too many files in the APK"); free(cd); return false; }
                memcpy(pool + used, path, (size_t)cut + 1);
                Entry *n = &g_e[g_n++];
                *n = dir ? (Entry){ .dir = 1, .mtime = e.mtime } : e;
                n->path = pool + used;
                used += (size_t)cut + 1;
                while (cut > 0 && path[--cut] != '/') { }
            }
        }
    }
    free(cd);
    qsort(g_e, (size_t)g_n, sizeof *g_e, by_path);
    LOGI("vfs", "%d files and folders in the APK, %u KB for their names", g_n, (unsigned)((used + (size_t)g_n * sizeof *g_e) / 1024));
    return g_n > 0;
}

static bool under(const char *norm, const char *root) { size_t l = strlen(root); return !strncmp(norm, root, l) && (norm[l] == 0 || norm[l] == '/'); }
bool vfs_owns(const char *norm) { return norm && ((g_fd >= 0 && (under(norm, BIONIC_APK_PATH) || under(norm, SYSTEM_DIR))) || find_mem(norm)); }

static void to_stat(const Entry *e, VfsStat *st) {
    bool mem = e >= g_mem && e < g_mem + NMEM;
    *st = (VfsStat){ .dir = e->dir, .size = e->size, .id = mem ? 0x10000u + (uint32_t)(e - g_mem) : 0x20000u + (uint32_t)(e - g_e), .mtime = e->mtime };
}
bool vfs_stat(const char *norm, VfsStat *st) {
    const Entry *e = find(norm);
    if (e && st) to_stat(e, st);
    return e != NULL;
}
int vfs_child(const char *dir, int cursor, char *name, size_t n, VfsStat *st) {
    const Entry *d = find(dir);
    size_t l = strlen(dir);
    if (!d || !d->dir) return -1;
    if (cursor == 0) cursor = (int)(d - g_e) + 1;
    for (; cursor < g_n; cursor++) {             // sorted, but "dir-x" comes between "dir" and "dir/x"
        const char *p = g_e[cursor].path;
        if (strncmp(p, dir, l)) return -1;
        if (p[l] != '/' || strchr(p + l + 1, '/')) continue;
        snprintf(name, n, "%s", p + l + 1);
        to_stat(&g_e[cursor], st);
        return cursor + 1;
    }
    return -1;
}

// ---- open files ------------------------------------------------------------------------------------------
static bool locate(Entry *e) {                   // the local header repeats the name with its own lengths
    uint8_t h[30];
    if (e->data) return true;
    if (!read_at(e->header, h, sizeof h) || le32(h) != 0x04034b50) return false;
    e->data = e->header + 30 + le16(h + 26) + le16(h + 28);
    return true;
}
static bool unpack(const Entry *e, bool (*out)(void *, const uint8_t *, size_t), void *user, uint8_t *direct) {
    enum { IN = 64 * 1024, OUT = 128 * 1024 };
    uint8_t *in = malloc(IN), *buf = direct ? NULL : malloc(OUT);
    z_stream z;
    memset(&z, 0, sizeof z);
    bool ok = in && (direct || buf) && inflateInit2(&z, -15) == Z_OK;
    uint32_t at = e->data, left = e->csize;
    int r = Z_OK;
    if (ok) {
        if (direct) { z.next_out = direct; z.avail_out = e->size ? e->size : 1; }
        while (r != Z_STREAM_END) {
            if (!z.avail_in && left) {
                uint32_t n = left < IN ? left : IN;
                if (!read_at(at, in, n)) break;
                z.next_in = in; z.avail_in = n; at += n; left -= n;
            }
            if (!direct) { z.next_out = buf; z.avail_out = OUT; }
            r = inflate(&z, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END) break;
            if (!direct && OUT - z.avail_out && !out(user, buf, OUT - z.avail_out)) break;
            if (r == Z_OK && !z.avail_in && !left && (direct || z.avail_out)) break;   // cut short
        }
        ok = r == Z_STREAM_END && z.total_out == e->size;
        inflateEnd(&z);
    }
    free(in);
    free(buf);
    return ok;
}
static bool hold(Entry *e) {                     // unpacked bytes in memory, shared by everyone who has the file open
    if (!e->packed && !e->mem) return true;
    if (!e->mem) {
        uint8_t *m = memalign(4096, e->size ? e->size : 1);
        if (!m || !unpack(e, NULL, NULL, m)) { LOGE("vfs", "cannot unpack %s (%u bytes)", e->path, e->size); free(m); return false; }
        e->mem = m;
    }
    e->refs++;
    return true;
}
static void release(Entry *e) { if (e->mem && --e->refs == 0) { free(e->mem); e->mem = NULL; } }

void vfs_ahead(const char *norm) {
    enum { PIECE = 256 << 10 };
    pthread_mutex_lock(&g_m);
    Entry *e = find(norm);
    bool take = e && !e->dir && !e->packed && !e->mem && e->size && locate(e);
    pthread_mutex_unlock(&g_m);
    uint8_t *m = take ? malloc(e->size) : NULL;
    for (uint32_t at = 0; m && at < e->size; at += PIECE) {                // in pieces: others read as well
        pthread_mutex_lock(&g_m);
        bool ok = read_at(e->data + at, m + at, e->size - at < PIECE ? e->size - at : PIECE);
        pthread_mutex_unlock(&g_m);
        if (!ok) { free(m); m = NULL; }
    }
    if (!m) return;
    pthread_mutex_lock(&g_m);
    e->mem = m; e->refs = 1; e->ahead = 1;
    pthread_mutex_unlock(&g_m);
}
// One that is packed: read and unpacked beside everything else, and given up again when it is closed for the first time.
void vfs_ahead_once(const char *norm) {
    pthread_mutex_lock(&g_m);
    Entry *e = find(norm);
    const bool take = e && !e->dir && e->packed && !e->mem && e->size && e->csize && locate(e);
    pthread_mutex_unlock(&g_m);
    if (!take) return;
    int fd = -1;
    size_t got = 0;
    uint8_t *in = malloc(e->csize), *m = in ? memalign(4096, e->size) : NULL;
    struct libdeflate_decompressor *d = m ? libdeflate_alloc_decompressor() : NULL;
    const bool ok = d && vfs_raw(&fd, e->data, in, e->csize) && libdeflate_deflate_decompress(d, in, e->csize, m, e->size, &got) == LIBDEFLATE_SUCCESS && got == e->size;
    if (d) libdeflate_free_decompressor(d);
    if (fd >= 0) close(fd);
    free(in);
    pthread_mutex_lock(&g_m);
    if (ok && !e->mem) { e->mem = m; e->refs = 1; e->ahead = 2; m = NULL; }
    pthread_mutex_unlock(&g_m);
    free(m);
    LOGI("vfs", "%s: %s", norm, m || !ok ? "not read ahead" : "read ahead");
}
void vfs_ahead_end(void) {
    pthread_mutex_lock(&g_m);
    for (int i = 0; i < g_n; i++) if (g_e[i].ahead) { g_e[i].ahead = 0; release(&g_e[i]); }
    pthread_mutex_unlock(&g_m);
}

int vfs_open(const char *norm) {
    int fd = -1;
    pthread_mutex_lock(&g_m);
    Entry *e = find(norm);
    if (e && !e->dir) {
        int i = 0;
        while (i < VFS_FD_MAX && g_open[i].e) i++;
        if (i == VFS_FD_MAX) LOGE("vfs", "too many open files");
        else if (locate(e) && hold(e)) { g_open[i].e = e; g_open[i].pos = 0; g_open[i].held = e->mem != NULL; fd = VFS_FD_BASE + i; }
    }
    pthread_mutex_unlock(&g_m);
    return fd;
}
int vfs_close(int fd) {
    pthread_mutex_lock(&g_m);
    Entry *e = g_open[fd - VFS_FD_BASE].e;
    if (e) { if (g_open[fd - VFS_FD_BASE].held) release(e); if (e->ahead == 2) { e->ahead = 0; release(e); } g_open[fd - VFS_FD_BASE].e = NULL; }
    pthread_mutex_unlock(&g_m);
    return e ? 0 : -1;
}
static int read_locked(const Entry *e, uint32_t pos, void *buf, size_t n) {
    if (pos >= e->size) return 0;
    if (n > e->size - pos) n = e->size - pos;
    if (e->mem) memcpy(buf, e->mem + pos, n);
    else if (!read_at(e->data + pos, buf, n)) return -1;
    return (int)n;
}
int vfs_read(int fd, void *buf, size_t n) {
    int r = -1;
    const uint64_t t = plat_us();
    pthread_mutex_lock(&g_m);
    const Entry *e = g_open[fd - VFS_FD_BASE].e;
    if (e && (r = read_locked(e, g_open[fd - VFS_FD_BASE].pos, buf, n)) > 0) g_open[fd - VFS_FD_BASE].pos += (uint32_t)r;
    pthread_mutex_unlock(&g_m);
    waited(WAIT_FILES, t);
    return r;
}
int vfs_pread(int fd, void *buf, size_t n, long off) {
    const uint64_t t = plat_us();
    pthread_mutex_lock(&g_m);
    const Entry *e = g_open[fd - VFS_FD_BASE].e;
    int r = e && off >= 0 ? read_locked(e, (uint32_t)off, buf, n) : -1;
    pthread_mutex_unlock(&g_m);
    waited(WAIT_FILES, t);
    return r;
}
long vfs_lseek(int fd, long off, int whence) {
    long r = -1;
    pthread_mutex_lock(&g_m);
    const Entry *e = g_open[fd - VFS_FD_BASE].e;
    if (e) {
        long to = off + (whence == SEEK_CUR ? (long)g_open[fd - VFS_FD_BASE].pos : whence == SEEK_END ? (long)e->size : 0);
        if (to >= 0) { g_open[fd - VFS_FD_BASE].pos = (uint32_t)to; r = to; }
    }
    pthread_mutex_unlock(&g_m);
    return r;
}
bool vfs_fstat(int fd, VfsStat *st) {
    const Entry *e = g_open[fd - VFS_FD_BASE].e;
    if (e) to_stat(e, st);
    return e != NULL;
}
void *vfs_share(int fd) {
    void *p = NULL;
    pthread_mutex_lock(&g_m);
    Entry *e = g_open[fd - VFS_FD_BASE].e;
    if (e && e->mem && e->size >= 1u << 20) { e->refs++; p = e->mem; }
    pthread_mutex_unlock(&g_m);
    return p;
}
bool vfs_unshare(void *p) {
    bool found = false;
    pthread_mutex_lock(&g_m);
    for (int i = 0; i < g_n && !found; i++) if (g_e[i].mem == p) { release(&g_e[i]); found = true; }
    pthread_mutex_unlock(&g_m);
    return found;
}

// ---- setup -------------------------------------------------------------------------------------------------
static bool to_file(void *user, const uint8_t *b, size_t n) { return fwrite(b, 1, n, user) == n; }
bool vfs_extract(const char *member, const char *host) {
    uint32_t count = 0, bytes = 0, nl;
    bool ok = false;
    pthread_mutex_lock(&g_m);
    uint8_t *cd = g_fd >= 0 ? central_directory(&count, &bytes) : NULL;
    const uint8_t *p = cd;
    Entry e;
    const char *name;
    for (uint32_t i = 0; cd && i < count && (p = record(p, cd + bytes, &e, &name, &nl)); i++) {
        if (nl != strlen(member) || memcmp(name, member, nl)) continue;
        struct stat st;
        if (stat(host, &st) == 0 && (uint32_t)st.st_size == e.size) { ok = true; break; }
        char tmp[300];
        snprintf(tmp, sizeof tmp, "%s.part", host);
        FILE *f = fopen(tmp, "wb");
        if (!f) break;
        e.path = member;
        e.data = 0;
        ok = locate(&e);
        if (ok && e.packed) ok = unpack(&e, to_file, f, NULL);
        else if (ok) {
            char *b = malloc(65536);
            for (uint32_t at = 0; b && ok && at < e.size; at += 65536) { size_t n = e.size - at < 65536 ? e.size - at : 65536; ok = read_at(e.data + at, b, n) && fwrite(b, 1, n, f) == n; }
            ok = ok && b;
            free(b);
        }
        if (fclose(f) != 0) ok = false;
        remove(host);
        if (!ok || rename(tmp, host) != 0) { ok = false; remove(tmp); }
        break;
    }
    pthread_mutex_unlock(&g_m);
    free(cd);
    return ok;
}

int vfs_members(const char *const *names, int n, VfsMember *out) {
    uint32_t count = 0, bytes = 0;
    int found = 0;
    memset(out, 0, (size_t)n * sizeof *out);
    pthread_mutex_lock(&g_m);
    uint8_t *cd = g_fd >= 0 ? central_directory(&count, &bytes) : NULL;
    const uint8_t *p = cd, *end = cd + bytes;
    for (uint32_t i = 0; cd && i < count && p && found < n; i++) {
        Entry e;
        const char *name = NULL;
        uint32_t nl = 0;
        p = record(p, end, &e, &name, &nl);
        if (!p) break;
        for (int k = 0; k < n; k++) if (!out[k].size && nl == strlen(names[k]) && !memcmp(names[k], name, nl)) {
            uint8_t local[30];
            if (!read_at(e.header, local, 30) || le32(local) != 0x04034b50) break;
            out[k] = (VfsMember){ e.header + 30 + le16(local + 26) + le16(local + 28), e.csize, e.size, e.packed };
            found++;
        }
    }
    free(cd);
    pthread_mutex_unlock(&g_m);
    return found;
}
bool vfs_raw(int *fd, uint32_t at, void *buf, size_t n) {
    if (*fd < 0 && (*fd = open(g_apk, O_RDONLY)) < 0) return false;
    if (lseek(*fd, (off_t)at, SEEK_SET) < 0) return false;
    for (size_t got = 0; got < n;) { ssize_t r = read(*fd, (char *)buf + got, n - got); if (r <= 0) return false; got += (size_t)r; }
    return true;
}
