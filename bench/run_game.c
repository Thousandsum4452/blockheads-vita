// The bench: starts the game on 32-bit ARM Linux under qemu-arm (cortex-a9), without a screen.
//   run_game LIB_DIR [SECONDS] [load]     data folder: $BENCH_DIR; log: <data>/log.txt
#include "../src/android/bionic.h"
#include "../src/core/log.h"
#include "../src/game/controls.h"
#include "../src/game/fast_png.h"
#include "../src/game/game.h"
#include "../src/game/photo.h"
extern void fake_gl_alive(void) __attribute__((weak));
#include "../src/gfx/still.h"
#include "../src/gfx/queue.h"
#include "../src/game/ground.h"
#include "../src/gfx/egl.h"
#include "../src/gfx/effects.h"
#include "../src/jni/java_side.h"
#include "../src/platform/platform.h"
#include "../src/loader/so_loader.h"
#include "../src/setup/setup.h"
#include "../src/setup/worlds.h"
#include "../src/game/parts.h"
#include "../src/platform/bench/fake.h"
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "../src/gfx/pairs.h"
extern const SymEntry g_gl_state_syms[], g_gl_syms[], g_gl_more_syms[], g_gl_bench_syms[];
unsigned long g_swaps;
unsigned long g_shot_now;
static size_t g_peak;                            // most heap in use, seen once a second
size_t g_heap_low = ~(size_t)0, g_heap_high;     // since bench/save_check.c last looked
// Processor time of the thread that draws, per picture.
static uint64_t g_cpu_us;
static void count_cpu(void) {
    static uint64_t last;
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    uint64_t now = (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000;
    if (last) g_cpu_us += now - last;
    last = now;
}
extern void tour_tick(unsigned long, void *);
// BH_QUEUE=0: everything is drawn on the game's own thread, as until 0.10.1. The looks at single draws need that too.
bool gq_wanted(void);
bool gq_wanted(void) { static const char *const one[] = { "BH_GLOW", "BH_TWIN", "BH_COST", "BH_PIXEL", "BH_TIE", "BH_SAME", "BH_CORNERS", "BH_ITEMS" }; if (getenv("BH_QUEUE")) return atoi(getenv("BH_QUEUE")) != 0; for (unsigned i = 0; i < sizeof one / sizeof *one; i++) if (getenv(one[i])) return false; return true; }
#ifndef REAL_GL
static void nothing_to_show(void) {}
static void start_queue(void) { if (gq_wanted()) gq_start(NULL); }
#endif
#ifdef REAL_GL
extern void real_gl_start(void), real_gl_picture(void);
extern void heavy_tick(unsigned long, void *), each_tick(unsigned long, void *);
extern void fake_gl_alive(void) __attribute__((weak));
static void swap(void) { ++g_swaps; heavy_tick(g_swaps, game_view_controller()); tour_tick(g_swaps, game_view_controller()); each_tick(g_swaps, game_view_controller()); }
#else
extern void bench_profile_thread(void), heavy_tick(unsigned long, void *), tour_tick(unsigned long, void *), each_tick(unsigned long, void *);
extern void sound_trace(void), rebuild_trace(void), barrier_count(unsigned long), tile_study(void), save_check(void), check_faster(unsigned long, void *);
// BH_A9="PICTURE:COUNT": from that picture on, so many pictures are counted by tools/a9 (needs the emulator with the plugin: tests/a9.sh), then it ends.
static void a9(void) {
    static unsigned long from, n;
    if (!from) { const char *e = getenv("BH_A9"); from = e ? strtoul(e, NULL, 10) : ~0ul; n = e && strchr(e, ':') ? strtoul(strchr(e, ':') + 1, NULL, 10) : 20; }
    if (from == ~0ul || g_swaps < from) return;
    if (g_swaps == from) { extern void bench_slow_clock(unsigned); bench_slow_clock(getenv("BH_A9_SLOW") ? (unsigned)atoi(getenv("BH_A9_SLOW")) : 12); syscall(0xB0B0, 1); }
    static uint64_t t0;
    if (g_swaps == from + 2) { t0 = plat_ms(); syscall(0xB0B0, 3); }
    static unsigned long slow = ~0ul;            // BH_A9_SLOWER=MS: only pictures that take longer, each in a file of its own (/tmp/a9-slow-N.txt)
    if (slow == ~0ul) slow = getenv("BH_A9_SLOWER") ? strtoul(getenv("BH_A9_SLOWER"), NULL, 10) * 444 : 0;
    if (slow && g_swaps > from + 2) syscall(0xB0B0, 4, g_swaps, slow);
    if (g_swaps < from + 2 + n) return;
    syscall(0xB0B0, 2);
    fprintf(stderr, "a9: %lu pictures in %u ms of the game's clock\n", n, (unsigned)(plat_ms() - t0));
    FILE *f = fopen("/tmp/a9-map.txt", "w");
    if (f) { fprintf(f, "%lu\n", n); for (const SoModule *m = so_modules(); m; m = m->next) fprintf(f, "%lx %lx %s\n", (unsigned long)m->base, (unsigned long)m->span, m->name); fclose(f); }
    FILE *in = fopen("/proc/self/maps", "r"), *to = fopen("/tmp/h1/a9-libs.txt", "w");          // where the C library lies: tools/a9/read.py names its functions too
    for (int c; in && to && (c = fgetc(in)) != EOF; ) fputc(c, to);
    if (to) fclose(to);
    _exit(0);
}
extern void state_picture(void) __attribute__((weak));
static void swap(void) { if (state_picture) state_picture(); a9(); if (!g_swaps) { bench_profile_thread(); sound_trace(); rebuild_trace(); tile_study(); save_check(); } g_swaps++; { extern unsigned long g_study_pictures; g_study_pictures = g_swaps; } barrier_count(g_swaps); check_faster(g_swaps, game_view_controller()); count_cpu(); { extern void bench_profile_picture(void); bench_profile_picture(); } heavy_tick(g_swaps, game_view_controller()); tour_tick(g_swaps, game_view_controller()); each_tick(g_swaps, game_view_controller()); }
#endif
// BH_TOUCH="60:t480,480;200:s600,300,300,300": at picture 60 tap there, at picture 200 swipe from the first point to the second;
// "300:bMASK,PICTURES" holds Vita buttons (bits of PAD_..., src/game/controls.h); "300:lX,Y,PICTURES" and "300:rX,Y,PICTURES" hold a stick.
// "300:cMASK,X,Y,PICTURES" holds buttons and the left stick together.
// "300:dN,X,Y", "300:mN,X,Y" and "300:uN,X,Y": finger N goes down, moves and is lifted.
// "300:k4" presses Android key 4 (back); "900:q1" leaves the app as Android does (q0: comes back).
static void *watch_heap(void *unused) {          // the peak, looked at 200 times a second
    for (;;) { struct mallinfo2 mi = mallinfo2(); size_t u = mi.uordblks + mi.hblkhd; if (u > g_peak) g_peak = u; if (u > g_heap_high) g_heap_high = u; if (u < g_heap_low) g_heap_low = u; plat_sleep_ms(5); }
    return unused;
}
static bool stop_soon(void) { static int n; return ++n > 9; }
static void *touches(void *script) {
    for (char *t = strtok(script, ";"); t; t = strtok(NULL, ";")) {
        unsigned long at = 0;
        char what = 0;
        float a = 0, b = 0, c = 0, d = 0;
        if (sscanf(t, "%lu:%c%f,%f,%f,%f", &at, &what, &a, &b, &c, &d) < 3) continue;
        while (g_swaps < at) plat_sleep_ms(5);
        printf("picture %lu: %s\n", g_swaps, t);
        LOGI("bench", "picture %lu: %s", g_swaps, t);
        if (what == 'q') { game_background(a != 0); continue; }
        if (what == 'w') { unsigned long to = g_swaps + (unsigned long)a; while (g_swaps < to) plat_sleep_ms(3); continue; }
        if (what == 'p') { extern unsigned long g_shot_now; g_shot_now = g_swaps + 2; while (g_swaps < g_shot_now + 1) plat_sleep_ms(3); continue; }
        if (what == 'd' || what == 'm' || what == 'u') { TouchPoint f = { (int)a, b, c }; game_touch(what == 'd' ? TOUCH_DOWN : what == 'm' ? TOUCH_MOVE : TOUCH_UP, &f, 1); continue; }
        if (what == 'b' || what == 'l' || what == 'r' || what == 'c') {
            PadState pad = { 0 }, none = { 0 };
            int hold = (int)(what == 'b' ? b : what == 'c' ? d : c);
            if (what == 'c') { pad.held = (uint32_t)a; pad.lx = b; pad.ly = c; } else if (what == 'b') pad.held = (uint32_t)a; else if (what == 'l') { pad.lx = a; pad.ly = b; } else { pad.rx = a; pad.ry = b; }
            unsigned long from = g_swaps;
            controls_pad(&pad);
            while (g_swaps < from + (unsigned long)(hold > 2 ? hold : 2)) { plat_sleep_ms(8); controls_pad(&pad); }          // again and again, as from the Vita
            controls_pad(&none);
            plat_sleep_ms(40);
            continue;
        }
        if (what == 'k') { game_key((int)a, true); plat_sleep_ms(60); game_key((int)a, false); continue; }
        TouchPoint p = { 0, a, b };
        game_touch(TOUCH_DOWN, &p, 1);
        for (int i = 1; i <= 12; i++) {
            unsigned long w = g_swaps;
            for (int k = 0; k < 200 && g_swaps == w; k++) plat_sleep_ms(5);
            if (what == 't') { if (i < 3) continue; break; }
            p.x = a + (c - a) * (float)i / 12;
            p.y = b + (d - b) * (float)i / 12;
            game_touch(TOUCH_MOVE, &p, 1);
        }
        game_touch(TOUCH_UP, &p, 1);
    }
    return NULL;
}
// BH_LIVE=FIFO: touches as in BH_TOUCH, a line at a time, while the game runs; "0:" is now, "0:w30" waits so many pictures, "0:p1" saves a picture.
static void *live(void *path) {
    for (;;) {
        FILE *f = fopen(path, "r");
        static char line[4000];
        if (!f) return NULL;
        while (fgets(line, sizeof line, f)) { line[strcspn(line, "\n")] = 0; touches(line); printf("LIVE done at picture %lu\n", g_swaps); fflush(stdout); }
        fclose(f);
    }
}
static bool make_effect(const char *name, const char *v, const char *f) {
    if (!strcmp(name, getenv("BH_PREPARE"))) { printf("BH_PREPARE: stops at %s\n", name); fflush(stdout); _exit(9); }
    return strlen(v) > 20 && strlen(f) > 20;
}
int main(int argc, char **argv) {
    char p[512];
    snprintf(p, sizeof p, "%s/log.txt", plat_data_dir());
    log_init(p);
    if (getenv("BH_LOG")) log_set_level(LOG_DEBUG);
    extern uint32_t g_autosave_ms;
    if (getenv("BH_SAVE_MS")) g_autosave_ms = (uint32_t)atoi(getenv("BH_SAVE_MS"));
    plat_install_crash_handler();
    char lib[600], msg[300];
    if (!strcmp(argv[1], "setup")) {             // the libraries come out of the APK, as on the Vita
        settings_load();
        if (setup_run(NULL, msg, sizeof msg) != SETUP_OK) { printf("%s\n", msg); return 1; }
        worlds_run(NULL);
        snprintf(lib, sizeof lib, "%s/lib", plat_data_dir());
        argv[1] = lib;
    }
    bionic_init();
    if (getenv("BH_CLOCK")) bionic_set_clock_offset_ms(atoll(getenv("BH_CLOCK")) * 1000);
    bionic_more_init();
    bionic_register_all();
    sym_register_table(g_gl_syms);
    sym_register_table(g_gl_more_syms);
    sym_override_table(g_gl_state_syms);
    sym_override_table(g_photo_syms);
    sym_override_table(g_egl_syms);
    g_picture_done = swap;
#ifdef REAL_GL
    g_show_picture = real_gl_picture;
#else
    g_show_picture = nothing_to_show;
#endif
    sym_override_table(g_gl_bench_syms);
    sym_override_table(g_pair_syms);
    { extern void same_setup(void); same_setup(); }
    jni_init();
    if (gq_wanted()) gq_setup((const SymEntry *const[]){ g_gl_syms, g_gl_more_syms, g_gl_bench_syms, g_pair_syms }, 4, (const SymEntry *const[]){ g_gl_state_syms }, 1);
#ifdef REAL_GL
    g_game_on_main_thread = real_gl_start;
#else
    g_game_on_main_thread = start_queue;
#endif
    java_configure(&(JavaConfig){ 960, 544, "en", "US" });
    if (getenv("BH_PROF_START")) { extern void bench_profile_start(void); bench_profile_start(); }            // the profile begins before the libraries do; with BH_PROF=900
    if (!game_load(&(GameSetup){ argv[1], 960, 544, getenv("BH_FPS") ? atoi(getenv("BH_FPS")) : 0 })) { log_flush(); return 1; }
    printf("ALL LIBRARIES STARTED\n");
    if (getenv("BH_PREPARE")) {                  // BH_PREPARE=NAME: the effects are made ahead (src/gfx/effects.c), only counted here; at the one called NAME the app stops
        char f[600];
        snprintf(f, sizeof f, "%s/shaders", plat_data_dir());
        int n = effects_prepare(f, make_effect, NULL);
        printf("BH_PREPARE: %d prepared\n", n);
        return 0;
    }
    if (argc > 3) return 0;
    if (!game_start()) return 1;
    pthread_t tt;
    pthread_create(&tt, NULL, watch_heap, NULL);
    if (getenv("BH_TOUCH")) pthread_create(&tt, NULL, touches, strdup(getenv("BH_TOUCH")));
    if (getenv("BH_LIVE")) pthread_create(&tt, NULL, live, getenv("BH_LIVE"));
    extern void bag_fuzz_start(void);
    bag_fuzz_start();
    extern void bench_profile_start(void), bench_profile_end(void);
    int prof = getenv("BH_PROF") ? atoi(getenv("BH_PROF")) : -1;
    for (int s = 0, n = argc > 2 ? atoi(argv[2]) : 20; s < n; s++) {
        if (s == prof) bench_profile_start();
        if (getenv("BH_COPIES") && s == atoi(getenv("BH_COPIES"))) {         // the copies of worlds, as the Vita's main loop asks for them: put off, made, nothing to do
            extern bool worlds_copies(bool (*)(void), unsigned (*)(void)); extern unsigned late_count(void);
            printf("copies: %d", worlds_copies(stop_soon, late_count)); printf(" %d", worlds_copies(NULL, late_count)); printf(" %d\n", worlds_copies(NULL, late_count));
        }
        if (getenv("BH_AHEAD") && s == atoi(getenv("BH_AHEAD"))) fast_png_ahead(true);                   // as the Vita's main loop does in the menu
        plat_sleep_ms(1000);
        struct mallinfo2 mi = mallinfo2();
        if (mi.uordblks + mi.hblkhd > g_peak) g_peak = mi.uordblks + mi.hblkhd;
        if (s % 5 == 4) { FileUse u = bionic_file_use(); GameSpeed g = game_speed(); printf("      card: %u writes (%u KB), %u syncs, %u reads: %u ms, %u on the drawing thread; speed %.1f aim %d work %.1f longest %.0f\n", u.writes, u.kb, u.syncs, u.reads, u.ms, u.drawing_ms, (double)g.fps, g.aim, (double)g.work_ms, (double)g.worst_us / 1000.0); }
        if (s % 5 == 4 && gq_on()) { extern void gq_report(void); static unsigned long was; QueueUse u = gq_use(); const unsigned long d = g_swaps - was; was = g_swaps; if (d) printf("      the queue: %.2f ms a picture on the other thread, %.2f ms waited at the end of one, %.1f questions a picture\n", u.busy_us / 1000.0 / d, u.waited_us / 1000.0 / d, (double)u.asked / d); gq_report(); }
        if (s % 5 == 4) { typedef struct { unsigned drawn, repeated; } KeptUse; extern KeptUse kept_use(void); KeptUse k = kept_use(); if (k.drawn) { extern void kept_tell(void); kept_tell(); } if (k.drawn) printf("      buttons around the world: %u drawn by the game, %u repeated\n", k.drawn, k.repeated); }
        if (s % 5 == 4) printf("%d s: %lu pictures shown, %lu draws, %lu clears, %lu shaders, %lu textures (%lu KB), heap %zu MB (peak %zu)\n", s + 1, g_swaps, g_fake_gl.draws, g_fake_gl.clears,
            g_fake_gl.shaders, g_fake_gl.textures, g_fake_gl.tex_pixels / 1024, (mi.uordblks + mi.hblkhd) >> 20, g_peak >> 20);
        if (s % 5 == 4 && fake_gl_alive) fake_gl_alive();
        if (s % 5 == 4) {
            static unsigned long was_n; static uint64_t was_us, was_all;
            struct timespec t;
            clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
            uint64_t all = (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000;
            if (g_swaps > was_n) printf("      processor: %.1f ms a picture on the drawing thread; all threads together %.0f%% of one core\n", (double)(g_cpu_us - was_us) / 1000.0 / (double)(g_swaps - was_n), (double)(all - was_all) / 50000.0);
            static unsigned long was_v, was_i, was_d;
            if (g_swaps > was_n) printf("      a picture: %lu draws, %lu vertices without index, %lu indices\n", (g_fake_gl.draws - was_d) / (g_swaps - was_n), (g_fake_gl.vertices - was_v) / (g_swaps - was_n), (g_fake_gl.indices - was_i) / (g_swaps - was_n));
#ifndef REAL_GL
            extern unsigned long g_own_bytes, g_own_draws, g_vbo_draws, g_uniforms, g_programs;
            static unsigned long wb, wo, wd, wu, wp;
            if (g_swaps > was_n) printf("      a picture: %lu draws from the game's own memory (%lu KB to copy), %lu from buffers; %lu uniforms, %lu programs\n", (g_own_draws - wo) / (g_swaps - was_n), (g_own_bytes - wb) / 1024 / (g_swaps - was_n), (g_vbo_draws - wd) / (g_swaps - was_n), (g_uniforms - wu) / (g_swaps - was_n), (g_programs - wp) / (g_swaps - was_n));
            wb = g_own_bytes; wo = g_own_draws; wd = g_vbo_draws; wu = g_uniforms; wp = g_programs;
#endif
            { Parts q = parts_use(); printf("      a picture: update %.1f ms, render %.1f ms, of that %.1f ms in %u draws\n", (double)q.update_ms, (double)q.render_ms, (double)q.draws_ms, q.draws); }
            { extern void still_table(unsigned *, unsigned *, unsigned *); unsigned a, b, c; still_table(&a, &b, &c); printf("      table of pieces: %u, at most %u, no room %u times\n", a, b, c); }
            { GroundUse u = ground_use(); printf("      ground: %u built, %u of them aside (%u before they were in view, %u of them only just), %u had not changed; not aside: map %u, new %u, neighbour %u, things %u; sides of the dark %u, now %u\n", u.built, u.aside, u.early, u.waited, u.spared, u.why[0], u.why[1], u.why[2], u.why[3], u.dark_was, u.dark_is); }
            { StillUse u = still_use(); if (g_swaps > was_n) printf("      a picture: %lu KB of geometry sent, %lu KB not; %u pieces kept, %u KB\n", u.sent_kb / (g_swaps - was_n), u.saved_kb / (g_swaps - was_n), u.pieces, u.kb); }
            was_v = g_fake_gl.vertices; was_i = g_fake_gl.indices; was_d = g_fake_gl.draws;
            was_n = g_swaps; was_us = g_cpu_us; was_all = all;
        }
    }
    extern int bionic_maps_check(void);
    printf("databases: %d differences between memory and card\n", bionic_maps_check());
    if (prof >= 0) bench_profile_end();
    if (getenv("BH_WHERE")) { extern void bench_where(void); bench_where(); }
    extern void bench_check_flushes(void);
    bench_check_flushes();
    extern void bionic_lock_counts(int *, int *);
    int now[3], most[3];
    bionic_lock_counts(now, most);
    printf("locks: %d mutexes (most %d), %d condition variables (most %d), %d read/write locks\n", now[0], most[0], now[1], most[1], now[2]);
    log_flush();
    plat_exit(0);
}
