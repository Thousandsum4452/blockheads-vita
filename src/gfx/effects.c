// See effects.h. What has been done is written down in FOLDER/made.txt, a line before an effect is made and one after it. A line without its
// second half means that the app stopped there: that one is left alone from then on, so the start can fail over it only once.
#include "effects.h"
#include "lean.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../game/fast_png.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define MOST 128
#define NAME 48
#define LEAN_VERSION "1"                         // another number: they are made anew
static char g_name[MOST][NAME];
static int list(void) {                          // the names that have both halves
    const char *dir = GAME_PICTURES;
    char folder[200], name[200];
    size_t l = strlen(dir) - 1;
    if (l >= sizeof folder) return 0;
    memcpy(folder, dir, l); folder[l] = 0;
    VfsStat st;
    int n = 0;
    for (int at = 0; n < MOST && (at = vfs_child(folder, at, name, sizeof name, &st)) >= 0;) {
        size_t k = strlen(name);
        if (k < 5 || k - 4 >= NAME || strcmp(name + k - 4, ".vsh")) continue;
        char other[420];
        snprintf(other, sizeof other, "%s%.*s.fsh", dir, (int)(k - 4), name);
        if (!vfs_stat(other, &st)) continue;
        memcpy(g_name[n], name, k - 4); g_name[n++][k - 4] = 0;
    }
    return n;
}
char *effects_file(const char *name, const char *kind) {
    char path[300];
    snprintf(path, sizeof path, GAME_PICTURES "%s%s", name, kind);
    int fd = vfs_open(path);
    VfsStat st;
    char *s = fd >= 0 && vfs_fstat(fd, &st) && st.size < 1u << 20 ? malloc(st.size + 1) : NULL;
    uint32_t have = 0;
    for (int r = 1; s && have < st.size && r > 0; have += r > 0 ? (uint32_t)r : 0) r = vfs_read(fd, s + have, st.size - have);
    if (s && have < st.size) { free(s); s = NULL; }
    if (s) s[have] = 0;
    if (fd >= 0) vfs_close(fd);
    return s;
}
static bool note(const char *path, char what, const char *name) {          // on the card at once
    FILE *f = fopen(path, "ab");
    if (!f) return false;
    const bool ok = fprintf(f, "%c %s\n", what, name) > 0;
    return fclose(f) == 0 && ok;
}
// One effect, or our quicker version of it (lean.h), which has a line of its own: "Block~1". False: the memory card takes nothing.
// simple: its version without block detail (pairs.h), "Block~s1".
static bool prepare(const char *path, const char *name, int lean, bool simple, char *state, bool (*make)(const char *, const char *, const char *)) {
    char line[NAME + 8];
    snprintf(line, sizeof line, lean < 0 ? "%s" : simple ? "%s~s" LEAN_VERSION : "%s~" LEAN_VERSION, name);
    char *v = effects_file(name, ".vsh"), *p = effects_file(name, ".fsh");
    if (lean >= 0) {
        char *a = v ? (simple ? lean_simple : lean_text)(lean, v, false) : NULL, *b = p ? (simple ? lean_simple : lean_text)(lean, p, true) : NULL;
        free(v); free(p);
        v = a; p = b;
    }
    const bool can = note(path, '?', line);
    if (can) {
        const uint64_t t = plat_ms();
        const bool ok = v && p && make(name, v, p);
        const unsigned ms = (unsigned)(plat_ms() - t);
        if (!ok) LOGW("gl", "the effect %s cannot be made (%u ms)", line, ms); else LOGI("gl", "effect %s: %u ms", line, ms);
        note(path, *state = ok ? '+' : '-', line);
    }
    free(v); free(p);
    return can;
}
int effects_prepare(const char *folder, bool (*make)(const char *, const char *, const char *), void (*progress)(int, int)) {
    const int n = list();
    char path[300], line[100];
    char state[MOST] = "", quick[MOST] = "", plainer[MOST] = "";     // plainer: without block detail; '?' begun, '+' made, '-' cannot be made; quick: the same for our own version
    snprintf(path, sizeof path, "%s/plain.txt", folder);                   // a file of that name: all as the game has it, to compare
    FILE *f = fopen(path, "rb");
    const bool plain = f != NULL;
    if (f) { fclose(f); LOGI("gl", "plain.txt: the game's own effects only"); }
    snprintf(path, sizeof path, "%s/made.txt", folder);
    mkdir(folder, 0777);
    f = fopen(path, "rb");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[1] != ' ') continue;
        char *ours = strchr(line, '~');
        const bool s = ours && !strcmp(ours + 1, "s" LEAN_VERSION);
        if (ours) { *ours++ = 0; if (!s && strcmp(ours, LEAN_VERSION)) continue; }
        for (int i = 0; i < n; i++) if (!strcmp(line + 2, g_name[i])) (s ? plainer : ours ? quick : state)[i] = line[0];
    }
    if (f) fclose(f);
    int todo = 0, done = 0, used = 0;
    for (int i = 0; i < n; i++) {
        const int lean = plain ? -1 : lean_find(g_name[i]);
        if (lean < 0) quick[i] = plainer[i] = '-';
        else if (!lean_has_simple(lean)) plainer[i] = '-';
        todo += !plainer[i];
        todo += !quick[i] || (quick[i] != '+' && !state[i]);
        if ((lean >= 0 && quick[i] == '?') || (quick[i] != '+' && state[i] == '?')) LOGW("gl", "the app stopped while the effect %s was made: left alone", g_name[i]);
    }
    const uint64_t t0 = plat_ms();
    for (int i = 0; i < n; i++) {
        const int lean = quick[i] == '-' ? -1 : lean_find(g_name[i]);
        if (quick[i] != '+' && (!quick[i] || !state[i]) && progress) progress(done, todo);
        bool can = true, one = false;
        if (!quick[i]) { can = prepare(path, g_name[i], lean, false, &quick[i], make); one = true; }
        if (can && quick[i] != '+' && !state[i]) { can = prepare(path, g_name[i], -1, false, &state[i], make); one = true; }
        const int also = lean_find(g_name[i]);
        if (can && !plainer[i]) { if (progress) progress(done + one, todo); can = prepare(path, g_name[i], also, true, &plainer[i], make); done++; }
        if (!can) { LOGW("gl", "the memory card takes nothing: effects are made when they are needed"); break; }        // otherwise it would begin anew with every start
        if (quick[i] == '+') { lean_allow(lean); used++; }
        if (plainer[i] == '+') lean_allow_simple(also);
        done += one;
    }
    if (done) LOGI("gl", "%d prepared for %d effects in %u ms", done, n, (unsigned)(plat_ms() - t0));
    LOGI("gl", "%d of %d effects are our quicker versions", used, LEAN);
    return done;
}

void effects_text(const char *s, unsigned long picture) {
    static int n = -1;
    if (n < 0) n = getenv("BH_EFFECTS") ? list() : 0;
    if (!n) return;
    printf("BH_EFFECTS: picture %lu:", picture);
    int same = 0;
    for (int i = 0; i < n; i++) for (int k = 0; k < 2; k++) {              // some have the same text
        char *t = effects_file(g_name[i], k ? ".fsh" : ".vsh");
        if (t && !strcmp(t, s)) { same++; printf(" %s%s", g_name[i], k ? ".fsh" : ".vsh"); }
        free(t);
    }
    printf("%s\n", same ? "" : " A TEXT THAT IS IN NO FILE");
}
