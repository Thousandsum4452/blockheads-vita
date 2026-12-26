#pragma once
// What the loader needs from the system under it. Two implementations:
//   src/platform/vita   the PS Vita (code memory through the kubridge plugin, vitaGL, ...)
//   src/platform/bench  32-bit ARM Linux run under qemu-arm on a PC: the same loader, shims and
//                       game code, without a screen, so start-up can be tested before the Vita.
// Everything else in src/ is shared and must not include Vita or Linux headers directly.
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

// ---- memory for the game's libraries ----------------------------------------------------------
// A library is mapped at a fixed address: its code range read+execute, its data ranges read+write.
// plat_code_write() can still write into a code range (loading, hooks); plat_flush_code() then
// makes the new instructions visible to the CPU. Ranges are page aligned (4 KB).
bool plat_map_code(uintptr_t addr, size_t size);
bool plat_map_data(uintptr_t addr, size_t size);
void plat_code_write(void *dst, const void *src, size_t n);
void plat_flush_code(void *addr, size_t n);
void *plat_alloc_exec(size_t size);       // page-aligned memory the game writes code into and runs (block trampolines)
void *plat_big_alloc(size_t size);        // zeroed memory outside the heap, for a few very large blocks
void plat_big_free(void *p, size_t size);
void *plat_spare_alloc(size_t size);      // one block for a moment, from memory that is nobody's in a world: the graphics library's, or the system's. NULL: none
void plat_spare_free(void *p);
unsigned plat_video_free_mb(void);
uintptr_t plat_image_area(void);          // first address for libraries (they follow each other)

// ---- folders and time ---------------------------------------------------------------------------
const char *plat_data_dir(void);          // our folder: "ux0:data/blockheads" or the bench's folder
int plat_battery(void);                    // percent that is left; 0: not known
bool plat_charging(void);
uint64_t plat_ms(void);                   // monotonic milliseconds
uint64_t plat_us(void);                   // monotonic microseconds
int64_t plat_realtime_us(void);           // wall clock, microseconds since 1970 (UTC)
int32_t plat_utc_offset_s(void);          // the console's time zone (+ daylight saving), seconds east of UTC
void plat_sleep_ms(unsigned ms);
bool plat_is_bench(void);

// ---- system ----------------------------------------------------------------------------------------
uint32_t plat_thread_id(void);
void plat_helper_thread(const char *name);   // called by a thread that works in the background: whenever the game has something to do, the game goes first
uint64_t plat_thread_ran_us(uint32_t id); // how long that thread has had a processor so far; 0: not known
void plat_yield(void);                   // lets other threads run, for as short a time as possible
void plat_random(void *buf, size_t n);    // unpredictable bytes
bool plat_disk_space(const char *host_path, uint64_t *total, uint64_t *avail);
void plat_exit(int code) __attribute__((noreturn));
void plat_close_app(void);               // saves and closes, soon after this returns; any thread

// ---- sound -----------------------------------------------------------------------------------------
// One output: 16-bit stereo. plat_audio_write() waits while enough is queued, so it also paces the game's mixer thread.
bool plat_audio_open(int rate);
void plat_audio_write(const int16_t *samples, int frames);
void plat_audio_silence(void);

// ---- typing ----------------------------------------------------------------------------------------
// The console's own keyboard over the picture. All on the thread that draws, only plat_keyboard_on() from anywhere.
bool plat_keyboard_open(const char *title, const char *text, int most, bool lines);        // most: letters; lines: more than one
bool plat_keyboard_on(void);
int plat_keyboard_done(char *to, size_t size);                             // 0: still typing; 1: the text is in "to"; -1: closed

// ---- crashes ---------------------------------------------------------------------------------------
// On a crash: the fault address, registers and the game functions on the stack go to the log
// (crash_report() in src/core/crash.c), then the app ends.
void plat_install_crash_handler(void);
uintptr_t plat_stack_end(uintptr_t sp);   // the top of the stack holding sp (0: unknown)
