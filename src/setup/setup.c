#include "setup.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../game/game.h"
#include "../platform/platform.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

// The one version this port knows (its fixes are for places in this file): 1.7.6, 31 July 2019.
#define GAME_VERSION "1.7.6"
#define LIB_APPLICATION_SIZE 17174960
#define LIBS_SIZE (49 * 1024 * 1024)

static long file_size(const char *path) { struct stat st; return stat(path, &st) == 0 ? (long)st.st_size : -1; }

static bool find_apk(char *apk, size_t n) {
    snprintf(apk, n, "%s/game.apk", plat_data_dir());
    if (file_size(apk) >= 0) return true;
    DIR *d = opendir(plat_data_dir());
    bool found = false;
    for (struct dirent *e; d && !found && (e = readdir(d));) {
        size_t l = strlen(e->d_name);
        if (l < 5 || strcasecmp(e->d_name + l - 4, ".apk")) continue;
        char old[512];
        snprintf(old, sizeof old, "%s/%s", plat_data_dir(), e->d_name);
        found = rename(old, apk) == 0;
        LOGI("setup", "%s: %s", e->d_name, found ? "renamed to game.apk" : "could not be renamed to game.apk");
    }
    if (d) closedir(d);
    return found;
}

SetupResult setup_run(SetupProgress progress, char *msg, size_t msgn) {
#define FAIL(code, ...) do { snprintf(msg, msgn, __VA_ARGS__); LOGE("setup", "%s", msg); return code; } while (0)
    char apk[256], lib[256], member[80];
    if (!find_apk(apk, sizeof apk)) FAIL(SETUP_NO_APK, "Copy your APK of The Blockheads (version " GAME_VERSION ") to %s/game.apk", plat_data_dir());
    LOGI("setup", "game.apk: %ld KB", file_size(apk) / 1024);
    if (!vfs_init(apk)) FAIL(SETUP_BAD_APK, "game.apk is damaged or not complete, or it is not The Blockheads. Copy it again.");
    snprintf(lib, sizeof lib, "%s/lib", plat_data_dir());
    mkdir(lib, 0777);
    snprintf(lib, sizeof lib, "%s/lib/libApplication.so", plat_data_dir());
    uint64_t total, avail;
    if (file_size(lib) != LIB_APPLICATION_SIZE && plat_disk_space(plat_data_dir(), &total, &avail) && avail < LIBS_SIZE + (32u << 20))
        FAIL(SETUP_NO_SPACE, "Not enough free space on the memory card: %u MB free, about 80 MB needed.", (unsigned)(avail >> 20));
    const char *name;
    static char members[GAME_LIBRARIES][48];     // which of them are there already, in one look at the APK's list
    const char *all[GAME_LIBRARIES];
    VfsMember at[GAME_LIBRARIES] = { 0 };
    for (int i = 0; i < GAME_LIBRARIES; i++) { snprintf(members[i], sizeof members[i], "lib/armeabi-v7a/lib%s.so", game_library(i)); all[i] = members[i]; }
    vfs_members(all, GAME_LIBRARIES, at);
    for (int i = 0; (name = game_library(i)); i++) {
        if (progress) progress("Taking the game's files out of your APK (first start only)", (float)i / (float)GAME_LIBRARIES);
        snprintf(member, sizeof member, "lib/armeabi-v7a/lib%s.so", name);
        snprintf(lib, sizeof lib, "%s/lib/lib%s.so", plat_data_dir(), name);
        if (at[i].size && file_size(lib) == (long)at[i].size) continue;
        if (vfs_extract(member, lib)) continue;
        if (i == 0) FAIL(SETUP_WRONG_VERSION, "This APK has no 32-bit ARM version of the game (armeabi-v7a). The Android 1.7.6 one is needed.");
        FAIL(SETUP_FAILED, "Could not copy lib%s.so out of game.apk. The APK may be damaged, or the memory card full.", name);
    }
    snprintf(lib, sizeof lib, "%s/lib/libApplication.so", plat_data_dir());
    if (file_size(lib) != LIB_APPLICATION_SIZE) FAIL(SETUP_WRONG_VERSION, "This is another version of the game. This port needs the Android version " GAME_VERSION ".");
    LOGI("setup", "%d libraries are there", GAME_LIBRARIES);
    return SETUP_OK;
}

// ---- settings ----------------------------------------------------------------------------------------------
static const char g_default[] =
    "# Blockheads Vita settings. Change a word after the = sign, save, and start the game again.\r\n\r\n"
    "# Pictures a second: auto (as many as the Vita manages, up to 60) or 30 (steady, uses the least battery)\r\nfps=auto\r\n\r\n"
    "# power: auto slows the processor down while the game does not need all of it; full keeps it at full speed\r\npower=auto\r\n\r\n"
    "# drawing: two processors, or one (as it was until 0.10.1; only when pictures go wrong)\r\ndrawing=two\r\n\r\n"
    "# windows: small (their pictures take less memory), or old (only when a window looks wrong)\r\nwindows=small\r\n\r\n"
    "# sky: behind (only painted where it is seen), or first (only when the sky looks wrong)\r\nsky=behind\r\n\r\n"
    "# hud: kept (the buttons around the world are only drawn anew when they change), or each (only when they look wrong)\r\nhud=kept\r\n\r\n"
    "# log: normal, or detailed (slower; only when asked for)\r\nlog=normal\r\n";

Settings settings_load(void) {
    Settings s = { .fps = 0, .low_power = true };
    char path[256], line[256];
    snprintf(path, sizeof path, "%s/settings.txt", plat_data_dir());
    FILE *f = fopen(path, "rb");
    if (!f) {
        if ((f = fopen(path, "wb"))) { fwrite(g_default, 1, sizeof g_default - 1, f); fclose(f); }
        return s;
    }
    while (fgets(line, sizeof line, f)) {
        char key[32], val[32];
        if (sscanf(line, " %31[a-z] = %31[a-zA-Z0-9]", key, val) != 2) continue;
        if (!strcmp(key, "fps")) s.fps = !strcmp(val, "60") ? 60 : !strcmp(val, "30") ? 30 : 0;
        if (!strcmp(key, "drawing")) s.one_thread = strcmp(val, "one") == 0;                     // "one": on the game's own thread, as until 0.10.1
        if (!strcmp(key, "windows")) s.old_windows = strcmp(val, "old") == 0;                    // as until 0.11.0 (trim.c)
        if (!strcmp(key, "behindmenu")) s.menu_all = strcmp(val, "draw") == 0;                   // as until 0.12.2 (ui_before_world)
        if (!strcmp(key, "sky")) s.sky_first = strcmp(val, "first") == 0;                        // as until 0.11.3 (behind.c)
        if (!strcmp(key, "hud")) s.hud_each = strcmp(val, "each") == 0;                          // as until 0.11.3 (kept.c)
        if (!strcmp(key, "power")) s.low_power = strcmp(val, "full") != 0;
        if (!strcmp(key, "log")) s.detailed_log = !strcmp(val, "detailed");
    }
    fclose(f);
    LOGI("setup", "settings: fps=%d (0: auto) power=%s log=%s", s.fps, s.low_power ? "auto" : "full", s.detailed_log ? "detailed" : "normal");
    return s;
}
