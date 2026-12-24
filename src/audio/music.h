#pragma once
// The game's background music: AAC in .mp4 files inside the APK, decoded with FFmpeg on a thread of its own.
// The calls are those of Android's MediaPlayer as Apportable's AudioPlayer uses it; id is what music_open() returned.
#include <stdbool.h>
#include <stdint.h>
int music_open(const char *path);                // -1: cannot be played
void music_start(int id);
void music_pause(int id);
void music_close(int id);
void music_loops(int id, int more);              // times to repeat; -1: for ever
void music_seek(int id, int ms);
void music_volume(int id, float left, float right);
bool music_playing(int id);
int music_position(int id), music_duration(int id);                       // milliseconds
void music_mix(float *stereo, int frames);       // adds what is playing, 44.1 kHz; from the thread that writes the sound
