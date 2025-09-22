#ifndef LIBTCP_CONFIG_H
#define LIBTCP_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Log levels for debugging and monitoring
 */
typedef enum {
    TCP_LOG_LEVEL_ERROR = 1,   /**< Only error messages */
    TCP_LOG_LEVEL_WARN = 2,    /**< Warning and error messages */
    TCP_LOG_LEVEL_INFO = 3,    /**< Info, warning and error messages */
    TCP_LOG_LEVEL_DEBUG = 4    /**< All log messages including debug */
} tcp_log_level_t;

/**
 * Set global log level for libtcp
 * @param level Log level to set
 */
void tcp_set_log_level(tcp_log_level_t level);

/**
 * Get libtcp version string
 * @return Version string (e.g., "1.0.0")
 */
const char* tcp_get_version(void);

/* Default configuration values */
#define TCP_DEFAULT_MAX_CONNECTIONS        1000
#define TCP_DEFAULT_EPOLL_TIMEOUT_MS       100
#define TCP_DEFAULT_THREAD_POOL_SIZE       4
#define TCP_DEFAULT_EVENT_QUEUE_SIZE       1024
#define TCP_DEFAULT_RX_BUFFER_SIZE         4096
#define TCP_DEFAULT_TX_BUFFER_SIZE         2048
#define TCP_DEFAULT_CONNECTION_TIMEOUT_SEC 30
#define TCP_DEFAULT_KEEPALIVE_INTERVAL_SEC 60

#ifdef __cplusplus
}
#endif

#endif /* LIBTCP_CONFIG_H */