// See keep.h.
#include "keep.h"
#include "log.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Job { struct Job *next; char *path, *text; } Job;
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static Job *g_jobs;                              // the first one is the oldest
static bool g_running;

static void write_it(const Job *j) {
    char fresh[600];
    snprintf(fresh, sizeof fresh, "%s.new", j->path);
    FILE *f = fopen(fresh, "wb");
    bool ok = f && fputs(j->text, f) >= 0;
    if (f) ok = fclose(f) == 0 && ok;
    if (ok) { remove(j->path); ok = rename(fresh, j->path) == 0; }
    if (!ok) LOGW("files", "%s could not be written", j->path);
}
static void *writer(void *unused) {
    plat_helper_thread("small files");
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&g_m);
        Job *j = g_jobs;
        if (!j) { g_running = false; pthread_mutex_unlock(&g_m); return NULL; }
        g_jobs = j->next;
        pthread_mutex_unlock(&g_m);
        write_it(j);
        free(j->path); free(j->text); free(j);
    }
}
void keep_text(const char *path, const char *text) {
    char *copy = strdup(text);
    if (!copy) return;
    pthread_mutex_lock(&g_m);
    Job **at = &g_jobs;
    while (*at && strcmp((*at)->path, path)) at = &(*at)->next;
    if (*at) { free((*at)->text); (*at)->text = copy; pthread_mutex_unlock(&g_m); return; }                                              // not begun yet
    Job *j = calloc(1, sizeof *j);
    if (j) j->path = strdup(path);
    if (!j || !j->path) { free(j); free(copy); pthread_mutex_unlock(&g_m); return; }
    j->text = copy;
    *at = j;
    bool here = false;
    if (!g_running) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 65536);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        g_running = pthread_create(&t, &a, writer, NULL) == 0;
        pthread_attr_destroy(&a);
        if (!g_running) here = g_running = true;
    }
    pthread_mutex_unlock(&g_m);
    if (here) writer(NULL);                      // no thread to be had: then the old way
}
bool keep_wait(int ms) {
    for (;; ms -= 10) {
        pthread_mutex_lock(&g_m);
        const bool busy = g_running;
        pthread_mutex_unlock(&g_m);
        if (!busy) return true;
        if (ms <= 0) return false;
        plat_sleep_ms(10);
    }
}
