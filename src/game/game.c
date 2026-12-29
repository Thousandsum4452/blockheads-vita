// Starting the game. Order and values come from the APK's own Java code: LibraryManager (libraries,
// environment), VerdeActivity (life cycle) and MainThread (the thread that runs the iOS main()).
#include "away.h"
#include "game.h"
#include "ahead.h"
#include "autosave.h"
#include "controls.h"
#include "creative.h"
#include "spots.h"
#include "touch_buttons.h"
#include "fast_png.h"
#include "trim.h"
#include "behind.h"
#include "kept.h"
#include "farewell.h"
#include "photo.h"
#include "faster.h"
#include "noise.h"
#include "shape.h"
#include "light.h"
#include "sun.h"
#include "parts.h"
#include "things.h"
#include "libs.h"
#include "names.h"
#include "pack.h"
#include "hud.h"
#include "sky.h"
#include "stops.h"
#include "stretch.h"
#include "patches.h"
#include "../gfx/queue.h"
#include "../android/bionic.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../jni/jni.h"
#include "../jni/java_side.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../setup/worlds.h"
#include "../ui/ui.h"
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// AndroidManifest.xml, android.app.libs: the order they are loaded in
static const char *const g_libs[] = { "v", "cxx", "System", "icu", "CoreFoundation", "xml2", "CommonCrypto", "Security",
    "SystemConfiguration", "CFNetwork", "Foundation", "GraphicsServices", "CoreGraphics", "BridgeKit", "OpenAL", "gles_apportable",
    "pango", "CoreText", "CoreAudio", "AudioFile", "AudioUnit", "AudioToolbox", "NoodleFoundation", "NoodleCompatibility", "Application" };
#define NLIBS ((int)(sizeof g_libs / sizeof g_libs[0]))
const char *game_library(int i) { return i >= 0 && i < NLIBS ? g_libs[i] : NULL; }
_Static_assert(NLIBS == GAME_LIBRARIES, "game.h");
void (*g_game_progress)(const char *what, float fraction);
static void progress(const char *what, float f) { if (g_game_progress) g_game_progress(what, f); }
static SoModule *g_mod[NLIBS];
static GameSetup g_setup;

static void *read_file(const char *path, size_t *n) {                     // in one go: fread() asks the card for small pieces
    int f = open(path, O_RDONLY);
    off_t l = f < 0 ? 0 : lseek(f, 0, SEEK_END);
    char *b = l > 0 && lseek(f, 0, SEEK_SET) == 0 ? malloc((size_t)l) : NULL;
    ssize_t r = 1;
    *n = 0;
    while (b && *n < (size_t)l && (r = read(f, b + *n, (size_t)l - *n)) > 0) *n += (size_t)r;
    if (f >= 0) close(f);
    if (*n < (size_t)l) { free(b); b = NULL; }
    return b;
}

// ---- memory: libv brings jemalloc, which maps big areas and trims them page by page. The Vita has no
// such maps, so its entry points go to our own malloc.
#ifdef __linux__
#define mallinfo mallinfo2                       // glibc's newer name
#endif
static void *mem_check(void *p, size_t n) {      // says so in the log: the crash that follows is often somewhere else
    static int said;
    if (__builtin_expect(!p && n, 0) && said < 10) { said++; LOGE("game", "OUT OF MEMORY: %u KB asked, %u MB in use", (unsigned)(n >> 10), (unsigned)(mallinfo().uordblks >> 20)); }
    return p;
}
static void mem_free(void *p) { if (__builtin_expect(p && p == g_fast_png_area, 0)) fast_png_area_back(p); else free(p); }
static void *mem_malloc(size_t n) {
    if (__builtin_expect(n == g_fast_png_wanted && n, 0)) { void *p = fast_png_lend(n); if (p) return p; }
    return mem_check(malloc(n), n);
}
static void *mem_calloc(size_t c, size_t n) { return mem_check(calloc(c, n), c * n); }
static void *mem_realloc(void *p, size_t n) { return mem_check(realloc(p, n), n); }
static void *mem_tagged(size_t n, int tag) { (void)tag; return mem_malloc(n); }
static void *mem_valloc(size_t n) { return memalign(4096, n); }
static size_t mem_good(size_t n) { return (n + 15) & ~(size_t)15; }
static size_t mem_usable(void *p) {              // the runtime asks this about any object; constants in a library are not heap: 0
    if (p && p == g_fast_png_area) return (size_t)2048 * 2048 * 4;
    return !p || so_module_at((uint32_t)(uintptr_t)p) ? 0 : malloc_usable_size(p);
}
static int mem_posix(void **out, size_t a, size_t n) { void *p = memalign(a, n); if (!p) return B_ENOMEM; *out = p; return 0; }
static void hook_memory(const SoModule *v) {
    const struct { const char *n; void *f; } h[] = { {"__wrap_malloc", mem_malloc}, {"__wrap_free", mem_free}, {"__wrap_calloc", mem_calloc},
        {"__wrap_realloc", mem_realloc}, {"__wrap_memalign", memalign}, {"__wrap_valloc", mem_valloc}, {"__wrap_posix_memalign", mem_posix},
        {"__wrap_malloc_usable_size", mem_usable}, {"je_malloc_tagged", mem_tagged}, {"malloc_good_size", mem_good} };
    for (size_t i = 0; i < sizeof h / sizeof h[0]; i++) {
        uintptr_t a = (uintptr_t)so_symbol(v, h[i].n);
        if (!a) LOGW("game", "libv has no %s", h[i].n);
        else if (a & 1) so_hook_thumb(a, h[i].f);
        else so_hook_arm(a, h[i].f);
    }
}

// ---- files: straight to ours -------------------------------------------------------------------------
// libv puts a layer of its own between the game and Android's file functions, to make the APK's members look like files.
// For that it maps the whole APK into memory and creates and deletes a small file on the card for every file opened.
// The whole layer goes: its functions lead to our stand-ins, which know the APK (src/android/vfs.c).
static int no_zip(void) { return 0; }
static void hook_files(const SoModule *v) {
    static const char *const f[] = { "open", "close", "read", "pread", "write", "lseek", "fopen", "fdopen", "fclose", "fsync", "stat", "lstat", "fstat",
        "access", "realpath", "rename", "unlink", "rmdir", "opendir", "readdir", "readdir_r", "rewinddir", "scandir", "closedir", "getcwd", "chdir", "mmap", "munmap" };
    int n = 0;
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++) {
        char w[40];
        snprintf(w, sizeof w, "__wrap_%s", f[i]);
        uintptr_t a = (uintptr_t)so_symbol(v, w);
        void *to = sym_lookup(f[i]);
        if (a && !(a & 1) && to) { so_hook_arm(a, to); n++; } else LOGE("game", "libv: %s not replaced", w);
    }
    // The two private functions that map the APK and list it: called when somebody asks for the app's folder.
    static const struct { uint32_t at, first[2]; } z[] = { { 0x22a78, { 0xe92d4830u, 0xe28db008u } }, { 0x23a08, { 0xe92d4c10u, 0xe28db008u } } };
    for (int i = 0; i < 2; i++) {
        if (memcmp((const void *)(v->base + z[i].at), z[i].first, 8)) LOGE("game", "libv: not the code expected at %#x", z[i].at);
        else { so_hook_arm(v->base + z[i].at, (void *)no_zip); n++; }
    }
    LOGI("game", "files: %d of %d functions lead to ours", n, (int)(sizeof f / sizeof f[0]) + 2);
}

// ---- LibraryManager.initializeLibv(): what the iOS layer is told about the phone ----------------------
static void set_environment(void) {
    static const char *const e[][2] = {
        {"NSUnrecognizedForwardingDisabled", "YES"}, {"VERSION_CODE", "1564553369"}, {"VERSION_NAME", "1.7.6"},
        // the manifest's meta-data (Android turns each into a variable of the same name)
        {"android.app.lib_name", "Application"}, {"android.app_name", "The Blockheads"}, {"android.target_app_store", "google"},
        {"apportable.splash_screen_type", "letterbox"}, {"apportable.orientation", "portrait"}, {"apportable.opengles2", "true"},
        {"apportable.opengles.fast_color", "true"}, {"apportable.abi_list", "armv7a"},
        {"LOCALE", "en_US"}, {"LANGUAGES", "en"}, {"TZ", "UTC"},
        {"HOME", BIONIC_FILES_DIR}, {"CFFIXED_USER_HOME", BIONIC_FILES_DIR}, {"TMP", BIONIC_CACHE_DIR}, {"TEMP", BIONIC_CACHE_DIR},
        {"TMPDIR", BIONIC_CACHE_DIR}, {"TEMPDIR", BIONIC_CACHE_DIR}, {"CACHEDIR", BIONIC_CACHE_DIR}, {"EXTERNAL_CACHEDIR", BIONIC_CACHE_DIR},
        {"OBBDIR", "/sdcard/Android/obb/" BIONIC_PACKAGE}, {"PACKAGE_CODE_PATH", BIONIC_APK_PATH}, {"PACKAGE_RESOURCE_PATH", BIONIC_APK_PATH},
        {"PACKAGE_NAME", BIONIC_PACKAGE}, {"ANDROID_DATA_DIRECTORY", "/data"}, {"ANDROID_DOWNLOAD_DIRECTORY", "/cache"},
        {"ANDROID_EXTERNAL_STORAGE", "/sdcard"}, {"CFProcessPath", BIONIC_APK_PATH "/" BIONIC_PACKAGE},
    };
    for (size_t i = 0; i < sizeof e / sizeof e[0]; i++) bionic_setenv(e[i][0], e[i][1]);
}

// ---- the few Linux system files the iOS layer reads ----------------------------------------------------
static void put_file(const char *android, const char *data, size_t n) {
    char host[512];
    bionic_path(android, host, sizeof host);
    for (char *c = host + strlen(plat_data_dir()) + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(host, 0777); *c = '/'; }
    FILE *f = fopen(host, "wb");
    if (!f) { LOGW("game", "cannot write %s", host); return; }
    fwrite(data, 1, n, f);
    fclose(f);
}
static void system_files(void) {
    static const char status[] = "Name:\tblockheads\nState:\tR (running)\nTgid:\t4242\nPid:\t4242\nPPid:\t1\nTracerPid:\t0\n";
    static const char cpu[] = "Processor\t: ARMv7 Processor rev 10 (v7l)\nprocessor\t: 0\nprocessor\t: 1\nprocessor\t: 2\n"
        "Features\t: swp half thumb fastmult vfp edsp neon vfpv3 tls\nCPU implementer\t: 0x41\nCPU architecture: 7\nCPU variant\t: 0x2\nCPU part\t: 0xc09\nHardware\t: Vita\n";
    vfs_add_memory("/proc/4242/cmdline", BIONIC_PACKAGE, sizeof BIONIC_PACKAGE);
    vfs_add_memory("/proc/self/cmdline", BIONIC_PACKAGE, sizeof BIONIC_PACKAGE);
    vfs_add_memory("/proc/4242/status", status, sizeof status - 1);
    vfs_add_memory("/proc/self/status", status, sizeof status - 1);
    static const char passwd[] = "root:x:0:0:root:/:/system/bin/sh\nu0_a123:x:10123:10123:u0_a123:" BIONIC_FILES_DIR ":/system/bin/sh\n";
    put_file("/data/app/" BIONIC_PACKAGE "-1/lib/x", "", 0);   // the folders above the APK must exist
    vfs_add_memory("/etc/passwd", passwd, sizeof passwd - 1);
    static const char mem[] = "MemTotal:         524288 kB\nMemFree:          131072 kB\nBuffers:            1024 kB\nCached:            65536 kB\n"
        "Active:           262144 kB\nInactive:          65536 kB\nActive(anon):     196608 kB\nInactive(anon):    16384 kB\nActive(file):      65536 kB\nInactive(file):    49152 kB\n";
    vfs_add_memory("/proc/meminfo", mem, sizeof mem - 1);
    vfs_add_memory("/proc/cpuinfo", cpu, sizeof cpu - 1);
    vfs_add_memory("/sys/devices/system/cpu/present", "0-2\n", 4);
    vfs_add_memory("/sys/devices/system/cpu/possible", "0-2\n", 4);
}

// The game's one main thread (Android: com.apportable.MainThread). The libraries must start on it as well: libv takes
// the thread that loads it for the iOS main thread, and the main run loop and main queue belong to that one.
static pthread_mutex_t g_main_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_main_cond = PTHREAD_COND_INITIALIZER;
static enum { MAIN_STARTING, MAIN_READY, MAIN_GO } g_main_state;

void (*g_game_on_main_thread)(void);

static void main_state(int s) {
    pthread_mutex_lock(&g_main_lock);
    g_main_state = s;
    pthread_cond_broadcast(&g_main_cond);
    pthread_mutex_unlock(&g_main_lock);
}
static void main_wait(int s) {
    pthread_mutex_lock(&g_main_lock);
    while ((int)g_main_state < s) pthread_cond_wait(&g_main_cond, &g_main_lock);
    pthread_mutex_unlock(&g_main_lock);
}

static void start_libraries(void) {
    for (int i = 0; i < NLIBS; i++) {
        uint64_t t0 = plat_ms();
        progress("Starting the game", (float)i / NLIBS);
        LOGI("game", "starting %s", g_mod[i]->name);
        so_run_constructors(g_mod[i]);
        int (*onload)(JavaVM *, void *) = (int (*)(JavaVM *, void *))so_symbol(g_mod[i], "JNI_OnLoad");
        if (onload) LOGI("game", "%s: JNI_OnLoad -> %#x", g_mod[i]->name, onload(jni_vm(), NULL));
        if (i == 0) jni_call_static("com/apportable/LibraryLoader", "init", "()V", NULL);
        LOGI("game", "%s ready (%u ms) [%d of %d]", g_mod[i]->name, (unsigned)(plat_ms() - t0), i + 1, NLIBS);
    }
}

static void *main_thread(void *unused) {
    (void)unused;
    bionic_this_thread_draws();
    if (g_game_on_main_thread) g_game_on_main_thread();
    start_libraries();
    main_state(MAIN_READY);
    main_wait(MAIN_GO);
    LOGI("game", "iOS main() starts");
    jni_call_static("com/apportable/MainThread", "nativeRun", "()V", NULL);    // UIApplicationMain and its run loop
    LOGW("game", "iOS main() returned");
    return NULL;
}

static bool start_main_thread(void) {            // comes back when all libraries are ready
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 4 * 1024 * 1024);
    int r = pthread_create(&t, &a, main_thread, NULL);
    pthread_attr_destroy(&a);
    if (r) { LOGE("game", "no main thread (%d)", r); return false; }
    main_wait(MAIN_READY);
    return true;
}

static void speed_setup(void);

bool game_load(const GameSetup *s) {
    g_setup = *s;
    char apk[256];
    if (!vfs_init(bionic_path(BIONIC_APK_PATH, apk, sizeof apk))) return false;
    system_files();
    worlds_maps();
    libs_begin(g_libs, NLIBS);
    for (int i = 0; i < NLIBS; i++) {
        char name[64], path[512];
        size_t n = 0;
        progress("Loading the game", (float)i / NLIBS);
        snprintf(name, sizeof name, "lib%s.so", g_libs[i]);
        snprintf(path, sizeof path, "%s/%s", s->lib_dir, name);
        void *data = libs_take(i, &n);
        if (!data) data = read_file(path, &n);
        if (plat_is_bench() && getenv("BH_LIBS_CHECK")) { size_t m = 0; void *same = read_file(path, &m); printf("%s: %u bytes, %s\n", name, (unsigned)n, same && m == n && !memcmp(same, data, n) ? "the same" : "NOT THE SAME"); free(same); }
        if (!data) { LOGE("game", "cannot read %s", path); return false; }
        g_mod[i] = so_load(name, data, n);
        free(data);
        if (!g_mod[i]) return false;
    }
    libs_end();
    for (int i = 0; i < NLIBS; i++) if (!so_link(g_mod[i])) return false;
    hook_memory(g_mod[0]);
    hook_files(g_mod[0]);
    patches_apply();
    speed_setup();
    for (int i = 0; i < NLIBS; i++) if (!strcmp(g_libs[i], "Application")) { controls_setup(g_mod[i]->base); parts_setup(g_mod[i]->base); fast_png_setup(g_mod[i]->base); trim_setup(g_mod[i]->base); behind_setup(g_mod[i]->base); kept_setup(g_mod[i]->base); autosave_setup(g_mod[i]->base); farewell_setup(g_mod[i]->base); photo_setup(g_mod[i]->base); if (!getenv("BH_NOFAST")) { faster_setup(g_mod[i]->base); noise_setup(g_mod[i]->base); shape_setup(g_mod[i]->base); light_setup(g_mod[i]->base); sun_setup(g_mod[i]->base); things_setup(g_mod[i]->base); names_setup(g_mod[i]->base); stretch_setup(g_mod[i]->base); pack_setup(g_mod[i]->base); stops_setup(g_mod[i]->base); } }
    set_environment();
    return start_main_thread();
}

static void activity(const char *what) {         // the activity's own step, then Google Play Games' (skipped)
    LOGI("game", "activity: %s", what);
    jni_call_static("com/apportable/activity/VerdeActivity", what, "()V", NULL);
}

bool game_start(void) {
    fast_png_ahead(false);
    activity("nativeOnCreate");
    main_state(MAIN_GO);
    activity("nativeOnStart");
    activity("nativeOnResume");
    // Lifecycle.testInBackground(): once the window is up and has a surface, the app comes to the front
    for (int i = 0; !g_java_window_up && i < 6000; i++) plat_sleep_ms(10);
    if (!g_java_window_up) { LOGE("game", "the game made no window in a minute"); return false; }
    static const char *const front[] = { "contextDidBecomeValid", "applicationWillEnterForeground", "applicationDidBecomeActive" };
    for (int i = 0; i < 3; i++) { LOGI("game", "life cycle: %s", front[i]); jni_call_static("com/apportable/Lifecycle", front[i], "()V", NULL); }
    return true;
}

// Android's order when the user leaves the app (true) and comes back (false). Leaving makes the game save its world.
void game_background(bool away) {
    static const char *const steps[2][3] = { { "applicationWillEnterForeground", "applicationDidBecomeActive", NULL }, { "applicationWillResignActive", "applicationDidEnterBackground", NULL } };
    if (!away) activity("nativeOnResume");
    for (int i = 0; steps[away][i]; i++) { LOGI("game", "life cycle: %s", steps[away][i]); jni_call_static("com/apportable/Lifecycle", steps[away][i], "()V", NULL); }
    if (away) activity("nativeOnPause");
}

// ---- how many pictures a second --------------------------------------------------------------------------
// The game draws every 2nd tick of a 60 Hz timer (30 a second), and only 2 a second when it says nothing moves. We let it
// draw at every tick. The number is an instruction in -[EvolutionViewController updateFrameInterval].
//
// The timer itself skips a whole tick when a picture was only a little late, which turned 55 possible pictures a second into 30
// and 40 into 20. So after every picture we tell it when the next one is due: at the next tick, or right now when that is
// already over. The screen still shows each picture at one of its own 60 moments a second (vitaGL waits for that).
#define INTERVAL_CMP 0x782a64                    // cmp r0, #2
#define INTERVAL_SET 0x782a6c                    // movw r2, #2
#define SCREEN_TICK_US 16683                     // the Vita's screen: 59.94 a second
static uintptr_t g_app;
static int g_interval = 2;
static void *g_draw_frame;                       // the original -drawFrame
static void *g_view_controller;
static uint64_t g_busy_us, g_swap_us, g_span_from;
static int g_span_frames;
static GameSpeed g_speed;
static struct { double (*now)(void) __attribute__((pcs("aapcs"))); void (*set)(void *, double) __attribute__((pcs("aapcs"))); const int *link, *timer, *interval; uint64_t due; } g_clock;

static void set_interval(int n) {
    uint32_t cmp = 0xe3500000u | (uint32_t)n, mov = 0xe3002000u | (uint32_t)n;
    if (n == g_interval || !g_app) return;
    plat_code_write((void *)(g_app + INTERVAL_CMP), &cmp, 4);
    plat_code_write((void *)(g_app + INTERVAL_SET), &mov, 4);
    plat_flush_code((void *)(g_app + INTERVAL_CMP), 12);
    LOGI("speed", "aiming at %d pictures a second", 60 / n);
    g_interval = n;
}
// The game looks at its number only when the app starts or wakes up. So after a change it is told to look again (until 0.11.2 the switch in
// VIDEO OPTIONS did nothing before the Vita had slept or the game was started again). Not while a picture is being made: it sets up a new timer.
static bool g_new_interval;
void game_aim(int fps) { const int n = fps == 30 ? 2 : 1; if (n == g_interval || !g_app) return; set_interval(n); g_new_interval = true; }
static void tell_interval(void) {
    if (!g_new_interval || !g_view_controller) return;
    g_new_interval = false;
    g_clock.due = 0;
    g_speed = (GameSpeed){ .count = g_speed.count, .aim = 60 / g_interval };
    g_span_frames = 0; g_busy_us = 0; g_span_from = plat_us();
    SEND(g_view_controller, "updateFrameInterval");
}
void *game_view_controller(void) { return g_view_controller; }   // -[... drawFrame] was last sent to it; NULL before that
void game_swap_took(uint64_t us) { g_swap_us += us; }
static void next_picture(void *self) {           // on the timer's own thread, while it fires
    void *link = g_clock.set ? *(void **)((char *)self + *g_clock.link) : NULL, *timer = link ? *(void **)((char *)link + *g_clock.timer) : NULL;
    if (!timer) return;
    uint64_t now = plat_us(), every = (uint64_t)*(int *)((char *)link + *g_clock.interval) * SCREEN_TICK_US;
    g_clock.due += every;
    if (g_clock.due < now || g_clock.due > now + every) g_clock.due = now;
    // CFAbsoluteTime is a double of seconds since 2001; "now" plus a moment is enough for the run loop to come back at once
    double at = g_clock.now() + (double)(g_clock.due - now) / 1e6;
    g_clock.set(timer, at);
}
static void draw_frame(void *self, void *cmd) {
    uint64_t t0 = plat_us();
    g_swap_us = 0;
    if (g_view_controller != self) names_thread();
    g_view_controller = self;
    away_picture(self);
    ((void (*)(void *, void *))g_draw_frame)(self, cmd);
    sky_picture_done();
    uint64_t t1 = plat_us(), work = t1 - t0 - (g_swap_us < t1 - t0 ? g_swap_us : 0);
    if (gq_busy_us() > work) work = gq_busy_us();                          // the drawing thread has more to do than this one
    static uint64_t last;
    stops_picture();
    next_picture(self);
    if (t0 - last > 500000) { g_span_from = t0; g_span_frames = 0; g_busy_us = 0; }            // loading or resting: start again
    last = t0;
    g_busy_us += work;
    if (work > g_speed.worst_us) g_speed.worst_us = (uint32_t)work;
    if (++g_span_frames < 120) return;
    g_speed.fps = (float)g_span_frames * 1e6f / (float)(t1 - g_span_from);
    g_speed.work_ms = (float)g_busy_us / 1000.0f / (float)g_span_frames;
    g_speed.aim = 60 / g_interval;
    g_speed.count++;
    g_span_from = t1; g_span_frames = 0; g_busy_us = 0;
}
GameSpeed game_speed(void) { GameSpeed s = g_speed; g_speed.worst_us = 0; return s; }
static void speed_setup(void) {
    static const uint32_t cmp = 0xe3500002u, mov = 0xe3002002u, first = 0xe92d4df0u;
    for (int i = 0; i < NLIBS; i++) if (!strcmp(g_libs[i], "Application")) g_app = g_mod[i]->base;
    if (memcmp((void *)(g_app + INTERVAL_CMP), &cmp, 4) || memcmp((void *)(g_app + INTERVAL_SET), &mov, 4) || memcmp((void *)(g_app + 0x781a44), &first, 4)) {
        LOGW("speed", "frame rate: not the code expected; the game's own 30 stays");
        g_app = 0;
        return;
    }
    g_clock.link = so_symbol_any("OBJC_IVAR_$_EvolutionViewController.displayLink");
    g_clock.timer = so_symbol_any("OBJC_IVAR_$_CADisplayLink._timer");
    g_clock.interval = so_symbol_any("OBJC_IVAR_$_CADisplayLink._frameInterval");
    *(void **)&g_clock.now = so_symbol_any("CFAbsoluteTimeGetCurrent");
    if (g_clock.link && g_clock.timer && g_clock.interval && g_clock.now) *(void **)&g_clock.set = so_symbol_any("CFRunLoopTimerSetNextFireDate");
    if (!g_clock.set) LOGW("speed", "the game's clock cannot be led; late pictures will skip a tick");
    g_draw_frame = so_hook_arm_keep(g_app + 0x781a44, (void *)draw_frame);
    set_interval(g_layout.fps == FPS_30 ? 2 : 1);
}

// ---- input ---------------------------------------------------------------------------------------------
// Queued here and given to the game on its own main thread, from MainThread.tick(), which its run loop calls 60 times
// a second. (A tap can load textures and shaders, and those belong to the thread that draws.)
typedef struct { uint8_t what, count; bool down, ours; int key; int64_t time; TouchPoint p[8]; } Input;    // what: TouchKind, or 9 = key
#define NINPUT 96                                // the last 24 are only for what ends something
static Input g_in[NINPUT];
static unsigned g_in_w, g_in_r;
static pthread_mutex_t g_in_m = PTHREAD_MUTEX_INITIALIZER;

static void put_input(const Input *in) {
    autosave_input();
    pthread_mutex_lock(&g_in_m);
    // A finger that only moved further replaces its last waiting position.
    if (in->what == TOUCH_MOVE && g_in_w != g_in_r && g_in[(g_in_w - 1) % NINPUT].what == TOUCH_MOVE && g_in[(g_in_w - 1) % NINPUT].count == in->count) g_in[(g_in_w - 1) % NINPUT] = *in;
    else if (g_in_w - g_in_r < (in->what == TOUCH_UP || in->what == TOUCH_CANCEL || (in->what == 9 && !in->down) ? NINPUT : NINPUT - 24)) g_in[g_in_w++ % NINPUT] = *in;
    else LOGW("game", "input lost: the game did not take any for a while");
    pthread_mutex_unlock(&g_in_m);
}
void game_touch(TouchKind kind, const TouchPoint *p, int count) {
    Input in = { .what = (uint8_t)kind, .count = (uint8_t)(count > 8 ? 8 : count), .time = (int64_t)plat_ms() };
    if (count <= 0) return;
    memcpy(in.p, p, in.count * sizeof *p);
    put_input(&in);
}
void game_own_touch(TouchKind kind, TouchPoint p) { put_input(&(Input){ .what = (uint8_t)kind, .count = 1, .ours = true, .time = (int64_t)plat_ms(), .p = { p } }); }
void game_key(int key, bool down) { put_input(&(Input){ .what = 9, .key = key, .down = down, .time = (int64_t)plat_ms() }); }

// Whose a finger is, is decided where it goes down, and stays so until it is lifted. Something may open or close under it: the game must
// still hear the end of what it saw begin, or it goes on dragging its view for ever, and must not hear the end of what was not for it.
// And a finger that was on the world presses nothing in a pop-up that came up meanwhile.
enum { NOBODY, GAME, OURS, POPUP };
static uint8_t g_whose[9];                       // the last one: the finger of our buttons
static bool ours(Input *in) {                    // what is not for the game is done here; true: nothing is left for it
    int n = 0;
    if (in->what > TOUCH_CANCEL) return false;
    for (int i = 0; i < in->count; i++) {
        const TouchPoint p = in->p[i];
        const TouchKind kind = (TouchKind)in->what;
        uint8_t *whose = &g_whose[in->ours ? 8 : p.id & 7];
        const bool front = ui_in_front();        // a system pop-up, or a screen of ours
        if (kind == TOUCH_DOWN) *whose = front ? POPUP : !in->ours && (creative_took(kind, p) || touch_buttons_took(kind, p) || hud_took(kind, p)) ? OURS : GAME;
        else if (*whose == OURS && !creative_took(kind, p) && !touch_buttons_took(kind, p)) hud_took(kind, p);
        if (*whose == OURS && kind == TOUCH_DOWN) controls_touched();                      // the words about buttons go: they would lie over ours for fingers
        if (*whose == POPUP && front) ui_touch(kind, p.x, p.y);
        if (*whose == GAME && front && kind == TOUCH_UP) in->what = TOUCH_CANCEL;
        if (*whose == GAME && !(front && kind == TOUCH_MOVE)) in->p[n++] = p;
        if (kind == TOUCH_UP || kind == TOUCH_CANCEL) *whose = NOBODY;
    }
    in->count = (uint8_t)n;
    return !n;
}
static unsigned g_fingers;
unsigned game_fingers(void) { return g_fingers; }
static void deliver(const Input *in) {           // com.apportable.ui.Window.handleTouchEvent() and onKeyDown/Up()
    static const char w[] = "com/apportable/ui/Window";
    if (in->what == TOUCH_DOWN || in->what == TOUCH_UP || in->what == 9) spots_touched();
    if (in->what == 9) { jni_call_static(w, in->down ? "nativeKeyDown" : "nativeKeyUp", "(IIJI)Z", NULL, in->key, 0, in->time, 0); return; }
    if (in->what == TOUCH_UP) ui_touch(in->what, in->p[0].x, in->p[0].y);                   // perhaps on the text of a sign
    if (in->what == TOUCH_DOWN && !in->ours) controls_touched();
    if (in->what != TOUCH_MOVE) for (int i = 0; i < in->count; i++) { const unsigned bit = 1u << (in->p[i].id & 31); if (in->what == TOUCH_DOWN) g_fingers |= bit; else g_fingers &= ~bit; }
    if (in->what == TOUCH_DOWN) for (int i = 0; i < in->count; i++) ui_finger_down(in->p[i].id, in->p[i].x, in->p[i].y);
    if (in->what == TOUCH_UP && in->count == 1 && ui_finger_lost(in->p[0].id)) {
        Input gone = *in;
        gone.what = TOUCH_CANCEL;
        LOGD("game", "the button under the finger is gone: not pressed");
        deliver(&gone);
        return;
    }
    if (in->what == TOUCH_DOWN || in->what == TOUCH_UP) {
        for (int i = 0; i < in->count; i++)
            jni_call_static(w, in->what == TOUCH_DOWN ? "nativeTouchesBegin" : "nativeTouchesEnd", "(IFFJ)V", NULL, in->p[i].id, (double)in->p[i].x, (double)in->p[i].y, in->time);
        return;
    }
    jni_push_frame();
    jobject id = jni_new_array('I', in->count), x = jni_new_array('F', in->count), y = jni_new_array('F', in->count);
    if (id && x && y) {
        for (int i = 0; i < in->count; i++) {
            ((jint *)id->data)[i] = in->p[i].id;
            ((float *)x->data)[i] = in->p[i].x;
            ((float *)y->data)[i] = in->p[i].y;
        }
        jni_call_static(w, in->what == TOUCH_MOVE ? "nativeTouchesMove" : "nativeTouchesCancel", "([I[F[FJ)V", NULL, id, x, y, in->time);
    }
    jni_pop_frame();
}
void game_tick(void) {
    const uint64_t t0 = plat_us();
    for (;;) {
        pthread_mutex_lock(&g_in_m);
        bool any = g_in_r != g_in_w;
        Input in;
        if (any) in = g_in[g_in_r++ % NINPUT];
        pthread_mutex_unlock(&g_in_m);
        if (!any) break;
        if (!ours(&in)) deliver(&in);
    }
    ui_typing();
    tell_interval();
    took(STOP_INPUT, t0);
    uint64_t t = plat_us();
    controls_tick(g_view_controller);
    took(STOP_BUTTONS, t);
    t = plat_us();
    autosave_tick(g_view_controller);
    ahead_tick(g_view_controller);
    took(STOP_AHEAD, t);
}
