#pragma once
// Stand-ins for Android's C library (bionic) as the game's 32-bit ARM libraries see it.
// Our own code is built for the Vita's newlib (or glibc on the bench), so wherever Android lays a
// structure out differently, or numbers a flag differently, the stand-in converts.
//
// Calling convention: the game was built for Android's "softfp" ABI (float and double arguments
// in integer registers), our code for "hard float" (in VFP registers). Every stand-in that takes or
// returns a float/double is declared SFP so the compiler uses the game's convention for it.
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "../loader/symbols.h"

#if defined(__arm__)
// How much the memory card is used: since the last call, for the files the game writes (its worlds are saved all the time).
typedef struct { unsigned writes, syncs, reads, kb; unsigned ms, drawing_ms; } FileUse;       // drawing_ms: of that, on the thread that draws
FileUse bionic_file_use(void);
void bionic_this_thread_draws(void);
uint64_t bionic_drawing_thread_us(void);           // how long it has really run so far
#define SFP __attribute__((pcs("aapcs")))
#else
#define SFP
#endif

// ---- tables each file registers (src/android/*.c) -------------------------------------------------
extern const SymEntry g_bionic_string_syms[], g_bionic_stdio_syms[], g_bionic_fs_syms[],
    g_bionic_pthread_syms[], g_bionic_time_syms[], g_bionic_math_syms[], g_bionic_sys_syms[],
    g_bionic_net_syms[], g_bionic_dl_syms[], g_bionic_regex_syms[], g_bionic_more_syms[], g_android_misc_syms[], g_zlib_syms[];
void bionic_more_init(void);
void bionic_setenv(const char *name, const char *value);   // the environment the game sees
void bionic_register_all(void);
void bionic_init(void);                   // before the game's constructors (stack guard, stdio, ...)

// ---- Android paths -> our folders ---------------------------------------------------------------
// The game's writable folder (what we tell it through Java) and Android paths it may build itself
// all end up under our data folder. Returns out.
const char *bionic_path(const char *android_path, char *out, size_t n);
bool bionic_is_map(const char *host);            // the place of a world's map, or something in it
void bionic_add_path_map(const char *android_prefix, const char *host_dir);
void bionic_normalize(const char *in, char *out, size_t n);   // absolute, no "." / ".."
const char *bionic_cwd(void);
void bionic_set_cwd(const char *android_path);

// ---- Android's errno numbers (Linux) where newlib differs ---------------------------------------
enum {
    B_EPERM = 1, B_ENOENT = 2, B_ESRCH = 3, B_EINTR = 4, B_EIO = 5, B_EBADF = 9, B_EAGAIN = 11, B_ENOMEM = 12, B_EACCES = 13, B_EBUSY = 16,
    B_EEXIST = 17, B_ENOTDIR = 20, B_EISDIR = 21, B_EINVAL = 22, B_ENOSPC = 28, B_ESPIPE = 29, B_EPIPE = 32, B_ERANGE = 34, B_EDEADLK = 35,
    B_ENOSYS = 38, B_ENOTEMPTY = 39, B_ENOTSOCK = 88, B_EOPNOTSUPP = 95, B_EAFNOSUPPORT = 97, B_EADDRINUSE = 98,
    B_ECONNRESET = 104, B_EISCONN = 106, B_ENOTCONN = 107, B_ETIMEDOUT = 110, B_ECONNREFUSED = 111,
    B_EALREADY = 114, B_EINPROGRESS = 115,
};
void bionic_set_errno(int android_errno);
int *bionic_errno_ptr(void);              // what __errno() returns to the game
int bionic_errno_from_host(int host_errno);
void bionic_errno_from_host_now(void);    // translate the current host errno in place

// ---- the game's clock (the timer settings move it; see libc_time.c) ------------------------------
int64_t bionic_clock_offset_ms(void);
void bionic_set_clock_offset_ms(int64_t ms);
int64_t bionic_now_us(void);              // the game's wall clock (real clock + offset)

// ---- sockets (libc_net.c): answered in-process by the built-in server ----------------------------
#define BIONIC_SOCK_FD_BASE 900            // socket fds are 900..1023 (fd_set holds 1024)
bool net_is_socket_fd(int fd);
int net_read(int fd, void *buf, size_t n);
int net_write(int fd, const void *buf, size_t n);
int net_close(int fd);

// ---- shared helpers ------------------------------------------------------------------------------
int bionic_host_open_flags(int android_flags);

// ---- bitmaps (libjnigraphics): the Java side answers for its Bitmap objects ----------------------
typedef bool (*BionicBitmapHook)(void *jbitmap, uint32_t *w, uint32_t *h, uint32_t *stride, void **pixels);
extern BionicBitmapHook g_bionic_bitmap_hook;

// ---- the Android package we pretend to be (paths the game is told through Java) ------------------
#define BIONIC_PACKAGE "com.noodlecake.blockheads"
#define BIONIC_APK_PATH "/data/app/" BIONIC_PACKAGE "-1/base.apk"
#define BIONIC_FILES_DIR "/data/data/" BIONIC_PACKAGE "/files"
#define BIONIC_CACHE_DIR "/data/data/" BIONIC_PACKAGE "/cache"
#define BIONIC_EXTERNAL_DIR "/storage/emulated/0/Android/data/" BIONIC_PACKAGE "/files"
