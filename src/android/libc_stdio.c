// stdio and Android's log.
//
// FILE pointers: the game's libv looks inside them (descriptor, cookie, functions), so files the game opens are
// objects with Android's layout (BFile) that carry the host's own FILE behind it.
// stdin/stdout/stderr are different: Android code reaches them as &__sF[0..2], an array of three
// 84-byte FILE structures inside libc. We give the game a fake array of that size and recognise those
// three addresses; what the game writes to stdout/stderr goes to our log, line by line.
#include "bionic.h"
#include "writer.h"
#include "vfs.h"
#include "../core/log.h"
#include "../core/fmt.h"
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define BIONIC_FILE_SIZE 84
static unsigned char g_sF[3 * BIONIC_FILE_SIZE] __attribute__((aligned(8)));

typedef struct {                                 // bionic's struct __sFILE
    unsigned char *p; int r, w; short flags, file; void *buf; int buf_size, lbfsize;
    void *cookie, *close, *read, *seek, *write;
    unsigned char rest[BIONIC_FILE_SIZE - 0x30];
    FILE *host;                                  // ours
} BFile;
_Static_assert(offsetof(BFile, file) == 0xe && offsetof(BFile, cookie) == 0x1c && offsetof(BFile, write) == 0x2c && offsetof(BFile, host) == 84, "bionic FILE layout");
#define H(f) (((const BFile *)(const void *)(f))->host)
// The objects are never freed, only used again (the longest closed first): the game closes some files twice, which
// Android answers with an error, seeing from the flags that the file is closed.
static BFile *g_closed_first, *g_closed_last;    // linked through cookie
static pthread_mutex_t g_files_mtx = PTHREAD_MUTEX_INITIALIZER;
static FILE *wrap_file(FILE *host, int fd) {
    if (!host) return NULL;
    pthread_mutex_lock(&g_files_mtx);
    BFile *b = g_closed_first;
    if (b) { g_closed_first = b->cookie; if (!g_closed_first) g_closed_last = NULL; }
    pthread_mutex_unlock(&g_files_mtx);
    if (b) memset(b, 0, sizeof *b);
    else b = calloc(1, sizeof *b);
    b->flags = 4;                                // open (__SRD)
    b->host = host;
    b->file = (short)fd;
    b->cookie = b;
    return (FILE *)(void *)b;
}

// Android's feof() and ferror() are macros that look at the flags, so these follow the host's after every step.
static void marks(FILE *f) {
    BFile *b = (BFile *)(void *)f;
    if (b->host) b->flags = (short)((b->flags & ~0x60) | (feof(b->host) ? 0x20 : 0) | (ferror(b->host) ? 0x40 : 0));
}

// 0 = stdin, 1 = stdout, 2 = stderr, -1 = a real (host) FILE
static int std_index(const FILE *f) {
    const unsigned char *p = (const unsigned char *)f;
    if (p >= g_sF && p < g_sF + sizeof g_sF) return (int)((p - g_sF) / BIONIC_FILE_SIZE);
    return -1;
}

// ---- stdout / stderr -> log -----------------------------------------------------------------------
static pthread_mutex_t g_std_mtx = PTHREAD_MUTEX_INITIALIZER;
static char g_std_line[2][512];
static size_t g_std_len[2];

static void std_put(int idx, const char *s, size_t n) {
    int k = idx == 2 ? 1 : 0;
    pthread_mutex_lock(&g_std_mtx);
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '\n' || g_std_len[k] >= sizeof g_std_line[k] - 1) {
            g_std_line[k][g_std_len[k]] = 0;
            log_write(k ? LOG_WARN : LOG_INFO, k ? "stderr" : "stdout", "%s", g_std_line[k]);
            g_std_len[k] = 0;
            if (c == '\n') continue;
        }
        g_std_line[k][g_std_len[k]++] = c;
    }
    pthread_mutex_unlock(&g_std_mtx);
}

#define FIX(fmt) char fixbuf_[1024]; fmt = fmt_printf(fmt, fixbuf_, sizeof fixbuf_)

static int std_vprintf(int idx, const char *fmt, va_list ap) {
    char buf[1024];
    FIX(fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    if (n > 0) std_put(idx, buf, (size_t)n < sizeof buf ? (size_t)n : sizeof buf - 1);
    return n;
}

// ---- opening and closing ---------------------------------------------------------------------------
// funopen: a FILE whose reads and writes are the game's own functions (libv makes them for files inside
// the APK). Android's fpos_t is a 32-bit long.
typedef struct { void *cookie; int (*rd)(void *, char *, int); int (*wr)(void *, const char *, int); long (*sk)(void *, long, int); int (*cl)(void *); } FunFile;
#ifdef __GLIBC__
static ssize_t ff_read(void *p, char *b, size_t n) { FunFile *f = p; return f->rd ? f->rd(f->cookie, b, (int)n) : -1; }
static ssize_t ff_write(void *p, const char *b, size_t n) { FunFile *f = p; int r = f->wr ? f->wr(f->cookie, b, (int)n) : 0; return r < 0 ? 0 : r; }
static int ff_seek(void *p, off64_t *o, int w) { FunFile *f = p; long r = f->sk ? f->sk(f->cookie, (long)*o, w) : -1; if (r < 0) return -1; *o = r; return 0; }
static int ff_close(void *p) { FunFile *f = p; int r = f->cl ? f->cl(f->cookie) : 0; free(f); return r; }
static FILE *ff_open(FunFile *f) {
    const char *m = f->rd && f->wr ? "r+" : f->wr ? "w" : "r";
    return fopencookie(f, m, (cookie_io_functions_t){ ff_read, ff_write, ff_seek, ff_close });
}
#else
static _READ_WRITE_RETURN_TYPE ff_read(void *p, char *b, _READ_WRITE_BUFSIZE_TYPE n) { FunFile *f = p; return f->rd(f->cookie, b, (int)n); }
static _READ_WRITE_RETURN_TYPE ff_write(void *p, const char *b, _READ_WRITE_BUFSIZE_TYPE n) { FunFile *f = p; return f->wr(f->cookie, b, (int)n); }
static fpos_t ff_seek(void *p, fpos_t o, int w) { FunFile *f = p; return f->sk ? f->sk(f->cookie, (long)o, w) : -1; }
static int ff_close(void *p) { FunFile *f = p; int r = f->cl ? f->cl(f->cookie) : 0; free(f); return r; }
static FILE *ff_open(FunFile *f) { return funopen(f, f->rd ? ff_read : NULL, f->wr ? ff_write : NULL, ff_seek, ff_close); }
#endif

// A file inside the APK as a FILE
static int vf_read(void *c, char *b, int n) { return vfs_read((int)(intptr_t)c, b, (size_t)n); }
static long vf_seek(void *c, long off, int whence) { return vfs_lseek((int)(intptr_t)c, off, whence); }
static int vf_close(void *c) { return vfs_close((int)(intptr_t)c); }
static FILE *vfs_file(int fd) {
    FunFile *f = malloc(sizeof *f);
    if (!f) return NULL;
    *f = (FunFile){ (void *)(intptr_t)fd, vf_read, NULL, vf_seek, vf_close };
    FILE *h = ff_open(f);
    if (!h) free(f);
    return h;
}

static FILE *bx_fopen(const char *path, const char *mode) {
    char host[512];
    bionic_normalize(path ? path : "", host, sizeof host);
    if (vfs_owns(host)) {
        int fd = strpbrk(mode, "wa+") ? -1 : vfs_open(host);
        LOGD("file", "fopen %s -> %d", path, fd);
        if (fd < 0) { bionic_set_errno(B_ENOENT); return NULL; }
        return wrap_file(vfs_file(fd), fd);
    }
    bionic_path(path, host, sizeof host);
    late_settle_path(host);
    FILE *f = fopen(host, mode);
    if (!f) {
        bionic_errno_from_host_now();
        LOGD("file", "fopen %s (%s) failed: %d", path, mode, errno);
    } else {
        LOGD("file", "fopen %s (%s)", path, mode);
    }
    return wrap_file(f, f ? fileno(f) : -1);
}

static FILE *bx_fdopen(int fd, const char *mode) {
    if (net_is_socket_fd(fd)) { LOGW("file", "fdopen on a socket is not supported"); bionic_set_errno(B_EINVAL); return NULL; }
    FILE *f = vfs_is_fd(fd) ? vfs_file(fd) : fdopen(fd, mode);
    if (!f) bionic_errno_from_host_now();
    return wrap_file(f, fd);
}

static int bx_fclose(FILE *f) {
    if (std_index(f) >= 0) return 0;
    BFile *b = (BFile *)(void *)f;
    pthread_mutex_lock(&g_files_mtx);
    FILE *h = b->flags ? b->host : NULL;
    if (h) {
        b->flags = 0;
        b->host = NULL;
        b->cookie = NULL;
        if (g_closed_last) g_closed_last->cookie = b; else g_closed_first = b;
        g_closed_last = b;
    }
    pthread_mutex_unlock(&g_files_mtx);
    if (!h) { bionic_set_errno(B_EBADF); return EOF; }
    return fclose(h);
}

// ---- reading and writing ------------------------------------------------------------------------------
static size_t bx_fwrite(const void *p, size_t sz, size_t n, FILE *f) {
    int i = std_index(f);
    if (i >= 0) { std_put(i, p, sz * n); return n; }
    size_t r = fwrite(p, sz, n, H(f));
    marks(f);
    if (r < n) bionic_errno_from_host_now();
    return r;
}
static size_t bx_fread(void *p, size_t sz, size_t n, FILE *f) {
    if (std_index(f) >= 0) return 0;
    size_t r = fread(p, sz, n, H(f));
    marks(f);
    return r;
}
static int bx_fputs(const char *s, FILE *f) {
    int i = std_index(f);
    if (i >= 0) { std_put(i, s, strlen(s)); return 1; }
    return fputs(s, H(f));
}
static int bx_fputc(int c, FILE *f) {
    int i = std_index(f);
    if (i >= 0) { char ch = (char)c; std_put(i, &ch, 1); return c & 0xff; }
    return fputc(c, H(f));
}
static int bx_fgetc(FILE *f) {
    if (std_index(f) >= 0) return EOF;
    int r = fgetc(H(f));
    marks(f);
    return r;
}
static char *bx_fgets(char *s, int n, FILE *f) {
    if (std_index(f) >= 0) return NULL;
    char *r = fgets(s, n, H(f));
    marks(f);
    return r;
}
static int bx_ungetc(int c, FILE *f) {
    if (std_index(f) >= 0) return EOF;
    int r = ungetc(c, H(f));
    marks(f);
    return r;
}

static int bx_vfprintf(FILE *f, const char *fmt, va_list ap) {
    int i = std_index(f);
    if (i >= 0) return std_vprintf(i, fmt, ap);
    FIX(fmt);
    return vfprintf(H(f), fmt, ap);
}
static int bx_fprintf(FILE *f, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = bx_vfprintf(f, fmt, ap);
    va_end(ap);
    return r;
}
static int bx_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = std_vprintf(1, fmt, ap);
    va_end(ap);
    return r;
}
static void bx_perror(const char *s) {
    LOGW("stderr", "%s: error %d", s ? s : "", *bionic_errno_ptr());
}

// ---- position and state --------------------------------------------------------------------------------
static int bx_fseek(FILE *f, long off, int whence) {
    if (std_index(f) >= 0) return -1;
    int r = fseek(H(f), off, whence);
    marks(f);
    return r;
}
static long bx_ftell(FILE *f) { return std_index(f) >= 0 ? -1 : ftell(H(f)); }
static void bx_rewind(FILE *f) { if (std_index(f) < 0) { rewind(H(f)); marks(f); } }
static int bx_feof(FILE *f) { return std_index(f) >= 0 ? 0 : feof(H(f)); }
static int bx_ferror(FILE *f) { return std_index(f) >= 0 ? 0 : ferror(H(f)); }
static void bx_clearerr(FILE *f) { if (std_index(f) < 0) { clearerr(H(f)); marks(f); } }
static int bx_fflush(FILE *f) {
    if (!f) return fflush(NULL);
    return std_index(f) >= 0 ? 0 : fflush(H(f));
}
static int bx_fileno(FILE *f) {
    int i = std_index(f);
    return i >= 0 ? i : ((const BFile *)(const void *)f)->file;
}
static void bx_setbuf(FILE *f, char *buf) { if (std_index(f) < 0) setbuf(H(f), buf); }
static int bx_setvbuf(FILE *f, char *buf, int mode, size_t size) {
    if (std_index(f) >= 0) return 0;
    // Android: _IOFBF 0, _IOLBF 1, _IONBF 2
    int m = mode == 2 ? _IONBF : mode == 1 ? _IOLBF : _IOFBF;
    return setvbuf(H(f), buf, m, size);
}

// ---- formatting into memory --------------------------------------------------------------------------
static int bx_vasprintf(char **out, const char *fmt, va_list ap) {
    FIX(fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap2);
    va_end(ap2);
    if (n < 0) { *out = NULL; return -1; }
    *out = malloc((size_t)n + 1);
    if (!*out) return -1;
    return vsnprintf(*out, (size_t)n + 1, fmt, ap);
}
static int bx_asprintf(char **out, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = bx_vasprintf(out, fmt, ap);
    va_end(ap);
    return r;
}
static int bx_vsnprintf_chk(char *buf, size_t maxlen, int flags, size_t buflen, const char *fmt, va_list ap) {
    (void)flags;
    if (maxlen > buflen) { LOGE("libc", "vsnprintf: buffer overflow detected"); log_flush(); abort(); }
    FIX(fmt);
    return vsnprintf(buf, maxlen, fmt, ap);
}

static int bx_vsnprintf(char *buf, size_t n, const char *fmt, va_list ap) { FIX(fmt); return vsnprintf(buf, n, fmt, ap); }
static int bx_snprintf(char *buf, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = bx_vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r;
}
static int bx_sprintf(char *buf, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    FIX(fmt);
    int r = vsprintf(buf, fmt, ap);
    va_end(ap);
    return r;
}
static int bx_vsscanf(const char *s, const char *fmt, va_list ap) { return fmt_vsscanf(s, fmt, ap); }
static int bx_sscanf(const char *s, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = fmt_vsscanf(s, fmt, ap);
    va_end(ap);
    return r;
}

// ---- Android's log (liblog) -----------------------------------------------------------------------------
// Android priorities: 2 verbose, 3 debug, 4 info, 5 warn, 6 error, 7 fatal
static int log_level_from_android(int prio) {
    return prio <= 3 ? LOG_DEBUG : prio == 4 ? LOG_INFO : prio == 5 ? LOG_WARN : LOG_ERROR;
}
static int bx_android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap) {
    char buf[1024];
    FIX(fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    while (n > 0 && n < (int)sizeof buf && buf[n - 1] == '\n') buf[--n] = 0;
    log_write(log_level_from_android(prio), tag ? tag : "game", "%s", buf);
    return n;
}
static int bx_android_log_print(int prio, const char *tag, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = bx_android_log_vprint(prio, tag, fmt, ap);
    va_end(ap);
    return r;
}
static int bx_android_log_write(int prio, const char *tag, const char *msg) {
    return bx_android_log_print(prio, tag, "%s", msg ? msg : "");
}

static int bx_vprintf(const char *fmt, va_list ap) { return std_vprintf(1, fmt, ap); }
static int bx_vsprintf(char *buf, const char *fmt, va_list ap) { FIX(fmt); return vsprintf(buf, fmt, ap); }
static int bx_fscanf(FILE *f, const char *fmt, ...) {
    if (std_index(f) >= 0) return EOF;
    va_list ap;
    va_start(ap, fmt);
    int r = vfscanf(H(f), fmt, ap);
    marks(f);
    va_end(ap);
    return r;
}
static FILE *bx_freopen(const char *path, const char *mode, FILE *f) { (void)mode; LOGW("file", "freopen(%s) ignored", path ? path : "-"); return f; }

static FILE *bx_funopen(void *cookie, void *rd, void *wr, void *sk, void *cl) {
    FunFile *f = malloc(sizeof *f);
    f->cookie = cookie;
    f->rd = rd; f->wr = wr; f->sk = sk; f->cl = cl;
    FILE *r = ff_open(f);
    if (!r) { free(f); return NULL; }
    r = wrap_file(r, -1);
    BFile *b = (BFile *)(void *)r;
    b->cookie = cookie;
    b->read = rd; b->write = wr; b->seek = sk; b->close = cl;
    return r;
}

const SymEntry g_bionic_stdio_syms[] = {
    SYM_AS("funopen", bx_funopen),
    SYM_AS("vprintf", bx_vprintf), SYM_AS("vsprintf", bx_vsprintf), SYM_AS("fscanf", bx_fscanf), SYM_AS("freopen", bx_freopen),
    SYM_AS("putc", bx_fputc),
    SYM_AS("__sF", g_sF),
    SYM_AS("fopen", bx_fopen), SYM_AS("fdopen", bx_fdopen), SYM_AS("fclose", bx_fclose),
    SYM_AS("fwrite", bx_fwrite), SYM_AS("fread", bx_fread), SYM_AS("fputs", bx_fputs), SYM_AS("fputc", bx_fputc),
    SYM_AS("fgetc", bx_fgetc), SYM_AS("getc", bx_fgetc), SYM_AS("fgets", bx_fgets), SYM_AS("ungetc", bx_ungetc),
    SYM_AS("vfprintf", bx_vfprintf), SYM_AS("fprintf", bx_fprintf), SYM_AS("printf", bx_printf),
    SYM_AS("perror", bx_perror),
    SYM_AS("fseek", bx_fseek), SYM_AS("fseeko", bx_fseek), SYM_AS("ftell", bx_ftell), SYM_AS("ftello", bx_ftell),
    SYM_AS("rewind", bx_rewind), SYM_AS("feof", bx_feof), SYM_AS("ferror", bx_ferror), SYM_AS("clearerr", bx_clearerr),
    SYM_AS("fflush", bx_fflush), SYM_AS("fileno", bx_fileno), SYM_AS("setbuf", bx_setbuf), SYM_AS("setvbuf", bx_setvbuf),
    SYM_AS("snprintf", bx_snprintf), SYM_AS("sprintf", bx_sprintf), SYM_AS("vsnprintf", bx_vsnprintf),
    SYM_AS("sscanf", bx_sscanf), SYM_AS("vsscanf", bx_vsscanf),
    SYM_AS("asprintf", bx_asprintf), SYM_AS("vasprintf", bx_vasprintf), SYM_AS("__vsnprintf_chk", bx_vsnprintf_chk),
    SYM_AS("__android_log_print", bx_android_log_print), SYM_AS("__android_log_vprint", bx_android_log_vprint),
    SYM_AS("__android_log_write", bx_android_log_write),
    SYM_END
};
