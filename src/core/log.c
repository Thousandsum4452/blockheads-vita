#include "log.h"
#include "fmt.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <string.h>
#include <pthread.h>

static FILE *g_file;
static int g_level = LOG_INFO;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_t0;
static uint64_t g_flushed;
#define MOST (12u << 20)                         // bytes of one log: something gone wild must not fill the memory card
static size_t g_size;
static char g_last[200];                         // the message before, without its time
static unsigned g_same;                          // how often it has come again

void log_init(const char *path) {
    g_t0 = plat_ms();
    if (!path) return;
    char old[512];
    snprintf(old, sizeof old, "%.*s.old.txt", (int)(strlen(path) > 4 ? strlen(path) - 4 : strlen(path)), path);
    remove(old);
    rename(path, old);
    g_file = fopen(path, "w");
}

uint64_t log_began(void) { return g_t0; }       // for the bench
void log_close(void) {
    pthread_mutex_lock(&g_lock);
    if (g_file) { fclose(g_file); g_file = NULL; }
    pthread_mutex_unlock(&g_lock);
}

void log_set_level(int level) { g_level = level; }
bool log_debug(void) { return g_level <= LOG_DEBUG; }

void log_flush(void) {
    pthread_mutex_lock(&g_lock);
    if (g_file) fflush(g_file);
    pthread_mutex_unlock(&g_lock);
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
    if (g_file && (g_size += len + 1) > MOST) { fputs("(the log is full)\n", g_file); fclose(g_file); g_file = NULL; pthread_mutex_unlock(&g_lock); return; }
    if (g_file) {
        fputs(line, g_file); fputc('\n', g_file);
        // Errors are written out at once, the rest twice a second at most: writing to the memory card stops the game for a
        // moment. The crash handler and the main loop write out what is left.
        if (level >= LOG_ERROR || t - g_flushed >= 500) { fflush(g_file); g_flushed = t; }
    }
    if (plat_is_bench() || !g_file) { fputs(line, stderr); fputc('\n', stderr); }
    pthread_mutex_unlock(&g_lock);
}

void log_write(int level, const char *tag, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    log_vwrite(level, tag, fmt, ap);
    va_end(ap);
}
