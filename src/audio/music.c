// See music.h. Each track has a ring of 3/4 second: the decoder's thread fills it, the thread that writes the sound empties it.
#include "music.h"
#include "../android/bionic.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 44100
#define NTRACKS 8
#define RING 32768                                // stereo samples, a power of two
typedef struct {
    bool used, playing, ended;                    // ended: the decoder has nothing more; it plays until the ring is empty
    int fd, stream, loops, duration_ms;
    long at, size;                                // reading position in the file
    int64_t seek_ms;                              // -1: none
    float left, right;
    uint64_t base_ms;                             // where the ring's first sample lies in the track
    uint32_t in, out;                             // samples put in and taken out so far
    int16_t *ring;
    AVFormatContext *f; AVCodecContext *c; SwrContext *r; AVPacket *pkt; AVFrame *frame;
    char name[48];
} Track;
static Track g_t[NTRACKS];
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;                   // everything but the decoding itself
static pthread_mutex_t g_decode = PTHREAD_MUTEX_INITIALIZER;              // held while a track is decoded, opened or closed
static pthread_cond_t g_wake = PTHREAD_COND_INITIALIZER;

// ---- the file, inside the APK ----------------------------------------------------------------------------------
static int io_read(void *who, uint8_t *b, int n) {
    Track *t = who;
    if (t->at >= t->size) return AVERROR_EOF;
    int r = vfs_pread(t->fd, b, (size_t)n, t->at);
    if (r <= 0) return AVERROR_EOF;
    t->at += r;
    return r;
}
static int64_t io_seek(void *who, int64_t to, int how) {
    Track *t = who;
    if (how & AVSEEK_SIZE) return t->size;
    how &= 3;
    long at = (long)(how == SEEK_SET ? to : how == SEEK_CUR ? t->at + to : t->size + to);
    return at < 0 ? -1 : (t->at = at);
}
static int open_file(const char *path, long *size) {                      // as given, or the file of that name among the game's resources
    char full[512], norm[512];
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    for (int i = 0; i < 3; i++) {
        if (i == 0) snprintf(full, sizeof full, "%s", path);
        else snprintf(full, sizeof full, "%s/%sGameResources/%s", BIONIC_APK_PATH, i == 1 ? "" : "assets/", name);
        bionic_normalize(full, norm, sizeof norm);
        VfsStat st;
        if (!vfs_owns(norm) || !vfs_stat(norm, &st) || st.dir) continue;
        *size = (long)st.size;
        return vfs_open(norm);
    }
    return -1;
}

// ---- decoding -------------------------------------------------------------------------------------------------------
static void shut(Track *t) {                      // with g_decode held
    if (t->f) { AVIOContext *io = t->f->pb; avformat_close_input(&t->f); if (io) { av_freep(&io->buffer); avio_context_free(&io); } }
    avcodec_free_context(&t->c);
    swr_free(&t->r);
    av_packet_free(&t->pkt);
    av_frame_free(&t->frame);
    if (t->fd >= 0) vfs_close(t->fd);
    free(t->ring);
    memset(t, 0, sizeof *t);
    t->fd = -1;
}
static bool open_track(Track *t, const char *path) {
    t->fd = open_file(path, &t->size);
    if (t->fd < 0) return false;
    uint8_t *b = av_malloc(16384);
    AVIOContext *io = b ? avio_alloc_context(b, 16384, 0, t, io_read, NULL, io_seek) : NULL;
    t->f = avformat_alloc_context();
    if (!io || !t->f) return false;
    t->f->pb = io;
    if (avformat_open_input(&t->f, NULL, NULL, NULL) < 0) { av_freep(&io->buffer); avio_context_free(&io); return false; }     // frees t->f, not our io
    t->stream = -1;
    for (unsigned i = 0; i < t->f->nb_streams; i++) if (t->f->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) { t->stream = (int)i; break; }
    if (t->stream < 0) return false;
    AVStream *s = t->f->streams[t->stream];
    const AVCodec *codec = avcodec_find_decoder(s->codecpar->codec_id);
    if (!codec || !(t->c = avcodec_alloc_context3(codec)) || avcodec_parameters_to_context(t->c, s->codecpar) < 0) return false;
    t->c->pkt_timebase = s->time_base;            // so that the silence at the start and the end of the file is cut off
    if (avcodec_open2(t->c, codec, NULL) < 0) return false;
    AVChannelLayout two = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&t->r, &two, AV_SAMPLE_FMT_S16, RATE, &t->c->ch_layout, t->c->sample_fmt, t->c->sample_rate, 0, NULL) < 0 || swr_init(t->r) < 0) return false;
    t->pkt = av_packet_alloc();
    t->frame = av_frame_alloc();
    t->ring = malloc(RING * 4);
    int64_t us = s->duration != AV_NOPTS_VALUE ? av_rescale_q(s->duration, s->time_base, AV_TIME_BASE_Q) : t->f->duration;
    t->duration_ms = us > 0 ? (int)(us / 1000) : 0;
    return t->pkt && t->frame && t->ring;
}
static uint32_t space(const Track *t) { return RING - (__atomic_load_n(&t->in, __ATOMIC_ACQUIRE) - __atomic_load_n(&t->out, __ATOMIC_ACQUIRE)); }
static void put(Track *t) {                       // one decoded frame into the ring; there is room for it
    int16_t tmp[4096 * 2];
    uint8_t *to = (uint8_t *)tmp;
    int n = swr_convert(t->r, &to, 4096, (const uint8_t **)t->frame->extended_data, t->frame->nb_samples);
    uint32_t in = t->in;
    for (int i = 0; i < n; i++, in++) memcpy(&t->ring[(in & (RING - 1)) * 2], &tmp[i * 2], 4);
    __atomic_store_n(&t->in, in, __ATOMIC_RELEASE);
}
static void rewind_to(Track *t, int64_t ms) {
    AVStream *s = t->f->streams[t->stream];
    av_seek_frame(t->f, t->stream, av_rescale_q(ms, (AVRational){ 1, 1000 }, s->time_base), AVSEEK_FLAG_BACKWARD);
    avcodec_flush_buffers(t->c);
}
static bool step(Track *t) {                      // decodes until something came out; false: the track is over
    int turns = 0;
    for (int tries = 0; tries < 200; tries++) {
        int r = avcodec_receive_frame(t->c, t->frame);
        if (r >= 0) { put(t); av_frame_unref(t->frame); return true; }
        if (r == AVERROR_EOF) {
            pthread_mutex_lock(&g_m);
            bool again = t->loops != 0;
            if (t->loops > 0) t->loops--;
            pthread_mutex_unlock(&g_m);
            if (!again || turns++) return false;
            rewind_to(t, 0);
            continue;
        }
        r = av_read_frame(t->f, t->pkt);
        if (r < 0) { avcodec_send_packet(t->c, NULL); continue; }
        if (t->pkt->stream_index == t->stream) avcodec_send_packet(t->c, t->pkt);
        av_packet_unref(t->pkt);
    }
    return false;
}
static void *decoder(void *unused) {
    pthread_mutex_lock(&g_m);
    for (;;) {
        Track *todo = NULL;
        for (int i = 0; i < NTRACKS && !todo; i++) { Track *t = &g_t[i]; if (t->used && (t->seek_ms >= 0 || (!t->ended && space(t) > 8192 && (t->playing || space(t) > RING / 2)))) todo = t; }
        if (!todo) { pthread_cond_wait(&g_wake, &g_m); continue; }
        pthread_mutex_unlock(&g_m);
        pthread_mutex_lock(&g_decode);
        if (todo->used) {
            pthread_mutex_lock(&g_m);
            int64_t to = todo->seek_ms;
            todo->seek_ms = -1;
            if (to >= 0) { todo->out = todo->in; todo->base_ms = (uint64_t)to; todo->in = todo->out = 0; todo->ended = false; }
            pthread_mutex_unlock(&g_m);
            if (to >= 0) rewind_to(todo, to);
            for (int i = 0; i < 6 && !todo->ended && space(todo) > 4096; i++) if (!step(todo)) { pthread_mutex_lock(&g_m); todo->ended = true; pthread_mutex_unlock(&g_m); }
        }
        pthread_mutex_unlock(&g_decode);
        pthread_mutex_lock(&g_m);
    }
    return unused;
}

// ---- the player's calls -------------------------------------------------------------------------------------------------
int music_open(const char *path) {
    static bool started;
    int id = -1;
    if (!path) return -1;
    pthread_mutex_lock(&g_decode);
    for (int i = 0; i < NTRACKS && id < 0; i++) if (!g_t[i].used) id = i;
    if (id < 0) { pthread_mutex_unlock(&g_decode); LOGW("audio", "too many music tracks at once"); return -1; }
    Track *t = &g_t[id];
    av_log_set_level(AV_LOG_QUIET);
    memset(t, 0, sizeof *t);
    t->fd = -1;
    const char *name = strrchr(path, '/');
    snprintf(t->name, sizeof t->name, "%s", name ? name + 1 : path);
    if (!open_track(t, path)) { LOGW("audio", "music %s cannot be played", path); shut(t); pthread_mutex_unlock(&g_decode); return -1; }
    LOGI("audio", "music %d: %s, %d s", id, t->name, t->duration_ms / 1000);
    t->left = t->right = 1;
    t->seek_ms = -1;
    pthread_mutex_lock(&g_m);
    t->used = true;
    if (!started) {
        pthread_t th;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 256 * 1024);
        started = pthread_create(&th, &a, decoder, NULL) == 0;
        pthread_attr_destroy(&a);
        if (started) pthread_detach(th); else LOGW("audio", "no thread for the music");
    }
    pthread_cond_signal(&g_wake);
    pthread_mutex_unlock(&g_m);
    pthread_mutex_unlock(&g_decode);
    return id;
}
#define TRACK(id, code) do { if ((id) >= 0 && (id) < NTRACKS) { pthread_mutex_lock(&g_m); Track *t = &g_t[id]; if (t->used) { code } pthread_mutex_unlock(&g_m); } } while (0)
void music_start(int id) { TRACK(id, if (t->ended && t->in == t->out) t->seek_ms = 0; if (!t->playing) LOGD("audio", "music %d starts", id); t->playing = true; pthread_cond_signal(&g_wake);); }
void music_pause(int id) { TRACK(id, t->playing = false;); }
void music_loops(int id, int n) { TRACK(id, t->loops = n; if (n && t->ended && t->playing) { t->ended = false; } pthread_cond_signal(&g_wake);); }
void music_seek(int id, int ms) { TRACK(id, t->seek_ms = ms < 0 ? 0 : ms; pthread_cond_signal(&g_wake);); }
void music_volume(int id, float l, float r) { TRACK(id, t->left = l; t->right = r;); }
bool music_playing(int id) { bool y = false; TRACK(id, y = t->playing;); return y; }
int music_duration(int id) { int ms = 0; TRACK(id, ms = t->duration_ms;); return ms; }
int music_position(int id) {
    int ms = 0;
    TRACK(id, uint64_t at = t->seek_ms >= 0 ? (uint64_t)t->seek_ms : t->base_ms + (uint64_t)t->out * 1000 / RATE; ms = (int)(t->duration_ms > 0 ? at % (uint64_t)t->duration_ms : at););
    return ms;
}
void music_close(int id) {
    if (id < 0 || id >= NTRACKS) return;
    pthread_mutex_lock(&g_m);
    bool was = g_t[id].used;
    g_t[id].used = g_t[id].playing = false;
    pthread_mutex_unlock(&g_m);
    pthread_mutex_lock(&g_decode);
    if (was) shut(&g_t[id]);
    pthread_mutex_unlock(&g_decode);
}
void music_mix(float *s, int frames) {
    pthread_mutex_lock(&g_m);
    for (int i = 0; i < NTRACKS; i++) {
        Track *t = &g_t[i];
        if (!t->used || !t->playing || t->seek_ms >= 0) continue;
        uint32_t have = __atomic_load_n(&t->in, __ATOMIC_ACQUIRE) - t->out, n = have < (uint32_t)frames ? have : (uint32_t)frames;
        float l = t->left / 32768.0f, r = t->right / 32768.0f;
        for (uint32_t k = 0; k < n; k++) { const int16_t *x = &t->ring[((t->out + k) & (RING - 1)) * 2]; s[k * 2] += (float)x[0] * l; s[k * 2 + 1] += (float)x[1] * r; }
        __atomic_store_n(&t->out, t->out + n, __ATOMIC_RELEASE);
        if (t->ended && t->in == t->out) { t->playing = false; t->seek_ms = 0; }        // over: back to the start, as MediaPlayer does
    }
    pthread_cond_signal(&g_wake);
    pthread_mutex_unlock(&g_m);
}
