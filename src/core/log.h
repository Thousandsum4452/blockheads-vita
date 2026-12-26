#pragma once
// The debug log: <data folder>/log.txt (the previous runs are kept as log.old.txt, log.old2.txt ... up to LOGS_KEPT). Every line has the
// time since start and the thread. On the bench the lines also go to the terminal.
// Never log anything private (passwords, tokens).
#include <stdarg.h>
#include <stdbool.h>

enum { LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR };

void log_init(const char *path);
void log_close(void);
void log_set_level(int level);          // lines below this level are dropped (default LOG_INFO)
bool log_debug(void);                    // is LOG_DEBUG on? (to skip work done only for the log)
void log_write(int level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void log_vwrite(int level, const char *tag, const char *fmt, va_list ap);
void log_flush(void);                    // to the card, now
void log_somebody_flushes(void);         // from now on one thread calls log_flush() every second
enum { LOGS_KEPT = 9 };

#define LOGD(tag, ...) log_write(LOG_DEBUG, tag, __VA_ARGS__)
#define LOGI(tag, ...) log_write(LOG_INFO, tag, __VA_ARGS__)
#define LOGW(tag, ...) log_write(LOG_WARN, tag, __VA_ARGS__)
#define LOGE(tag, ...) log_write(LOG_ERROR, tag, __VA_ARGS__)
