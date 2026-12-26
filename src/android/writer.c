// See writer.h.
#include "writer.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FILES 800
#define MOST (12u << 20)                          // more than this waiting: the game waits for the card after all
typedef struct Job { struct Job *next; int fd; enum { WRITE, SYNC, SYNC_PATH } what; long at; size_t n; unsigned char bytes[]; } Job;    // SYNC_PATH: bytes is a path
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_more = PTHREAD_COND_INITIALIZER, g_less = PTHREAD_COND_INITIALIZER;
static Job *g_first, **g_last = &g_first;
static size_t g_waiting;                          // bytes in the list, with the job being done
static int g_jobs, g_running;                     // running: 0 not yet, 1 yes, -1 no thread (everything is written at once)
// The card refused something (it is full). The game's picture of the database is ahead of the card by then, so nothing more may be
// written: the card keeps the last complete save, and the game is told with its next write that it cannot save.
static int g_broken;
static bool g_late[FILES];
static long g_at[FILES];

static bool is_late_name(const char *p) { size_t n = p ? strlen(p) : 0; return n > 4 && !strcmp(p + n - 4, ".mdb"); }

static bool work(const Job *j) {
    if (j->what == WRITE) return file_pwrite(j->fd, j->bytes, j->n, j->at) == (int)j->n;
    if (j->what == SYNC) return fsync(j->fd) == 0;
    int fd = open((const char *)j->bytes, O_RDWR);                        // gone by now: nothing to do
    if (fd >= 0) { fsync(fd); close(fd); }
    return true;
}
static void *writer(void *unused) {
    plat_helper_thread("saving");
    pthread_mutex_lock(&g_m);
    for (;;) {
        while (!g_first) pthread_cond_wait(&g_more, &g_m);
        Job *j = g_first;
        pthread_mutex_unlock(&g_m);
        uint64_t t = plat_ms();
        bool ok = g_broken || work(j);
        unsigned ms = (unsigned)(plat_ms() - t);
        static unsigned slowest = 400;
        if (ms > slowest) { slowest = ms; LOGI("save", "the memory card took %u ms for one step (in the background)", ms); }
        pthread_mutex_lock(&g_m);
        if (!(g_first = j->next)) g_last = &g_first;
        g_waiting -= j->n;
        g_jobs--;
        if (!ok) { __atomic_store_n(&g_broken, 1, __ATOMIC_RELEASE); LOGE("save", "the memory card did not take %s: is it full? Nothing is saved from here on", j->what == SYNC ? "the end of a save" : "part of a save"); }
        free(j);
        pthread_cond_broadcast(&g_less);
    }
    return unused;
}
static bool started(void) {                       // with g_m held
    if (g_running) return g_running > 0;
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 128 * 1024);
    g_running = pthread_create(&t, &a, writer, NULL) == 0 ? 1 : -1;
    pthread_attr_destroy(&a);
    if (g_running > 0) pthread_detach(t); else LOGW("save", "no thread for saving: the game will wait for the card");
    return g_running > 0;
}
static bool add(int fd, int what, const void *p, size_t n, long at) {    // false: not taken, do it now
    Job *j = malloc(sizeof *j + n);
    if (j) { *j = (Job){ NULL, fd, what, at, n }; if (n) memcpy(j->bytes, p, n); }
    pthread_mutex_lock(&g_m);
    if (!j || !started()) { while (g_jobs) pthread_cond_wait(&g_less, &g_m); pthread_mutex_unlock(&g_m); free(j); return false; }
    while (g_jobs && g_waiting + n > MOST) pthread_cond_wait(&g_less, &g_m);
    *g_last = j;
    g_last = &j->next;
    g_waiting += n;
    g_jobs++;
    pthread_cond_signal(&g_more);
    pthread_mutex_unlock(&g_m);
    return true;
}

static unsigned g_count;
bool late_broken(void) { return __atomic_load_n(&g_broken, __ATOMIC_ACQUIRE); }
void late_opened(int fd, const char *path) { if (fd >= 0 && fd < FILES) { g_late[fd] = is_late_name(path); g_at[fd] = 0; } }
bool late_file(int fd) { return fd >= 0 && fd < FILES && g_late[fd]; }
int late_write(int fd, const void *p, size_t n, long at) {
    long to = at < 0 ? g_at[fd] : at;
    __atomic_fetch_add(&g_count, 2, __ATOMIC_ACQ_REL);
    if (late_broken()) return -1;
    if (n && !add(fd, WRITE, p, n, to) && file_pwrite(fd, p, n, to) != (int)n) return -1;
    if (at < 0) g_at[fd] = to + (long)n;
    return (int)n;
}
long late_position(int fd, long to) { if (to >= 0) g_at[fd] = to; return g_at[fd]; }
int late_sync(int fd) {
    if (late_broken()) return -1;
    return add(fd, SYNC, NULL, 0, 0) ? 0 : fsync(fd);
}
bool late_sync_path(const char *path) { return add(-1, SYNC_PATH, path, strlen(path) + 1, 0); }
void late_settle(void) {
    pthread_mutex_lock(&g_m);
    while (g_jobs) pthread_cond_wait(&g_less, &g_m);
    pthread_mutex_unlock(&g_m);
}
void late_settle_path(const char *p) { if (is_late_name(p)) late_settle(); }
void late_closed(int fd) { if (late_file(fd)) { late_settle(); g_late[fd] = false; } }
unsigned late_count(void) { return __atomic_load_n(&g_count, __ATOMIC_ACQUIRE) + (late_waiting() ? 1 : 0); }
unsigned late_waiting(void) { return (unsigned)__atomic_load_n(&g_waiting, __ATOMIC_RELAXED); }
