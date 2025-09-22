#include "libtcp_config.h"
#include "tcp_internal.h"

#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <string.h>

/* Global log level */
_Atomic int g_tcp_log_level = ATOMIC_VAR_INIT(TCP_LOG_LEVEL_INFO);

void tcp_set_log_level(tcp_log_level_t level)
{
    atomic_store(&g_tcp_log_level, level);
}

const char* tcp_get_version(void)
{
    return TCP_VERSION;
}

void tcp_log_internal(tcp_log_level_t level, const char* file, int line, const char* fmt, ...)
{
    if (level > (tcp_log_level_t)atomic_load(&g_tcp_log_level)) {
        return;
    }

    /* Get current time */
    time_t now = time(NULL);
    struct tm* tm_info = localtime(&now);
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", tm_info);

    /* Get log level string */
    const char* level_str;
    switch (level) {
        case TCP_LOG_LEVEL_ERROR:
            level_str = "ERROR";
            break;
        case TCP_LOG_LEVEL_WARN:
            level_str = "WARN ";
            break;
        case TCP_LOG_LEVEL_INFO:
            level_str = "INFO ";
            break;
        case TCP_LOG_LEVEL_DEBUG:
            level_str = "DEBUG";
            break;
        default:
            level_str = "UNKNOWN";
            break;
    }

    /* Extract filename from path */
    const char* filename = strrchr(file, '/');
    if (filename) {
        filename++;
    } else {
        filename = file;
    }

    /* Print log header */
    fprintf(stderr, "[%s] %s %s:%d: ", time_str, level_str, filename, line);

    /* Print formatted message */
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);

    fprintf(stderr, "\n");
    fflush(stderr);
}