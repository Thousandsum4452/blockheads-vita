// Sound, from the Android side.
//   android.media.AudioTrack          the game's own OpenAL mixes all effects and writes the result here: 44.1 kHz stereo.
//   com.apportable.media.AudioPlayer  background music (AAC in .mp4): music.c.
// Both go through one last step here: louder (the effects are recorded softly, and the Vita's speakers are small), and a limiter
// that turns the volume down for a moment where the sum would be too much, instead of letting it crackle.
#include "java_audio.h"
#include "music.h"
#include "../android/bionic.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <string.h>

#define ARGS jobject self, const jvalue *a, struct JMethod *m
static jvalue V(int64_t v) { return (jvalue){ .j = v }; }

// ---- effects ----------------------------------------------------------------------------------------------
static int g_rate = 44100;
static jvalue t_min(ARGS) { return V(1024 * 4 * 2); }                 // two of the blocks the Vita plays at a time
static jvalue t_new(ARGS) {                                           // (stream, rate, channels, format, bytes, mode)
    g_rate = a[1].i;
    if (a[2].i != 3 /* CHANNEL_CONFIGURATION_STEREO */ && a[2].i != 12) LOGW("audio", "channel setup %d is not stereo", a[2].i);
    if (!plat_audio_open(g_rate)) LOGW("audio", "no sound output; the game goes on without");
    return V(0);
}
static float g_sound_boost = 2.0f;               // the player's choice, in the Controls screen
void audio_loudness(int choice) { g_sound_boost = choice <= 0 ? 1.0f : choice == 1 ? 2.0f : 3.0f; }
#define PART 64                                                       // samples; the output runs one part behind, to see loud ones coming
static void limited(const float *in, int16_t *out, int frames) {      // a multiple of PART
    static float behind[PART * 2], gain = 1;
    static float peak_behind;
    for (int at = 0; at < frames; at += PART) {
        const float *next = in + at * 2;
        float peak = 0;
        for (int i = 0; i < PART * 2; i++) { float v = next[i] < 0 ? -next[i] : next[i]; if (v > peak) peak = v; }
        float most = peak > peak_behind ? peak : peak_behind, want = most > 0.97f ? 0.97f / most : 1;
        float to = want < gain ? want : gain + (want - gain) * 0.012f, step = (to - gain) / PART;
        for (int i = 0; i < PART; i++) {
            gain += step;
            for (int c = 0; c < 2; c++) { float v = behind[i * 2 + c] * gain * 32767.0f; *out++ = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v); }
        }
        gain = to;
        peak_behind = peak;
        memcpy(behind, next, sizeof behind);
    }
}
static void sound_out(const int16_t *s, int frames) {
    static float mix[1024 * 2];
    static int16_t out[1024 * 2];
    static int have;
    float boost = g_sound_boost, music = 1 + (boost - 1) * 0.35f;     // the music is recorded at full strength
    while (frames > 0) {
        int n = 1024 - have < frames ? 1024 - have : frames;
        float *to = mix + have * 2;
        memset(to, 0, (size_t)n * 8);
        music_mix(to, n);
        for (int i = 0; i < n * 2; i++) to[i] = to[i] * music + (float)s[i] * boost / 32768.0f;
        s += n * 2; frames -= n; have += n;
        if (have < 1024) return;
        have = 0;
        limited(mix, out, 1024);
        plat_audio_write(out, 1024);
    }
}
static jvalue t_write(ARGS) {                                         // waits until there is room, as Android does
    jobject b = a[0].l;
    int off = a[1].i, n = a[2].i;
    if (!b || off < 0 || n <= 0 || off + n > b->count) return V(0);
    sound_out((const int16_t *)(const void *)((const char *)b->data + off), n / 4);
    return V(n);
}
static jvalue t_stop(ARGS) { plat_audio_silence(); return V(0); }

// ---- music ------------------------------------------------------------------------------------------------
static jvalue p_init(ARGS) { return V(music_open(jni_string_utf(a[0].l))); }
static jvalue p_start(ARGS) { music_start(a[0].i); return V(0); }
static jvalue p_pause(ARGS) { music_pause(a[0].i); return V(0); }
static jvalue p_release(ARGS) { music_close(a[0].i); return V(0); }
static jvalue p_loops(ARGS) { music_loops(a[1].i, a[0].i); return V(0); }
static jvalue p_seek(ARGS) { music_seek(a[1].i, a[0].i); return V(0); }
static jvalue p_volume(ARGS) { LOGD("audio", "music %d volume %.2f %.2f", a[2].i, (double)a[0].f, (double)a[1].f); music_volume(a[2].i, a[0].f, a[1].f); return V(0); }
static jvalue p_playing(ARGS) { return V(music_playing(a[0].i)); }
static jvalue p_position(ARGS) { return V(music_position(a[0].i)); }
static jvalue p_duration(ARGS) { return V(music_duration(a[0].i)); }
static jvalue p_nothing(ARGS) { return V(0); }

#define TRACK "android/media/AudioTrack"
#define PLAYER "com/apportable/media/AudioPlayer"
const JavaMethodDef g_java_audio[] = {
    {TRACK, "getMinBufferSize", NULL, t_min}, {TRACK, "<init>", NULL, t_new}, {TRACK, "write", "([BII)I", t_write},
    {TRACK, "stop", NULL, t_stop}, {TRACK, "pause", NULL, t_stop}, {TRACK, "release", NULL, t_stop}, {TRACK, "play", NULL, p_nothing},
    {PLAYER, "initAudio", NULL, p_init}, {PLAYER, "startAudio", NULL, p_start}, {PLAYER, "pauseAudio", NULL, p_pause},
    {PLAYER, "releaseAudio", NULL, p_release}, {PLAYER, "setNumberOfLoops", NULL, p_loops}, {PLAYER, "seekTo", NULL, p_seek},
    {PLAYER, "isAudioPlaying", NULL, p_playing}, {PLAYER, "getCurrentPosition", NULL, p_position}, {PLAYER, "getDuration", NULL, p_duration},
    {PLAYER, "setVolume", NULL, p_volume}, {PLAYER, "prepareAudio", NULL, p_nothing},
    {NULL, NULL, NULL, NULL}
};
