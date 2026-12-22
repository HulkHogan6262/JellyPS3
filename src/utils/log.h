// Thread-safe log. Lines go to the console at once and to a memory queue;
// log_flush() writes the queue to disk and must be called off the main thread.
// Never log passwords, tokens or full URLs with a query string.
#pragma once
#include <string>

enum LogLevel { kLogError, kLogWarn, kLogInfo, kLogDebug };

void log_open(const std::string& path, size_t rotate_size);
void log_set_level(LogLevel level);
void log_write(LogLevel level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void log_flush();

#define LOGE(...) log_write(kLogError, __VA_ARGS__)
#define LOGW(...) log_write(kLogWarn, __VA_ARGS__)
#define LOGI(...) log_write(kLogInfo, __VA_ARGS__)
#define LOGD(...) log_write(kLogDebug, __VA_ARGS__)
