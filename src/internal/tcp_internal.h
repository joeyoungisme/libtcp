#ifndef TCP_INTERNAL_H
#define TCP_INTERNAL_H

#include <pthread.h>
#include <sys/epoll.h>
#include <time.h>
#include <stdatomic.h>
#include <stdint.h>
#include "libtcp.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declarations */
typedef struct tcp_thread_pool tcp_thread_pool_t;
typedef struct tcp_client_map tcp_client_map_t;
typedef struct tcp_buffer tcp_buffer_t;

/* Internal constants */
#define TCP_MAX_EVENTS 256
#define TCP_VERSION "1.0.0"

/* Client state enumeration */
typedef enum {
    TCP_CLIENT_STATE_DISCONNECTED = 0,
    TCP_CLIENT_STATE_CONNECTING,
    TCP_CLIENT_STATE_CONNECTED,
    TCP_CLIENT_STATE_DISCONNECTING
} tcp_client_state_t;

/* Internal client structure */
typedef struct tcp_internal_client {
    uint32_t client_id;
    int socket_fd;
    tcp_client_state_t state;
    tcp_client_info_t info;
    tcp_buffer_t* rx_buffer;
    tcp_buffer_t* tx_buffer;
    time_t last_activity;
    pthread_mutex_t mutex;
    _Atomic bool marked_for_deletion;
} tcp_internal_client_t;

/* Server internal structure */
struct tcp_server {
    /* Configuration */
    tcp_server_config_t config;
    
    /* Network state */
    int listen_fd;
    bool is_ipv6;
    bool is_running;
    
    /* I/O management */
    int epoll_fd;
    pthread_t io_thread;
    
    /* Client management */
    tcp_client_map_t* clients;
    _Atomic uint32_t next_client_id;
    
    /* Callback thread pool */
    tcp_thread_pool_t* callback_pool;
    
    /* Callbacks */
    tcp_on_client_connected_t on_connected;
    tcp_on_client_disconnected_t on_disconnected;
    tcp_on_data_received_t on_data_received;
    tcp_on_error_t on_error;
    
    /* Statistics */
    tcp_server_stats_t stats;
    pthread_mutex_t stats_mutex;
    
    /* Synchronization */
    pthread_mutex_t mutex;
    pthread_cond_t stop_cond;
};

/* Client internal structure */
struct tcp_client {
    /* Configuration */
    tcp_client_config_t config;
    
    /* Network state */
    int socket_fd;
    tcp_client_state_t state;
    bool is_ipv6;
    
    /* I/O management */
    int epoll_fd;
    pthread_t io_thread;
    
    /* Buffers */
    tcp_buffer_t* rx_buffer;
    tcp_buffer_t* tx_buffer;
    
    /* Callbacks */
    tcp_client_on_connected_t on_connected;
    tcp_client_on_data_t on_data;
    tcp_client_on_disconnected_t on_disconnected;
    tcp_client_on_error_t on_error;
    
    /* Synchronization */
    pthread_mutex_t mutex;
    pthread_cond_t state_cond;
};

/* Event types for callback thread pool */
typedef enum {
    TCP_EVENT_CLIENT_CONNECTED,
    TCP_EVENT_CLIENT_DISCONNECTED,
    TCP_EVENT_DATA_RECEIVED,
    TCP_EVENT_ERROR,
    TCP_EVENT_CLIENT_CONNECTED_CB,
    TCP_EVENT_CLIENT_DATA_CB,
    TCP_EVENT_CLIENT_DISCONNECTED_CB,
    TCP_EVENT_CLIENT_ERROR_CB
} tcp_event_type_t;

/* Event structure for callback queue */
typedef struct {
    tcp_event_type_t type;
    union {
        struct {
            tcp_server_t* server;
            tcp_client_info_t client_info;
        } server_event;
        struct {
            tcp_server_t* server;
            tcp_client_info_t client_info;
            char* data;
            size_t data_len;
        } data_event;
        struct {
            tcp_server_t* server;
            tcp_client_info_t client_info;
            tcp_error_code_t error_code;
            char* error_msg;
        } error_event;
        struct {
            tcp_client_t* client;
        } client_event;
        struct {
            tcp_client_t* client;
            char* data;
            size_t data_len;
        } client_data_event;
        struct {
            tcp_client_t* client;
            tcp_error_code_t error_code;
            char* error_msg;
        } client_error_event;
    };
} tcp_event_t;

/* Global log level */
extern _Atomic int g_tcp_log_level;

/* Internal logging macros */
#define TCP_LOG_ERROR(fmt, ...) \
    do { if ((tcp_log_level_t)atomic_load(&g_tcp_log_level) >= TCP_LOG_LEVEL_ERROR) \
         tcp_log_internal(TCP_LOG_LEVEL_ERROR, __FILE__, __LINE__, fmt, ##__VA_ARGS__); } while(0)

#define TCP_LOG_WARN(fmt, ...) \
    do { if ((tcp_log_level_t)atomic_load(&g_tcp_log_level) >= TCP_LOG_LEVEL_WARN) \
         tcp_log_internal(TCP_LOG_LEVEL_WARN, __FILE__, __LINE__, fmt, ##__VA_ARGS__); } while(0)

#define TCP_LOG_INFO(fmt, ...) \
    do { if ((tcp_log_level_t)atomic_load(&g_tcp_log_level) >= TCP_LOG_LEVEL_INFO) \
         tcp_log_internal(TCP_LOG_LEVEL_INFO, __FILE__, __LINE__, fmt, ##__VA_ARGS__); } while(0)

#define TCP_LOG_DEBUG(fmt, ...) \
    do { if ((tcp_log_level_t)atomic_load(&g_tcp_log_level) >= TCP_LOG_LEVEL_DEBUG) \
         tcp_log_internal(TCP_LOG_LEVEL_DEBUG, __FILE__, __LINE__, fmt, ##__VA_ARGS__); } while(0)

/* Internal function declarations */
void tcp_log_internal(tcp_log_level_t level, const char* file, int line, const char* fmt, ...);

/* Server internal functions */
tcp_error_code_t tcp_server_handle_accept(tcp_server_t* server);
tcp_error_code_t tcp_server_handle_client_event(tcp_server_t* server, tcp_internal_client_t* client, uint32_t events);
tcp_error_code_t tcp_server_send_to_client(tcp_server_t* server, uint32_t client_id, const char* data, size_t len);
tcp_error_code_t tcp_server_close_client_connection(tcp_server_t* server, uint32_t client_id);

#ifdef __cplusplus
}
#endif

#endif /* TCP_INTERNAL_H */