// The Vita app: checks what it needs, sets the game up from the user's APK on the first start, then runs it.
//
//   ux0:data/blockheads/game.apk       the user's APK (they copy it there)
//   ux0:data/blockheads/log.txt        this run's log (log.old.txt: the run before, log.old2.txt the one before that, nine in all)
//   ux0:data/blockheads/settings.txt   pictures a second, power, log detail
//   ux0:data/blockheads/worlds         to add worlds, with copies of the player's own (src/setup/worlds.c)
//   ux0:data/blockheads/lib, shaders   made by setup and by the first start; app: the game's own files and saved worlds
//
// Touch is the game's touch; sticks and buttons go to src/game/controls.c (its layout: controls.txt, or the pause menu in the
// game). START + SELECT held for a second saves and closes, whatever the layout.
// The game runs and draws on its own thread; this one looks after input, the processor's speed and the log.
#include "screen.h"
#include "../platform.h"
#include "../picture.h"
#include "../sticks.h"
#include "../../android/bionic.h"
#include "../../core/keep.h"
#include "../../core/log.h"
#include "../../game/autosave.h"
#include "../../game/ground.h"
#include "../../game/light.h"
#include "../../game/sun.h"
#include "../../game/controls.h"
#include "../../game/fast_png.h"
#include "../../game/trim.h"
#include "../../game/graphics.h"
#include "../../game/behind.h"
#include "../../game/kept.h"
#include "../../game/game.h"
#include "../../game/photo.h"
#include "../../game/parts.h"
#include "../../gfx/egl.h"
#include "../../gfx/gl_vita.h"
#include "../../gfx/pairs.h"
#include "../../gfx/queue.h"
#include "../../gfx/still.h"
#include "../../android/writer.h"
#include "../../jni/java_side.h"
#include "../../jni/jni.h"
#include "../../setup/setup.h"
#include "../../setup/worlds.h"
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <psp2/appmgr.h>
#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/touch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define APP_VERSION "0.12.4 (alpha)"
#define SCREEN_W 960
#define SCREEN_H 544

// Memory (about 365 MB): the C heap is one block taken at start (a world used 81 MB of it on the bench, 92 at most). The
// libraries take 50. vitaGL gets the video memory for pictures and the main memory above KEEP_FREE, which stays for the
// saved worlds' two databases (32 + 64 MB), thread stacks, the shader compiler and the system.
int _newlib_heap_size_user = 144 * 1024 * 1024;
#define KEEP_FREE ((96 + 26) * 1024 * 1024)      // a real Vita had 23 MB of it left at the least (0.4.0, with 34)
unsigned int sceUserMainThreadStackSize = 1024 * 1024;

extern const SymEntry g_gl_syms[], g_gl_more_syms[], g_gl_state_syms[];
extern bool plat_vita_kubridge_ok(void), plat_vita_exec_ok(void);

static void log_memory(const char *when) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof info };
    struct mallinfo mi = mallinfo();
    sceKernelGetFreeMemorySize(&info);
    LOGI("vita", "%s: free main %u MB, video %u MB, phycont %u MB; the game's heap %u of %u MB", when, (unsigned)(info.size_user >> 20),
         (unsigned)(info.size_cdram >> 20), (unsigned)(info.size_phycont >> 20), (unsigned)(mi.uordblks >> 20), (unsigned)(_newlib_heap_size_user >> 20));
}

// Shows a problem on the text screen and ends the app once Cross is pressed.
static void __attribute__((noreturn)) stop_with(const char *title, const char *msg, const char *hint) {
    LOGE("vita", "%s: %s", title, msg);
    log_flush();
    screen_open();
    screen_clear(title);
    screen_error("%s", msg);
    if (hint) { screen_line(" "); screen_line("%s", hint); }
    screen_line(" ");
    screen_line("The log is ux0:data/blockheads/log.txt");
    screen_wait_button("Press X to close.");
    plat_exit(1);
}
static bool file_exists(const char *path) { struct stat st; return stat(path, &st) == 0; }

// ---- the text screen while the game starts; it goes away with the game's first picture ---------------------------------
static volatile bool g_text_screen;
static bool g_keep_details;                      // log=detailed; otherwise details stop at the first picture
static unsigned long g_shown;
static void show_progress(const char *what, float f) {
    char label[160];
    if (!g_text_screen) return;
    snprintf(label, sizeof label, "%s... %d%%", what, (int)(f * 100));
    screen_progress(f, label);
}
static void programs_ready(int n) {              // on the very first start each takes a moment
    char label[160];
    if (!g_text_screen) return;
    snprintf(label, sizeof label, "Preparing the graphics (slow only the first time): %d", n);
    screen_progress((float)n / 24.0f, label);
}
static void show_picture(void) {
    gfx_show();
    if (++g_shown != 3 || !g_text_screen) return;
    g_text_screen = false;
    screen_close();
    LOGI("vita", "the game's first pictures are up");
    if (!g_keep_details) log_set_level(LOG_INFO);
}
static void effects_ready(int n, int all) {      // once, on the first start of this version
    char label[160];
    if (!g_text_screen) return;
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
    snprintf(label, sizeof label, "Preparing the effects (only once): %d of %d", n + 1, all);
    screen_progress((float)n / (float)all, label);
}
static int g_game_mask;
static void on_drawing_thread(void) {            // first thing there (queue.h): not on the first processor, where the system likes to be too
    const SceUID me = sceKernelGetThreadId();
    const int was = sceKernelGetThreadCpuAffinityMask(me), r = sceKernelChangeThreadCpuAffinityMask(me, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
    LOGI("vita", "processors: the game's thread %#x, the drawing thread %#x (was %#x, %#x)", (unsigned)g_game_mask, (unsigned)sceKernelGetThreadCpuAffinityMask(me), (unsigned)was, (unsigned)r);
}
static void on_game_thread(void) {               // first thing on the thread that will draw
    gfx_start(SCREEN_W, SCREEN_H, KEEP_FREE);
    gfx_effects(effects_ready);
    g_game_mask = sceKernelGetThreadCpuAffinityMask(sceKernelGetThreadId());
    gq_start(on_drawing_thread);
    log_memory("graphics started");
}

// ---- touch: the front panel (1920x1088) to the game's screen ------------------------------------------------------------
#define NFINGERS 6
typedef struct { bool used, seen; int vita_id; float x, y; } Finger;
static Finger g_fingers[NFINGERS];
static void poll_touch(void) {
    SceTouchData td;
    TouchPoint moved[NFINGERS];
    int nmoved = 0;
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1) < 1) return;
    for (int k = 0; k < NFINGERS; k++) g_fingers[k].seen = false;
    for (unsigned i = 0; i < td.reportNum && i < NFINGERS; i++) {
        float x = (float)td.report[i].x / 2.0f, y = (float)td.report[i].y / 2.0f;
        int slot = -1;
        for (int k = 0; k < NFINGERS && slot < 0; k++) if (g_fingers[k].used && g_fingers[k].vita_id == td.report[i].id) slot = k;
        if (slot < 0) {
            for (int k = 0; k < NFINGERS && slot < 0; k++) if (!g_fingers[k].used) slot = k;
            if (slot < 0) continue;
            g_fingers[slot] = (Finger){ true, true, td.report[i].id, x, y };
            game_touch(TOUCH_DOWN, &(TouchPoint){ slot, x, y }, 1);
            continue;
        }
        Finger *f = &g_fingers[slot];
        f->seen = true;
        if (f->x != x || f->y != y) { f->x = x; f->y = y; moved[nmoved++] = (TouchPoint){ slot, x, y }; }
    }
    if (nmoved) game_touch(TOUCH_MOVE, moved, nmoved);
    for (int k = 0; k < NFINGERS; k++)
        if (g_fingers[k].used && !g_fingers[k].seen) { g_fingers[k].used = false; game_touch(TOUCH_UP, &(TouchPoint){ k, g_fingers[k].x, g_fingers[k].y }, 1); }
}

// ---- what the console says about its power, and the PS button ------------------------------------------------------------------------
// The callback runs on a thread of its own: just before the console sleeps, after it woke up, and when the PS button is pressed.
static int g_event[8];                           // the last events, for the log
static unsigned g_events;
static void event_is(int what) { const unsigned n = __atomic_load_n(&g_events, __ATOMIC_ACQUIRE); __atomic_store_n(&g_event[n & 7], what, __ATOMIC_RELEASE); __atomic_store_n(&g_events, n + 1, __ATOMIC_RELEASE); }
static int power_event(int count, int arg, int what, void *unused) {
    (void)count; (void)arg; (void)unused;
    event_is(what);
    return 0;
}
static int power_thread(SceSize n, void *p) {
    (void)n; (void)p;
    const SceUID cb = sceKernelCreateCallback("bh_power", 0, power_event, NULL);
    if (cb < 0 || scePowerRegisterCallback(cb) < 0) { event_is(-1); return 0; }
    for (;;) sceKernelDelayThreadCB(1000000);
    return 0;
}
static void power_tick(void) {
    static unsigned events;
    static bool helped;
    if (!helped) {
        helped = true;
        const SceUID t = sceKernelCreateThread("bh_power", power_thread, 100, 0x4000, 0, 0, NULL);
        if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) LOGW("vita", "no thread for the console's power events: %#x", (unsigned)t);
    }
    for (const unsigned n = __atomic_load_n(&g_events, __ATOMIC_ACQUIRE); events != n; events++) {
        if (n - events > 8) continue;
        const unsigned what = (unsigned)__atomic_load_n(&g_event[events & 7], __ATOMIC_ACQUIRE);
        LOGI("vita", "the console's power event: %#x", what);
        // From the home screen the game is often closed for good, and nobody tells it. So everything is saved while there is still a moment.
        if (what & SCE_POWER_CB_BUTTON_PS_PRESS && what != (unsigned)-1) autosave_hurry();
    }
}

// ---- sticks and buttons ---------------------------------------------------------------------------------------------------
static Stick g_stick[2];                         // left, right: see sticks.h
static uint64_t g_woke;                          // when the Vita woke up, until the log has the sticks of that moment
static void woke_up(void) {                      // also at the start
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    for (int i = 0; i < 2; i++) stick_woke(&g_stick[i]);
    g_woke = plat_us();
}
static void poll_pad(const SceCtrlData *c) {
    static const uint32_t key[PAD_COUNT] = { [PAD_CROSS] = SCE_CTRL_CROSS, [PAD_CIRCLE] = SCE_CTRL_CIRCLE, [PAD_SQUARE] = SCE_CTRL_SQUARE, [PAD_TRIANGLE] = SCE_CTRL_TRIANGLE,
        [PAD_L] = SCE_CTRL_LTRIGGER, [PAD_R] = SCE_CTRL_RTRIGGER, [PAD_START] = SCE_CTRL_START, [PAD_SELECT] = SCE_CTRL_SELECT,
        [PAD_UP] = SCE_CTRL_UP, [PAD_DOWN] = SCE_CTRL_DOWN, [PAD_LEFT] = SCE_CTRL_LEFT, [PAD_RIGHT] = SCE_CTRL_RIGHT };
    static const char *const names[2] = { "left", "right" };
    const uint8_t raw[2][2] = { { c->lx, c->ly }, { c->rx, c->ry } };
    float to[2][2];
    uint64_t now = plat_us();
    for (int i = 0; i < 2; i++)
        if (stick_read(&g_stick[i], raw[i][0], raw[i][1], now, i == 1 && g_layout.dir[DIR_RSTICK] == MOVE_MARK, to[i]))
            LOGW("pad", "the %s stick rests at %d,%d%s", names[i], raw[i][0], raw[i][1], g_stick[i].moved ? " instead of 128,128 and pushes by itself; that is its middle from now on" : ": it is well again");
    if (g_woke && now - g_woke > 1000000) { g_woke = 0; LOGI("pad", "a second after waking up: left stick %d,%d right stick %d,%d buttons %#x", c->lx, c->ly, c->rx, c->ry, (unsigned)c->buttons); }
    PadState p = { 0, to[0][0], to[0][1], to[1][0], to[1][1] };
    for (int i = 0; i < PAD_COUNT; i++) if (c->buttons & key[i]) p.held |= 1u << i;
    controls_pad(&p);
}

// While the Vita's keyboard is open it has the buttons and the screen for itself, and afterwards until everything is let go:
// what closed it must not press something in the game as well.
static bool typing(const SceCtrlData *pad) {
    static bool were;
    SceTouchData td;
    if (plat_keyboard_on()) {
        if (!were) for (int k = 0; k < NFINGERS; k++) if (g_fingers[k].used) { g_fingers[k].used = false; game_touch(TOUCH_CANCEL, &(TouchPoint){ k, g_fingers[k].x, g_fingers[k].y }, 1); }
        were = true;
    } else if (were && !pad->buttons && (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1) < 1 || !td.reportNum)) were = false;
    return were;
}

// ---- power: as slow as the game still runs well -----------------------------------------------------------------------
// After every new measurement (120 pictures, 2 seconds): a step down when for ten seconds every picture was in time and the work
// of processor and graphics chip would fill less than half of a picture's time at the lower speed. Full speed again as soon as
// pictures are late; the lower speed that failed is then left alone for three minutes.
static const struct { int cpu, bus, gpu, xbar; } g_speeds[] = { { 444, 222, 222, 166 }, { 333, 222, 166, 166 }, { 266, 166, 166, 111 } };
#define NSPEEDS ((int)(sizeof g_speeds / sizeof g_speeds[0]))
static int g_speed_now;
static void set_speed(int i) {
    scePowerSetArmClockFrequency(g_speeds[i].cpu);
    scePowerSetBusClockFrequency(g_speeds[i].bus);
    scePowerSetGpuClockFrequency(g_speeds[i].gpu);
    scePowerSetGpuXbarClockFrequency(g_speeds[i].xbar);
    g_speed_now = i;
}
static void save_power(const GameSpeed *s) {
    static int lowest_ok = NSPEEDS - 1, calm;
    static uint64_t again_at;
    if (s->aim == 0) return;
    float budget = 1000.0f / (float)s->aim, chip = gfx_chip_ms();
    if (s->fps < (float)s->aim * 0.95f || s->work_ms > budget * 0.8f) {
        calm = 0;
        if (g_speed_now) {
            lowest_ok = g_speed_now - 1;
            again_at = plat_ms() + 180000;
            LOGI("power", "%.1f of %d pictures a second at %d MHz: back to full speed", (double)s->fps, s->aim, g_speeds[g_speed_now].cpu);
            set_speed(0);
        }
        return;
    }
    if (again_at && plat_ms() > again_at) { again_at = 0; lowest_ok = NSPEEDS - 1; }
    if (g_speed_now >= lowest_ok || g_speed_now + 1 >= NSPEEDS || chip <= 0) return;
    float work = s->work_ms * (float)g_speeds[g_speed_now].cpu / (float)g_speeds[g_speed_now + 1].cpu;
    chip *= (float)g_speeds[g_speed_now].gpu / (float)g_speeds[g_speed_now + 1].gpu;
    calm = work < budget * 0.5f && chip < budget * 0.6f ? calm + 1 : 0;
    if (calm >= 5) { calm = 0; set_speed(g_speed_now + 1); LOGI("power", "work %.1f ms a picture, graphics chip %.1f: processor down to %d MHz", (double)s->work_ms, (double)gfx_chip_ms(), g_speeds[g_speed_now].cpu); }
}

// ---- the size of the picture --------------------------------------------------------------------------------------------
// The player's choice, or "auto" (picture.h).
static void choose_picture(const GameSpeed *s) {
    static Picture auto_size;
    static int was;
    if (g_layout.graphics != GRAPHICS_AUTO) { auto_size = (Picture){ 0 }; was = 0; return; }
    const int step = picture_step(&auto_size, controls_in_world(), s->fps, (float)s->aim, s->work_ms, gfx_chip_ms());
    if (step == was) return;
    static const char *const name[] = { "high", "medium", "low", "low and smaller" };
    LOGI("speed", "%.1f pictures a second, work %.1f ms, graphics chip %.1f ms: graphics %s", (double)s->fps, (double)s->work_ms, (double)gfx_chip_ms(), name[step]);
    graphics_step(was = step);
}

// ---- what is done while the player is in the menu ----------------------------------------------------------------------------
// First what the first world will need is read (fast_png.h). Then the folder worlds/copies is brought up to date (worlds.h): after the
// start, and each time he has left a world.
static uint64_t g_calm_since;                    // the menu has been running smoothly since then; 0: it is not
static bool not_calm(void) { return !__atomic_load_n(&g_calm_since, __ATOMIC_ACQUIRE); }
static int g_copying;                            // 0 no, 1 at it, 2 done, 3 put off
static void *copy_worlds(void *unused) {
    plat_helper_thread("copies of worlds");
    __atomic_store_n(&g_copying, worlds_copies(not_calm, late_count) ? 2 : 3, __ATOMIC_RELEASE);
    return unused;
}
static void in_the_menu(uint64_t now, uint64_t shown_at) {                 // 60 times a second
    static bool due = true, in_world;
    bool world = controls_in_world() || autosave_playing(), calm = g_shown > 60 && !world && now - shown_at < 150;
    if (in_world && !world) due = true;
    in_world = world;
    __atomic_store_n(&g_calm_since, !calm ? 0 : g_calm_since ? g_calm_since : now, __ATOMIC_RELEASE);
    int at = __atomic_load_n(&g_copying, __ATOMIC_ACQUIRE);
    if (at > 1) { due = due && at == 3; __atomic_store_n(&g_copying, 0, __ATOMIC_RELEASE); at = 0; }
    if (calm && now - g_calm_since > 300) fast_png_ahead(true);
    if (at || !due || !calm || now - g_calm_since < 2500 || fast_png_busy()) return;
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 128 * 1024);
    g_copying = 1;
    if (pthread_create(&t, &a, copy_worlds, NULL) == 0) pthread_detach(t); else g_copying = 2;
    pthread_attr_destroy(&a);
}

static bool g_close;
void plat_close_app(void) { __atomic_store_n(&g_close, true, __ATOMIC_RELEASE); }
int main(void) {
    SceAppUtilInitParam ip;
    SceAppUtilBootParam bp;
    memset(&ip, 0, sizeof ip);
    memset(&bp, 0, sizeof bp);
    sceAppUtilInit(&ip, &bp);
    set_speed(0);
    woke_up();
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);

    mkdir(plat_data_dir(), 0777);
    char path[256];
    snprintf(path, sizeof path, "%s/log.txt", plat_data_dir());
    log_init(path);
    LOGI("vita", "Blockheads Vita %s, built %s", APP_VERSION, __DATE__);
    Settings set = settings_load();
    g_keep_details = set.detailed_log;
    layout_first(set.fps, set.low_power);
    log_set_level(LOG_DEBUG);                    // until the game shows something: one log must be enough to find what stopped it
    log_memory("start");

    // What the app needs on the console
    if (!plat_vita_kubridge_ok())
        stop_with("kubridge is missing", "This app needs the kubridge plugin (kubridge.skprx, version 0.3 or newer).",
                  "Add it under *KERNEL in ur0:tai/config.txt (or ux0:tai/config.txt) and restart the Vita.");
    plat_install_crash_handler();
    if (!plat_vita_exec_ok())
        stop_with("The Vita refused some memory", "The game needs memory it can run its own code from, and kubridge did not give it.",
                  "Please update kubridge.skprx to the newest version, restart the Vita, and send the log if it stays.");
    if (!file_exists("ur0:data/libshacccg.suprx") && !file_exists("ur0:data/external/libshacccg.suprx"))
        stop_with("Shader compiler missing", "The game's graphics need libshacccg.suprx in ur0:data/.", "The ShaRKBR33D app puts it there. Then start this app again.");

    screen_open();
    g_text_screen = true;
    screen_clear("Blockheads Vita " APP_VERSION);
    screen_line("Getting the game ready. The first start takes a few minutes; please leave the Vita on.");
    char msg[512] = "";
    SetupResult r = setup_run(show_progress, msg, sizeof msg);
    if (r != SETUP_OK) stop_with(r == SETUP_NO_APK ? "Your copy of the game is needed" : "The game could not be set up", msg, r == SETUP_NO_APK ? "Nothing of the game comes with this app." : NULL);

    worlds_run(show_progress);

    bionic_init();
    bionic_more_init();
    bionic_register_all();
    sym_register_table(g_gl_syms);
    sym_register_table(g_gl_more_syms);
    sym_override_table(g_gl_state_syms);
    sym_override_table(g_photo_syms);
    sym_override_table(g_egl_syms);
    sym_override_table(g_gl_vita_syms);
    sym_override_table(g_pair_syms);
    g_trim_off = set.old_windows;
    g_behind_off = set.sky_first;
    g_cover_off = set.menu_all;
    g_kept_off = set.hud_each;
    if (!set.one_thread) gq_setup((const SymEntry *const[]){ g_gl_syms, g_gl_more_syms, g_gl_vita_syms, g_pair_syms }, 4, (const SymEntry *const[]){ g_gl_state_syms }, 1);
    g_show_picture = show_picture;
    g_gfx_programs = programs_ready;
    g_game_progress = show_progress;
    g_game_on_main_thread = on_game_thread;
    jni_init();
    java_configure(&(JavaConfig){ .width = SCREEN_W, .height = SCREEN_H, .language = "en", .country = "US" });
    snprintf(path, sizeof path, "%s/lib", plat_data_dir());
    if (!game_load(&(GameSetup){ .lib_dir = path, .width = SCREEN_W, .height = SCREEN_H, .fps = set.fps })) stop_with("The game did not load", "Loading the game's libraries failed.", "Please send the log.");
    log_memory("game loaded");
    if (!game_start()) { LOGE("vita", "the game did not start"); plat_exit(1); }

    uint64_t combo_since = 0, t_report = plat_ms(), t_flush = 0, t_loop = t_report;
    uint32_t buttons_were = 0;
    unsigned seen = 0;
    unsigned long shown_were = 0;
    float worst_ms = 0;
    log_somebody_flushes();
    for (;;) {
        SceAppMgrSystemEvent ev;
        ev.systemEvent = 0;
        if (sceAppMgrReceiveSystemEvent(&ev) >= 0 && ev.systemEvent == SCE_APPMGR_SYSTEMEVENT_ON_RESUME) { LOGI("vita", "back from sleep or the home screen"); set_speed(g_speed_now); woke_up(); }
        SceCtrlData pad = { .lx = 128, .ly = 128, .rx = 128, .ry = 128 };
        uint64_t t_pad = plat_ms();
        if (t_pad - t_loop > 1500) { LOGI("vita", "this loop stood still for %u ms", (unsigned)(t_pad - t_loop)); woke_up(); }            // it slept, and nobody said so
        t_loop = t_pad;
        sceCtrlPeekBufferPositive(0, &pad, 1);
        bool keys = typing(&pad);
        if (!keys) poll_touch();
        power_tick();
        if (keys) controls_pad(&(PadState){ 0 });
        else if (controls_ready()) poll_pad(&pad);
        else if ((pad.buttons ^ buttons_were) & SCE_CTRL_CIRCLE) game_key(4, (pad.buttons & SCE_CTRL_CIRCLE) != 0);      // Android's back
        buttons_were = pad.buttons;
        if (!(pad.buttons & SCE_CTRL_START) || !(pad.buttons & SCE_CTRL_SELECT)) combo_since = 0;
        else if (!combo_since) combo_since = plat_ms();
        else if (plat_ms() - combo_since > 1500) break;
        if (__atomic_load_n(&g_close, __ATOMIC_ACQUIRE)) break;

        GameSpeed s = game_speed();
        if (s.worst_us / 1000.0f > worst_ms) worst_ms = (float)s.worst_us / 1000.0f;
        if (s.count != seen) { seen = s.count; choose_picture(&s); gfx_picture(graphics_size()); if (g_layout.battery) save_power(&s); else if (g_speed_now) set_speed(0); }
        uint64_t now = plat_ms();
        static unsigned long shown_last;
        static uint64_t shown_at;
        if (g_shown != shown_last) { shown_last = g_shown; shown_at = now; }
        if (g_speed_now && now - shown_at > 100) { set_speed(0); LOGI("power", "something is loading: back to full speed"); }                // it is measured by pictures, and there are none now
        in_the_menu(now, shown_at);
        if (now - t_report >= 20000) {           // a line every 20 seconds: how it goes
            LOGI("speed", "%.1f pictures a second (aim %d), work %.1f ms, longest %.0f ms, processor %d MHz, battery %d%%", (double)(g_shown - shown_were) * 1000.0 / (double)(now - t_report),
                 s.aim, (double)s.work_ms, (double)worst_ms, g_speeds[g_speed_now].cpu, scePowerGetBatteryLifePercent());
            FileUse u = bionic_file_use();
            LOGI("speed", "memory card: %u writes (%u KB), %u syncs, %u reads kept the game waiting %u ms, of that %u ms on the drawing thread; %u KB not written yet", u.writes, u.kb, u.syncs, u.reads, u.ms, u.drawing_ms, late_waiting() >> 10);
            StillUse k = still_use();
            unsigned n = (unsigned)(g_shown - shown_were) + 1;
            LOGI("speed", "graphics chip %.1f ms a picture; geometry %u KB a picture, %u KB kept in %u pieces (%u KB a picture saved); inside vitaGL %u MB video and %u MB main free", (double)gfx_chip_ms(), k.sent_kb / n, k.kb, k.pieces, k.saved_kb / n, gfx_video_free_mb(), gfx_main_free_mb());
            Parts q = parts_use();
            static uint64_t ran;
            uint64_t r = bionic_drawing_thread_us();
            LOGI("speed", "a picture: %.1f ms the world, %.1f ms drawing it, of that %.1f ms in %u draws; the thread really ran %.1f ms; sticks %d,%d and %d,%d", (double)q.update_ms, (double)q.render_ms, (double)q.draws_ms, q.draws,
                 (double)(r - ran) / 1000.0 / n, pad.lx, pad.ly, pad.rx, pad.ry);
            ran = r;
            QueueUse d = gq_use();
            if (gq_on() && d.pictures) LOGI("speed", "drawing on the second processor: %.1f ms a picture; the game waited %.1f ms at the end of one and asked %u things", (double)d.busy_us / 1000.0 / d.pictures, (double)d.waited_us / 1000.0 / d.pictures, d.asked);
            KeptUse b = kept_use();
            if (b.drawn + b.repeated) LOGI("speed", "buttons around the world: %.1f a picture drawn by the game, %.1f repeated", (double)b.drawn / n, (double)b.repeated / n);
            GroundUse g = ground_use();
            if (g.built || g.spared) LOGI("speed", "the ground: %u blocks built, %u of them by another processor, %.1f ms each (%u before they were in view, %u of them only just); %u had not changed; the rest here: zoomed out %u, new %u, something had to be loaded %u, not all there %u; sides of the dark %u, now %u", g.built, g.aside, g.built ? (double)g.us / 1000.0 / g.built : 0.0, g.early, g.waited, g.spared, g.why[0], g.why[1], g.why[2], g.why[3], g.dark_was, g.dark_is);
            if (g_light_use.spread + g_light_use.same) LOGI("speed", "lamps: %u worked out anew, %u made no difference, %u left to the game; sunlight %u times, %u squares", g_light_use.spread, g_light_use.same, g_light_use.slow, sun_use().runs, sun_use().squares);
            log_memory("running");
            t_report = now;
            shown_were = g_shown;
            worst_ms = 0;
        }
        if (now - t_flush >= 1000) { log_flush(); t_flush = now; }
        sceKernelDelayThread(16000);
    }
    LOGI("vita", "saving and closing");
    game_background(true);                       // the game's own threads do the saving
    for (int i = 0; i < 30 || (late_waiting() && i < 200); i++) plat_sleep_ms(100);         // and the memory card gets all of it
    late_settle();
    keep_wait(3000);
    log_close();
    sceKernelExitProcess(0);
    return 0;
}
