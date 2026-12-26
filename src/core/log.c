#include "log.h"
#include "fmt.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <stdlib.h>

static FILE *g_file;
static int g_level = LOG_INFO;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_t0;
static uint64_t g_flushed;
// Lines are only put into memory here; somebody takes them to the card (log_flush), and whoever has something to say in the meantime does not wait for that.
#define ROOM 65536
static char g_text[2][ROOM];
static size_t g_used;                            // of the one that is being filled
static int g_fill;
static pthread_mutex_t g_card = PTHREAD_MUTEX_INITIALIZER;                 // taken before g_lock, never after it
static bool g_somebody;                          // another thread comes by every second
#define MOST (12u << 20)                         // bytes of one log: something gone wild must not fill the memory card
static size_t g_size;
static char g_last[200];                         // the message before, without its time
static unsigned g_same;                          // how often it has come again

void log_init(const char *path) {
    g_t0 = plat_ms();
    if (!path) return;
    // log.old.txt is the run before, log.old2.txt the one before that, and so on: a crash is still there after a few more starts.
    char from[512], to[512];
    const int stem = (int)(strlen(path) > 4 ? strlen(path) - 4 : strlen(path));
    snprintf(to, sizeof to, "%.*s.old%d.txt", stem, path, LOGS_KEPT);
    remove(to);
    for (int i = LOGS_KEPT - 1; i >= 0; i--) {
        if (i > 1) snprintf(from, sizeof from, "%.*s.old%d.txt", stem, path, i); else if (i) snprintf(from, sizeof from, "%.*s.old.txt", stem, path); else snprintf(from, sizeof from, "%s", path);
        rename(from, to);
        snprintf(to, sizeof to, "%s", from);
    }
    g_file = fopen(path, "w");
}

uint64_t log_began(void) { return g_t0; }       // for the bench
void log_close(void) {
    log_flush();
    pthread_mutex_lock(&g_lock);
    if (g_file) { fclose(g_file); g_file = NULL; }
    pthread_mutex_unlock(&g_lock);
}

void log_set_level(int level) { g_level = level; }
bool log_debug(void) { return g_level <= LOG_DEBUG; }

void log_somebody_flushes(void) { __atomic_store_n(&g_somebody, true, __ATOMIC_RELAXED); }
void log_flush(void) {
    int tries = 0;
    while (pthread_mutex_trylock(&g_card)) { if (++tries > 300) return; plat_sleep_ms(5); }                                               // the one who has it may be the one that crashed
    pthread_mutex_lock(&g_lock);
    const char *t = g_text[g_fill];
    const size_t n = g_used;
    FILE *f = g_file;
    if (f) { g_fill ^= 1; g_used = 0; }
    pthread_mutex_unlock(&g_lock);
    if (f && n) { fwrite(t, 1, n, f); fflush(f); }
    pthread_mutex_unlock(&g_card);
}

void log_vwrite(int level, const char *tag, const char *fmt, va_list ap) {
    if (level < g_level) return;
    static const char lv[] = "DIWE";
    char line[1200];
    uint64_t t = plat_ms() - g_t0;
    int n = snprintf(line, sizeof line, "%6llu.%03llu %c [%s] ", (unsigned long long)(t / 1000), (unsigned long long)(t % 1000),
                     lv[level & 3], tag ? tag : "-");
    if (n < 0) n = 0;
    char fixed[512];
    vsnprintf(line + n, sizeof line - (size_t)n, fmt_printf(fmt, fixed, sizeof fixed), ap);
    size_t len = strlen(line);
    while (len && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
    pthread_mutex_lock(&g_lock);
    if (!strncmp(line + n, g_last, sizeof g_last - 1)) {
        // The game may repeat a message for ever (an object that is asked something it does not know): the first 20, then 1 of 100000.
        if (++g_same > 20 && g_same % 100000) { pthread_mutex_unlock(&g_lock); return; }
        if (g_same > 20) level = LOG_ERROR;
        if (g_same > 20 && len + 60 < sizeof line) len += (size_t)snprintf(line + len, 60, "   (%u times: is the game stuck?)", g_same);
    } else {
        g_same = 0;
        snprintf(g_last, sizeof g_last, "%s", line + n);
    }
    bool now = false;
    if (g_file && g_size <= MOST) {
        if ((g_size += len + 1) > MOST) len = (size_t)snprintf(line, sizeof line, "(the log is full)");
        for (int tries = 0; g_used + len + 1 > ROOM && tries < 3; tries++) { pthread_mutex_unlock(&g_lock); log_flush(); pthread_mutex_lock(&g_lock); }
        if (g_used + len + 1 <= ROOM) { memcpy(g_text[g_fill] + g_used, line, len); g_text[g_fill][g_used + len] = '\n'; g_used += len + 1; }
        // Errors are written out at once. The rest by whoever comes by every second; until there is somebody, twice a second at most.
        now = level >= LOG_ERROR || g_used > ROOM * 3 / 4 || (!__atomic_load_n(&g_somebody, __ATOMIC_RELAXED) && t - g_flushed >= 500);
        if (now) g_flushed = t;
    }
    if (plat_is_bench() || !g_file) { fputs(line, stderr); fputc('\n', stderr); }
    pthread_mutex_unlock(&g_lock);
    if (now) log_flush();
}

void log_write(int level, const char *tag, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    log_vwrite(level, tag, fmt, ap);
    va_end(ap);
}
