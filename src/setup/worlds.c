// See worlds.h. A world is a folder saves/<ID> with world_db/data.mdb (an LMDB database of the 32-bit kind) and the pictures of its map.
// Its name and its ID are in the property list "worldv2" in there. Nothing that exists is ever written over: a world whose ID is
// taken comes in as a second one with a new ID, and what has been added is moved to worlds/added.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE                              // memmem
#endif
#include "worlds.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#define MOST (120u << 20)                        // bytes of one database
#define ID 32
#define PATH 640
typedef struct { uint8_t *p; size_t n; } Data;
typedef struct { char id[ID + 1], name[64]; } World;

// Copies are made while the player is in the menu, on a thread of ours, and given up as soon as he goes on.
static pthread_mutex_t g_one = PTHREAD_MUTEX_INITIALIZER;             // copies, backups: one at a time
static bool (*g_stop)(void);
static bool g_gave_up;                           // stays true for the rest of this round: the menu is calm again a moment later, but the copy was left half done
static bool stopped(void) { if (g_stop && g_stop()) g_gave_up = true; return g_stop && g_gave_up; }
#define PIECE (256u << 10)
static bool exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
static bool is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static Data read_all(const char *path) {
    Data d = { NULL, 0 };
    struct stat st;
    // read() and write() in one go: fread() asks the card for a small piece at a time, which takes several times as long
    int f = stat(path, &st) == 0 && st.st_size > 0 && (size_t)st.st_size <= MOST ? open(path, O_RDONLY) : -1;
    if (f < 0) return d;
    d.p = malloc((size_t)st.st_size);
    ssize_t r = 1;
    while (d.p && d.n < (size_t)st.st_size && !stopped() && (r = read(f, d.p + d.n, (size_t)st.st_size - d.n < PIECE || !g_stop ? (size_t)st.st_size - d.n : PIECE)) > 0) d.n += (size_t)r;
    close(f);
    if (d.n < (size_t)st.st_size) { free(d.p); d.p = NULL; d.n = 0; }
    return d;
}
static bool write_all(const char *path, const void *p, size_t n) {
    int f = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (f < 0) return false;
    size_t done = 0;
    ssize_t r = 1;
    while (done < n && !stopped() && (r = write(f, (const char *)p + done, n - done < PIECE || !g_stop ? n - done : PIECE)) > 0) done += (size_t)r;
    bool ok = close(f) == 0 && done == n;
    if (!ok) unlink(path);
    return ok;
}
static void make_dirs(const char *path) {        // all of them on the way there
    char t[PATH];
    snprintf(t, sizeof t, "%s", path);
    for (char *s = strchr(t, '/'); s; s = strchr(s + 1, '/')) { *s = 0; if (t[0]) mkdir(t, 0777); *s = '/'; }
    mkdir(t, 0777);
}

// ---- reading a world's name and ID ---------------------------------------------------------------------------------
#define PAGE 4096u
static uint32_t u16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }
static uint64_t be(const uint8_t *p, unsigned n) { uint64_t v = 0; while (n--) v = v << 8 | *p++; return v; }
// Looks for a key in the tree of pages below "page"; with sub: for a named database, whose root page it returns in "size".
static const uint8_t *look_up(Data d, uint32_t page, const char *key, bool sub, size_t *size, int depth) {
    if (depth > 16 || ((uint64_t)page + 1) * PAGE > d.n) return NULL;             // an empty tree has page 0xffffffff
    const uint8_t *p = d.p + (size_t)page * PAGE;
    uint32_t flags = u16(p + 6), low = u16(p + 8);
    if (low < 12 || low > PAGE) return NULL;
    for (uint32_t i = 0; i < (low - 12) / 2; i++) {
        uint32_t at = u16(p + 12 + i * 2);
        if (at + 8 > PAGE) return NULL;
        const uint8_t *q = p + at;
        uint32_t a = u16(q), b = u16(q + 2), f = u16(q + 4), ks = u16(q + 6);
        if (flags & 1) {                         // a branch
            const uint8_t *r = look_up(d, a | b << 16, key, sub, size, depth + 1);
            if (r) return r;
            continue;
        }
        if (at + 8 + ks > PAGE || ks != strlen(key) || memcmp(q + 8, key, ks) || !(f & 2) != !sub) continue;
        size_t n = a | (size_t)b << 16;
        const uint8_t *v = q + 8 + ks;
        if (sub) { if (n < 28) return NULL; *size = u32(v + 24); return v; }
        if (f & 1) { uint64_t o = (uint64_t)u32(v) * PAGE + 12; if (o + n > d.n) return NULL; v = d.p + (size_t)o; }
        else if ((uint64_t)at + 8 + ks + n > PAGE) return NULL;
        *size = n;
        return v;
    }
    return NULL;
}
static bool letters(const uint8_t *p, size_t n, unsigned step, char *to, size_t size) {
    size_t k = 0;
    for (size_t i = 0; i < n && k + 1 < size; i++) { unsigned c = step == 1 ? p[i] : (unsigned)be(p + i * 2, 2); to[k++] = c >= 32 && c < 127 ? (char)c : '_'; }
    to[k] = 0;
    return k > 0;
}
static bool xml_text(const uint8_t *v, size_t n, const char *key, char *to, size_t size) {
    char want[40];
    int l = snprintf(want, sizeof want, "<key>%s</key>", key);
    const uint8_t *p = memmem(v, n, want, (size_t)l), *a = p ? memmem(p, n - (size_t)(p - v), "<string>", 8) : NULL, *e = a ? memmem(a, n - (size_t)(a - v), "</string>", 9) : NULL;
    return e && a - p < 60 && letters(a + 8, (size_t)(e - a - 8), 1, to, size);
}
static bool binary_text(const uint8_t *v, size_t n, const char *key, char *to, size_t size) {                      // "bplist00": the outermost dictionary
    if (n < 40) return false;
    const uint8_t *t = v + n - 32;
    unsigned os = t[6], rs = t[7];
    uint64_t count = be(t + 8, 8), top = be(t + 16, 8), table = be(t + 24, 8);
    if (!os || os > 8 || !rs || rs > 8 || count > n || top >= count || table > n || count * os > n - table) return false;
#define OBJECT(i) ((i) < count ? be(v + table + (i) * os, os) : n)
    uint64_t o = OBJECT(top);
    if (o > n || o + 12 > n || v[o] >> 4 != 0xd) return false;
    uint64_t many = v[o] & 15, at = o + 1;
    if (many == 15) { unsigned s = 1u << (v[at] & 15); if (s > 8) return false; many = be(v + at + 1, s); at += 1 + s; }
    if (many > n || at + many * 2 * rs > n) return false;
    for (uint64_t i = 0; i < many; i++) {
        for (int value = 0; value < 2; value++) {
            uint64_t s = OBJECT(be(v + at + (i + (value ? many : 0)) * rs, rs));
            if (s >= n || (v[s] >> 4 != 5 && v[s] >> 4 != 6)) break;
            unsigned step = v[s] >> 4 == 5 ? 1 : 2;
            uint64_t len = v[s++] & 15;
            if (len == 15) { unsigned w = s < n ? 1u << (v[s] & 15) : 9; if (w > 8 || s + 1 + w > n) break; len = be(v + s + 1, w); s += 1 + w; }
            if (len > n || s + len * step > n) break;
            if (value) return letters(v + s, len, step, to, size);
            if (step != 1 || len != strlen(key) || memcmp(v + s, key, len)) break;
        }
    }
    return false;
}
static bool look_into(Data d, World *w) {
    memset(w, 0, sizeof *w);
    if (d.n < 2 * PAGE) return false;
    const uint8_t *m = NULL;
    for (int i = 0; i < 2; i++) {                // the newer of its two heads
        const uint8_t *k = d.p + (size_t)i * PAGE + 12;
        if (u32(k) == 0xBEEFC0DEu && u32(k + 4) == 1 && (!m || u32(k + 76) > u32(m + 76))) m = k;
    }
    size_t root = 0, n = 0;
    if (!m || !look_up(d, u32(m + 16 + 28 + 24), "main", true, &root, 0)) return false;
    const uint8_t *v = look_up(d, (uint32_t)root, "worldv2", false, &n, 0);
    if (!v || n < 40) return false;
    bool (*text)(const uint8_t *, size_t, const char *, char *, size_t) = !memcmp(v, "bplist00", 8) ? binary_text : xml_text;
    if (!text(v, n, "saveID", w->id, sizeof w->id) || strlen(w->id) != ID || strspn(w->id, "0123456789abcdef") != ID) return false;
    if (!text(v, n, "worldName", w->name, sizeof w->name)) snprintf(w->name, sizeof w->name, "WORLD");
    return true;
}

// ---- adding a world ---------------------------------------------------------------------------------------------------
static char g_saves[PATH], g_fresh[PATH];        // the game's worlds; a folder beside them, where a new one is put together
static int g_added;
static SetupProgress g_progress;
static const char *maps_of(const char *id, char p[PATH]) { snprintf(p, PATH, "%s/app/maps/%s", plat_data_dir(), id); return p; }     // see bionic_common.c
static int the_ids(char ids[64][ID + 1]) {
    int n = 0;
    DIR *dir = opendir(g_saves);
    for (struct dirent *e; dir && n < 64 && (e = readdir(dir));) if (strlen(e->d_name) == ID && strspn(e->d_name, "0123456789abcdef") == ID) strcpy(ids[n++], e->d_name);
    if (dir) closedir(dir);
    return n;
}
static void where_saves_are(void) { snprintf(g_saves, sizeof g_saves, "%s/app/files/Library/Application Support/saves", plat_data_dir()); }
static bool add_world(Data d, char id[ID + 1]) {                          // its database into g_fresh; id: the one it gets
    World w;
    char p[PATH];
    if (!look_into(d, &w)) return false;
    strcpy(id, w.id);
    snprintf(p, sizeof p, "%s/%s", g_saves, w.id);
    for (int k = 0; k < 20 && exists(p); k++) {
        uint8_t r[ID / 2];
        plat_random(r, sizeof r);
        for (int i = 0; i < ID / 2; i++) snprintf(id + i * 2, 3, "%02x", r[i]);
        snprintf(p, sizeof p, "%s/%s", g_saves, id);
    }
    if (exists(p)) return false;
    if (strcmp(id, w.id)) for (uint8_t *s = d.p; (s = memmem(s, d.n - (size_t)(s - d.p), w.id, ID)); s += ID) memcpy(s, id, ID);
    char say[120];
    snprintf(say, sizeof say, "Adding the world %s", w.name);
    if (g_progress) g_progress(say, 0.5f);
    snprintf(p, sizeof p, "%s/map/default", g_fresh);
    make_dirs(p);
    snprintf(p, sizeof p, "%s/world_db", g_fresh);
    make_dirs(p);
    snprintf(p, sizeof p, "%s/world_db/data.mdb", g_fresh);
    bool ok = write_all(p, d.p, d.n);
    LOGI("worlds", "%s: %s (%s), %u KB%s", ok ? "added" : "could not be written", w.name, id, (unsigned)(d.n >> 10), strcmp(id, w.id) ? ", as a second one" : "");
    return ok;
}
static void clear_fresh(void) {                  // what an interrupted start may have left
    static const char *const subs[] = { "map/default", "world_db" };
    char p[PATH], q[PATH + 300];
    for (int i = 0; i < 2; i++) {
        snprintf(p, sizeof p, "%s/%s", g_fresh, subs[i]);
        DIR *dir = opendir(p);
        for (struct dirent *e; dir && (e = readdir(dir));) { snprintf(q, sizeof q, "%s/%s", p, e->d_name); if (!is_dir(q)) unlink(q); }
        if (dir) closedir(dir);
        rmdir(p);
    }
    snprintf(p, sizeof p, "%s/map", g_fresh);
    rmdir(p);
    rmdir(g_fresh);
}
static bool finish(const char *id) {
    char p[PATH];
    snprintf(p, sizeof p, "%s/%s", g_saves, id);
    if (rename(g_fresh, p) != 0) { LOGE("worlds", "the new world could not be put in its place"); clear_fresh(); return false; }
    g_added++;
    return true;
}
static bool map_name(const char *s) {            // "12_7.png": nothing else is taken from anywhere
    size_t a = strspn(s, "0123456789"), b = s[a] == '_' ? strspn(s + a + 1, "0123456789") : 0;
    return a && b && a < 8 && b < 8 && !strcmp(s + a + 1 + b, ".png");
}
static void copy_map(const char *from, const char *to) {
    char p[PATH + 300], q[PATH + 300];
    DIR *dir = opendir(from);
    for (struct dirent *e; dir && !stopped() && (e = readdir(dir));) {
        if (!map_name(e->d_name)) continue;
        snprintf(p, sizeof p, "%s/%s", from, e->d_name);
        snprintf(q, sizeof q, "%s/%s", to, e->d_name);
        Data d = read_all(p);
        if (d.p) write_all(q, d.p, d.n);
        free(d.p);
    }
    if (dir) closedir(dir);
}
static int from_zip(const char *path);
#define DEEP 10                                  // "Extract all" on a PC puts a folder around a folder; the saves folder of a phone is five deep itself
static int from_folder(const char *path, int depth) {                      // the worlds in there, at any depth that makes sense; zips, too
    char p[PATH + 300], q[PATH], id[ID + 1];
    int n = 0;
    snprintf(p, sizeof p, "%s/world_db/data.mdb", path);
    if (!exists(p)) snprintf(p, sizeof p, "%s/data.mdb", path);
    if (exists(p)) {
        Data d = read_all(p);
        if (d.p && add_world(d, id)) {
            snprintf(p, sizeof p, "%s/map/default", path);
            snprintf(q, sizeof q, "%s/map/default", g_fresh);
            copy_map(p, q);
            n = finish(id);
        } else clear_fresh();
        free(d.p);
        return n;
    }
    DIR *dir = depth < DEEP ? opendir(path) : NULL;
    for (struct dirent *e; dir && (e = readdir(dir));) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        const size_t l = strlen(e->d_name);
        if (strlen(p) >= PATH - 40) continue;
        if (is_dir(p)) n += from_folder(p, depth + 1);
        else if (depth < DEEP - 1 && l > 4 && !strcasecmp(e->d_name + l - 4, ".zip")) n += from_zip(p);
    }
    if (dir) closedir(dir);
    return n;
}

// ---- zip files ----------------------------------------------------------------------------------------------------------
typedef struct { uint32_t how, packed, size, at; char name[300]; } Entry;
static int entries(FILE *f, Entry **out) {
    uint8_t tail[1024 + 22], h[46];
    *out = NULL;
    if (fseek(f, 0, SEEK_END)) return 0;
    long all = ftell(f), n = all < (long)sizeof tail ? all : (long)sizeof tail;
    if (n < 22 || fseek(f, all - n, SEEK_SET) || fread(tail, 1, (size_t)n, f) != (size_t)n) return 0;
    long e = n - 22;
    while (e >= 0 && u32(tail + e) != 0x06054b50u) e--;
    if (e < 0) return 0;
    uint32_t count = u16(tail + e + 10), at = u32(tail + e + 16), k = 0;
    Entry *l = count ? calloc(count, sizeof *l) : NULL;
    for (uint32_t i = 0; l && i < count; i++) {
        if (fseek(f, (long)at, SEEK_SET) || fread(h, 1, 46, f) != 46 || u32(h) != 0x02014b50u) break;
        uint32_t name = u16(h + 28);
        if (name < sizeof l->name && fread(l[k].name, 1, name, f) == name) {
            l[k].name[name] = 0;
            for (char *s = l[k].name; *s; s++) if (*s == '\\') *s = '/';
            l[k].how = u16(h + 10); l[k].packed = u32(h + 20); l[k].size = u32(h + 24); l[k].at = u32(h + 42);
            k++;
        }
        at += 46 + name + u16(h + 30) + u16(h + 32);
    }
    *out = l;
    return (int)k;
}
static Data unpack(FILE *f, const Entry *e) {
    Data d = { NULL, 0 };
    uint8_t h[30];
    if (!e->size || e->size > MOST || e->packed > MOST || (e->how != 0 && e->how != 8)) return d;
    if (fseek(f, (long)e->at, SEEK_SET) || fread(h, 1, 30, f) != 30 || u32(h) != 0x04034b50u || fseek(f, (long)(u16(h + 26) + u16(h + 28)), SEEK_CUR)) return d;
    d.p = malloc(e->size);
    if (!d.p) return d;
    if (e->how == 0) { if (e->packed == e->size && fread(d.p, 1, e->size, f) == e->size) d.n = e->size; }
    else {
        static uint8_t in[32768];
        z_stream z;
        memset(&z, 0, sizeof z);
        int r = inflateInit2(&z, -15);
        uint32_t left = e->packed;
        z.next_out = d.p; z.avail_out = e->size;
        while (r == Z_OK && (left || z.avail_in)) {
            if (!z.avail_in) { size_t k = fread(in, 1, left < sizeof in ? left : sizeof in, f); if (!k) break; left -= (uint32_t)k; z.next_in = in; z.avail_in = (uInt)k; }
            r = inflate(&z, Z_NO_FLUSH);
        }
        inflateEnd(&z);
        if (r == Z_STREAM_END && z.total_out == e->size) d.n = e->size;
    }
    if (!d.n) { free(d.p); d.p = NULL; }
    return d;
}
static int from_zip(const char *path) {
    FILE *f = fopen(path, "rb");
    Entry *l;
    int n = f ? entries(f, &l) : 0, went = 0;
    for (int i = 0; i < n; i++) {
        const char *cut = strstr(l[i].name, "world_db/data.mdb");
        if (!cut || cut[17] || (cut > l[i].name && cut[-1] != '/')) continue;
        size_t front = (size_t)(cut - l[i].name);
        char id[ID + 1], p[PATH];
        Data d = unpack(f, &l[i]);
        bool ok = d.p && add_world(d, id);
        free(d.p);
        if (!ok) { clear_fresh(); continue; }
        for (int k = 0; k < n; k++) {
            if (strncmp(l[k].name, l[i].name, front) || strncmp(l[k].name + front, "map/default/", 12) || !map_name(l[k].name + front + 12)) continue;
            Data m = unpack(f, &l[k]);
            snprintf(p, sizeof p, "%s/map/default/%s", g_fresh, l[k].name + front + 12);
            if (m.p) write_all(p, m.p, m.n);
            free(m.p);
        }
        went += finish(id);
    }
    if (n > 0) free(l);
    if (f) fclose(f);
    return went;
}

// ---- copies of the player's worlds -----------------------------------------------------------------------------------------
static bool copy_out(const char *worlds, const char *id, unsigned (*writes)(void)) {                          // false: not now
    char from[PATH], to[PATH], p[PATH + 40], stamp[96], old[96] = "", folder[48];
    struct stat st;
    snprintf(p, sizeof p, "%s/%s/world_db/data.mdb", g_saves, id);
    if (stat(p, &st) != 0) return true;
    const unsigned before = writes ? writes() : 0;
    if (before & 1) return false;                // the last save is still on its way to the card
    // Which copy is it? copied.txt in it says of which world, and of which state.
    int l = snprintf(stamp, sizeof stamp, "%s %ld %ld", id, (long)st.st_size, (long)st.st_mtime);
    Data d = read_all(p);
    World w;
    if (stopped() || (writes && writes() != before)) { free(d.p); return false; }                 // the game has saved meanwhile: half old, half new
    if (!d.p || !look_into(d, &w)) { free(d.p); return true; }
    int k = 0;
    for (const char *s = w.name; *s && k < 40; s++, k++) folder[k] = (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || (*s == ' ' && k) ? *s : '_';
    while (k && folder[k - 1] == ' ') k--;
    folder[k] = 0;
    for (int i = 1; i < 50; i++) {
        if (i == 1) snprintf(to, sizeof to, "%s/copies/%s", worlds, folder); else snprintf(to, sizeof to, "%s/copies/%s %d", worlds, folder, i);
        snprintf(p, sizeof p, "%s/copied.txt", to);
        Data o = read_all(p);
        snprintf(old, sizeof old, "%.*s", (int)(o.n < 95 ? o.n : 95), o.p ? (const char *)o.p : "");
        free(o.p);
        if (!old[0] || !strncmp(old, id, ID)) break;
    }
    if (!strncmp(old, stamp, (size_t)l)) { free(d.p); return true; }
    snprintf(p, sizeof p, "%s/world_db", to);
    make_dirs(p);
    snprintf(p, sizeof p, "%s/world_db/data.new", to);
    bool ok = write_all(p, d.p, d.n);            // the old copy stays until the new one is complete
    snprintf(from, sizeof from, "%s/world_db/data.mdb", to);
    if (ok) { unlink(from); ok = rename(p, from) == 0; }
    free(d.p);
    if (ok) {
        snprintf(p, sizeof p, "%s/map/default", to);
        make_dirs(p);
        copy_map(maps_of(id, from), p);
        snprintf(p, sizeof p, "%s/copied.txt", to);
        ok = !stopped() && write_all(p, stamp, (size_t)l);
    }
    if (stopped()) return false;                 // without its stamp it is made again
    LOGI("worlds", "%s of %s in %s", ok ? "a fresh copy" : "no copy could be made", w.name, to);
    return true;
}
bool worlds_copies(bool (*stop)(void), unsigned (*writes)(void)) {
    char ids[64][ID + 1], worlds[PATH];
    uint64_t total, avail, t = plat_ms();
    where_saves_are();
    snprintf(worlds, sizeof worlds, "%s/worlds", plat_data_dir());
    if (plat_disk_space(plat_data_dir(), &total, &avail) && avail < (150u << 20)) return true;
    pthread_mutex_lock(&g_one);
    g_stop = stop;
    g_gave_up = false;
    bool all = true;
    for (int i = 0, n = the_ids(ids); i < n && all; i++) all = copy_out(worlds, ids[i], writes);
    g_stop = NULL;
    pthread_mutex_unlock(&g_one);
    LOGI("worlds", "copies: %s, %u ms", all ? "all up to date" : "put off", (unsigned)(plat_ms() - t));
    return all;
}

// ---- backups: made when the player asks for one, and never touched again ------------------------------------------------------
// <data folder>/backups/<NAME> <date and time>, with the world as in a folder of the game's own, and backup.txt: the world's ID, its
// name, seconds since 1970, "creative" or "ordinary", and why it was made, when not by hand.
static void clean_name(const char *name, char *to, size_t size) {
    size_t k = 0;
    for (const char *s = name; *s && k + 1 < size && k < 40; s++) {
        const bool fine = (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || (*s == ' ' && k);
        to[k++] = fine ? *s : '_';
    }
    while (k && to[k - 1] == ' ') k--;
    to[k] = 0;
}
static bool backup_of(const char *folder, Backup *b) {
    char p[PATH], *line[5] = { "", "", "", "", "" };
    struct stat st;
    memset(b, 0, sizeof *b);
    if (strlen(folder) >= sizeof b->folder) return false;
    strcpy(b->folder, folder);
    snprintf(p, sizeof p, "%s/backups/%s/backup.txt", plat_data_dir(), folder);
    Data d = read_all(p);
    if (!d.p || d.n > 400) { free(d.p); return false; }
    char t[404];
    memcpy(t, d.p, d.n); t[d.n] = 0;
    free(d.p);
    int n = 0;
    char *rest;
    for (char *s = strtok_r(t, "\r\n", &rest); s && n < 5; s = strtok_r(NULL, "\r\n", &rest)) line[n++] = s;
    if (n < 3 || strspn(line[0], "0123456789abcdef") != ID) return false;
    memcpy(b->id, line[0], ID);
    snprintf(b->name, sizeof b->name, "%s", line[1]);
    b->when = strtoll(line[2], NULL, 10);
    b->creative = !strcmp(line[3], "creative");
    snprintf(b->why, sizeof b->why, "%s", line[4]);
    snprintf(p, sizeof p, "%s/backups/%s/world_db/data.mdb", plat_data_dir(), folder);
    if (stat(p, &st) != 0) return false;
    b->kb = (unsigned)(st.st_size >> 10);
    return true;
}
int worlds_backups(const char *id, Backup *to, int most) {
    char p[PATH];
    int n = 0;
    snprintf(p, sizeof p, "%s/backups", plat_data_dir());
    DIR *dir = opendir(p);
    for (struct dirent *e; dir && (e = readdir(dir));) {
        Backup b;
        if (e->d_name[0] == '.' || !backup_of(e->d_name, &b)) continue;
        int at = n;                              // this world's first, and of those the newest
        while (at > 0) { const Backup *o = &to[at - 1]; const bool mine = !strcmp(b.id, id), its = !strcmp(o->id, id); if (mine != its ? !mine : b.when <= o->when) break; at--; }
        if (at >= most) continue;
        if (n == most) n--;
        memmove(to + at + 1, to + at, (size_t)(n - at) * sizeof *to);
        to[at] = b;
        n++;
    }
    if (dir) closedir(dir);
    return n;
}
static void empty_out(const char *path) {        // a folder of ours that is not complete, or that the player wants gone
    static const char *const subs[] = { "map/default", "world_db", "" };
    char p[PATH], q[PATH + 300];
    for (int i = 0; i < 3; i++) {
        snprintf(p, sizeof p, "%s%s%s", path, subs[i][0] ? "/" : "", subs[i]);
        DIR *dir = opendir(p);
        for (struct dirent *e; dir && (e = readdir(dir));) { snprintf(q, sizeof q, "%s/%s", p, e->d_name); if (!is_dir(q)) unlink(q); }
        if (dir) closedir(dir);
        if (!i) { rmdir(p); snprintf(p, sizeof p, "%s/map", path); }
        rmdir(p);
    }
}
BackupResult worlds_backup(const char *id, bool creative, const char *why, unsigned (*writes)(void)) {
    char p[PATH + 40], to[PATH], name[48], note[200];
    uint64_t total, avail;
    struct tm at;
    World w;
    Data d = { NULL, 0 };
    BackupResult r = BACKUP_FAILED;
    if (strlen(id) != ID) return r;
    if (plat_disk_space(plat_data_dir(), &total, &avail) && avail < (100u << 20)) return BACKUP_FULL;
    pthread_mutex_lock(&g_one);
    where_saves_are();
    snprintf(p, sizeof p, "%s/%s/world_db/data.mdb", g_saves, id);
    for (int i = 0; i < 100 && !d.p; i++) {      // whole, and not while the game writes to it
        const unsigned before = writes ? writes() : 0;
        if (!(before & 1)) d = read_all(p);
        if (d.p && writes && writes() != before) { free(d.p); d = (Data){ NULL, 0 }; }
        if (!d.p) { if (!exists(p)) break; plat_sleep_ms(100); }
    }
    if (d.p && look_into(d, &w)) {
        const int64_t now = plat_realtime_us() / 1000000;
        const time_t here = (time_t)(now + plat_utc_offset_s());
        gmtime_r(&here, &at);
        clean_name(w.name, name, sizeof name);
        for (int k = 0; k < 20; k++) {           // two in one minute get a number
            int l = snprintf(to, sizeof to, "%s/backups/%s %04d-%02d-%02d %02d.%02d", plat_data_dir(), name, at.tm_year + 1900, at.tm_mon + 1, at.tm_mday, at.tm_hour, at.tm_min);
            if (k) snprintf(to + l, sizeof to - (size_t)l, " (%d)", k + 1);
            if (!exists(to)) break;
        }
        snprintf(p, sizeof p, "%s/world_db", to); make_dirs(p);
        snprintf(p, sizeof p, "%s/map/default", to); make_dirs(p);
        snprintf(p, sizeof p, "%s/world_db/data.mdb", to);
        bool ok = write_all(p, d.p, d.n);
        if (ok) {
            char from[PATH];
            snprintf(p, sizeof p, "%s/map/default", to);
            copy_map(maps_of(id, from), p);
            snprintf(p, sizeof p, "%s/backup.txt", to);                    // last: without it the folder is no backup
            ok = write_all(p, note, (size_t)snprintf(note, sizeof note, "%s\r\n%s\r\n%lld\r\n%s\r\n%s\r\n", id, w.name, (long long)now, creative ? "creative" : "ordinary", why ? why : ""));
        }
        if (!ok) empty_out(to);
        r = ok ? BACKUP_OK : BACKUP_FAILED;
        LOGI("worlds", "%s of %s, %u KB", ok ? "a backup" : "no backup could be made", w.name, (unsigned)(d.n >> 10));
    } else LOGW("worlds", "no backup: the world could not be read");
    free(d.p);
    pthread_mutex_unlock(&g_one);
    return r;
}
BackupResult worlds_put_back(const char *folder, char id[ID + 1]) {
    char p[PATH], before[64][ID + 1], after[64][ID + 1];
    uint64_t total, avail;
    if (plat_disk_space(plat_data_dir(), &total, &avail) && avail < (100u << 20)) return BACKUP_FULL;
    pthread_mutex_lock(&g_one);
    where_saves_are();
    snprintf(g_fresh, sizeof g_fresh, "%s/app/files/Library/Application Support/new-world", plat_data_dir());
    g_progress = NULL;
    make_dirs(g_saves);
    clear_fresh();
    const int was = the_ids(before);
    snprintf(p, sizeof p, "%s/backups/%s", plat_data_dir(), folder);
    const bool ok = from_folder(p, DEEP - 1) == 1;                          // that folder only
    id[0] = 0;
    for (int i = 0, n = ok ? the_ids(after) : 0; i < n; i++) { bool old = false; for (int k = 0; k < was && !old; k++) old = !strcmp(before[k], after[i]); if (!old) strcpy(id, after[i]); }
    if (id[0]) {                                 // the pictures of its map belong in app/maps
        char from[PATH];
        snprintf(from, sizeof from, "%s/%s/map/default", g_saves, id);
        if (!exists(maps_of(id, p)) && rename(from, p) == 0) mkdir(from, 0777);
    }
    pthread_mutex_unlock(&g_one);
    LOGI("worlds", "%s: %s", folder, id[0] ? "put back" : "could not be put back");
    return id[0] ? BACKUP_OK : BACKUP_FAILED;
}
// The new database is written beside the old one, and then they change places. Whatever stops in between is put right at the next start.
static void put_right(const char *id) {
    char now[PATH], old[PATH], fresh[PATH];
    snprintf(now, sizeof now, "%s/%s/world_db/data.mdb", g_saves, id);
    snprintf(old, sizeof old, "%s/%s/world_db/data.old", g_saves, id);
    snprintf(fresh, sizeof fresh, "%s/%s/world_db/data.new", g_saves, id);
    if (exists(old) && !exists(now) && rename(old, now) == 0) LOGW("worlds", "%s: going back to a backup was not finished, so it is as it was", id);
    if (exists(now)) { unlink(old); unlink(fresh); }
}
BackupResult worlds_go_back(const char *folder, const char *id, unsigned (*writes)(void)) {
    char now[PATH], old[PATH], fresh[PATH], from[PATH], to[PATH];
    Backup b;
    World w;
    uint64_t total, avail;
    if (!folder[0] || strchr(folder, '/') || !backup_of(folder, &b) || strcmp(b.id, id)) return BACKUP_FAILED;
    for (int i = 0; writes && writes() & 1; i++) { if (i == 200) return BACKUP_FAILED; plat_sleep_ms(50); }                       // the last save of a world is still on its way to the card
    if (plat_disk_space(plat_data_dir(), &total, &avail) && avail < (100u << 20)) return BACKUP_FULL;
    pthread_mutex_lock(&g_one);
    where_saves_are();
    snprintf(from, sizeof from, "%s/backups/%s/world_db/data.mdb", plat_data_dir(), folder);
    snprintf(now, sizeof now, "%s/%s/world_db/data.mdb", g_saves, id);
    snprintf(old, sizeof old, "%s/%s/world_db/data.old", g_saves, id);
    snprintf(fresh, sizeof fresh, "%s/%s/world_db/data.new", g_saves, id);
    Data d = read_all(from);
    bool ok = d.p && look_into(d, &w) && !strcmp(w.id, id) && exists(now);
    if (ok) { unlink(fresh); ok = write_all(fresh, d.p, d.n); }
    free(d.p);
    if (ok) { d = read_all(fresh); ok = d.p && look_into(d, &w); free(d.p); }                    // it can be read again
    if (ok) {
        unlink(old);
        ok = rename(now, old) == 0;
        if (ok && rename(fresh, now) != 0) { rename(old, now); ok = false; }
    }
    if (ok) {
        unlink(old);
        maps_of(id, to);                         // and the pictures of its map
        DIR *dir = opendir(to);
        for (struct dirent *e; dir && (e = readdir(dir));) if (map_name(e->d_name)) { char q[PATH + 300]; snprintf(q, sizeof q, "%s/%s", to, e->d_name); unlink(q); }
        if (dir) closedir(dir);
        make_dirs(to);
        snprintf(from, sizeof from, "%s/backups/%s/map/default", plat_data_dir(), folder);
        g_stop = NULL;
        copy_map(from, to);
    } else unlink(fresh);
    pthread_mutex_unlock(&g_one);
    LOGI("worlds", "%s: %s", folder, ok ? "the world is as it was then" : "could not go back to it; the world is as it was");
    return ok ? BACKUP_OK : BACKUP_FAILED;
}
void worlds_backup_remove(const char *folder) {
    char p[PATH];
    Backup b;
    if (!folder[0] || strchr(folder, '/') || !backup_of(folder, &b)) return;                    // only what is one of ours
    pthread_mutex_lock(&g_one);
    snprintf(p, sizeof p, "%s/backups/%s", plat_data_dir(), folder);
    empty_out(p);
    pthread_mutex_unlock(&g_one);
    LOGI("worlds", "the backup %s is removed", folder);
}

void worlds_maps(void) {
    char ids[64][ID + 1], from[PATH], to[PATH];
    where_saves_are();
    int n = the_ids(ids), moved = 0;
    snprintf(to, sizeof to, "%s/app/maps", plat_data_dir());
    mkdir(to, 0777);
    for (int i = 0; i < n; i++) {
        put_right(ids[i]);
        if (exists(maps_of(ids[i], to))) continue;
        snprintf(from, sizeof from, "%s/%s/map/default", g_saves, ids[i]);
        if (is_dir(from) && rename(from, to) == 0) { mkdir(from, 0777); moved++; }
    }
    if (moved) LOGI("worlds", "the maps of %d worlds have moved to app/maps", moved);
}

static int contents(const char *path, char *to, size_t n) {               // how much is in a folder, and the first names of it, for the log
    int things = 0;
    DIR *dir = opendir(path);
    for (struct dirent *e; dir && (e = readdir(dir));) {
        if (e->d_name[0] == '.') continue;
        const size_t l = strlen(to);
        if (things++ < 6 && l + 40 < n) snprintf(to + l, n - l, "%s%.32s", l ? ", " : "", e->d_name);
    }
    if (dir) closedir(dir);
    return things;
}
void worlds_run(SetupProgress progress) {
    static const char readme[] = "Worlds for Blockheads Vita\r\n\r\n"
        "ADD A WORLD: put its folder, or a zip of it, right here (next to this text). It is added at the next start of the game,\r\n"
        "and then moved to the folder \"added\". A world you already have comes in as a second one; nothing is written over.\r\n\r\n"
        "YOUR OWN WORLDS: the folder \"copies\" has a copy of each one under its name, kept up to date while you are in the menu.\r\n"
        "To give one to a friend, or to go back to it later: copy its folder. He puts it in his worlds folder.\r\n\r\n"
        "BACKUPS: what you make with the BACKUP button in the game is in the folder \"backups\", next to the folder worlds.\r\n";
    char worlds[PATH], p[PATH + 300], q[PATH + 300], names[32][256];
    int n = 0;
    uint64_t t = plat_ms(), total, avail;
    g_progress = progress;
    g_added = 0;
    snprintf(worlds, sizeof worlds, "%s/worlds", plat_data_dir());
    where_saves_are();
    snprintf(g_fresh, sizeof g_fresh, "%s/app/files/Library/Application Support/new-world", plat_data_dir());
    snprintf(p, sizeof p, "%s/added", worlds);
    make_dirs(p);
    snprintf(p, sizeof p, "%s/READ ME.txt", worlds);
    struct stat st;
    if (stat(p, &st) != 0 || (size_t)st.st_size != sizeof readme - 1) write_all(p, readme, sizeof readme - 1);
    bool room = !plat_disk_space(plat_data_dir(), &total, &avail) || avail > (150u << 20);

    // what is new; the list first, because the folder changes meanwhile
    DIR *dir = opendir(worlds);
    for (struct dirent *e; dir && n < 32 && (e = readdir(dir));)
        if (e->d_name[0] != '.' && strcmp(e->d_name, "added") && strcmp(e->d_name, "copies") && strcmp(e->d_name, "READ ME.txt")) snprintf(names[n++], sizeof names[0], "%s", e->d_name);
    if (dir) closedir(dir);
    if (n) { make_dirs(g_saves); clear_fresh(); }
    for (int i = 0; i < n; i++) {
        size_t l = strlen(names[i]);
        snprintf(p, sizeof p, "%s/%s", worlds, names[i]);
        if (!room) { LOGW("worlds", "%s: not added, the memory card is nearly full", names[i]); continue; }
        bool zip = l > 4 && !strcasecmp(names[i] + l - 4, ".zip");
        if (!zip && !is_dir(p)) { LOGW("worlds", "%s: neither a folder nor a zip", names[i]); continue; }
        for (int m = 0; m < 100; m++) {
            if (m) snprintf(q, sizeof q, "%s/added/%d %s", worlds, m + 1, names[i]); else snprintf(q, sizeof q, "%s/added/%s", worlds, names[i]);
            if (!exists(q)) break;
        }
        // Moved first: one that cannot be moved would come in again at every start.
        if (rename(p, q) != 0) { LOGW("worlds", "%s could not be moved to added, so it is left alone", names[i]); continue; }
        if (!(zip ? from_zip(q) : from_folder(q, 0))) {
            char what[200] = "";
            const int things = zip ? 0 : contents(q, what, sizeof what);
            LOGW("worlds", "%s: no world found in it%s%s", names[i], zip ? "" : things ? "; in it: " : "; it is empty", what);
            if (zip || things) rename(q, p);     // an empty folder stays in "added": looking at it at every start is of no use
        }
    }

    char ids[64][ID + 1];
    worlds_maps();
    LOGI("worlds", "%d added, %d here, %u ms", g_added, the_ids(ids), (unsigned)(plat_ms() - t));
}
