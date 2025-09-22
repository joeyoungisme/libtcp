#ifndef LIBTCP_TYPES_H
#define LIBTCP_TYPES_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "libtcp_errors.h"
#include "libtcp_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declarations for opaque types */
typedef struct tcp_server tcp_server_t;
typedef struct tcp_client tcp_client_t;

/**
 * Client information structure (transparent to users)
 */
typedef struct {
    uint32_t client_id;                    /**< Unique client identifier */
    struct sockaddr_storage remote_addr;   /**< Remote address */
    socklen_t remote_addr_len;            /**< Length of remote address */
    uint64_t bytes_received;              /**< Total bytes received from this client */
    uint64_t bytes_sent;                  /**< Total bytes sent to this client */
    time_t connected_time;                /**< Connection establishment time */
    bool is_ipv6;                         /**< True if using IPv6 */
} tcp_client_info_t;

/**
 * Server configuration structure
 */
typedef struct {
    int max_connections;           /**< Maximum concurrent connections */
    int epoll_timeout_ms;         /**< Epoll timeout in milliseconds */
    int thread_pool_size;         /**< Callback thread pool size */
    int event_queue_size;         /**< Event queue capacity */
    int rx_buffer_size;           /**< Receive buffer size per client */
    int tx_buffer_size;           /**< Transmit buffer size per client */
    int connection_timeout_sec;   /**< Connection timeout in seconds */
    int keepalive_interval_sec;   /**< Keepalive interval in seconds */
} tcp_server_config_t;

/**
 * Client configuration structure
 */
typedef struct {
    int rx_buffer_size;           /**< Receive buffer size */
    int tx_buffer_size;           /**< Transmit buffer size */
    int connection_timeout_sec;   /**< Connection timeout in seconds */
    int keepalive_interval_sec;   /**< Keepalive interval in seconds */
} tcp_client_config_t;

/**
 * Server statistics structure
 */
typedef struct {
    uint32_t current_connections;  /**< Current active connections */
    uint64_t total_connections;    /**< Total connections accepted */
    uint64_t total_bytes_received; /**< Total bytes received */
    uint64_t total_bytes_sent;     /**< Total bytes sent */
    uint64_t total_errors;         /**< Total error count */
    uint32_t accept_errors;        /**< Accept errors count */
    uint32_t send_errors;          /**< Send errors count */
    uint32_t receive_errors;       /**< Receive errors count */
} tcp_server_stats_t;

/* Server callback function types */

/**
 * Callback for client connection events
 * @param server Server instance
 * @param client_info Information about the connected client
 * @note This callback is called in thread pool, not I/O thread
 * @note client_info is only valid during callback execution
 */
typedef void (*tcp_on_client_connected_t)(tcp_server_t* server, tcp_client_info_t* client_info);

/**
 * Callback for client disconnection events
 * @param server Server instance
 * @param client_info Information about the disconnected client
 * @note This callback is called in thread pool, not I/O thread
 * @note client_info is only valid during callback execution
 */
typedef void (*tcp_on_client_disconnected_t)(tcp_server_t* server, tcp_client_info_t* client_info);

/**
 * Callback for receiving data from clients
 * @param server Server instance
 * @param client_info Information about the client that sent data
 * @param data Received data buffer (read-only)
 * @param len Length of received data
 * @note This callback is called in thread pool, not I/O thread
 * @note data is only valid during callback execution - copy if needed
 * @note Callbacks for the same client are serialized, but different clients can run in parallel
 */
typedef void (*tcp_on_data_received_t)(tcp_server_t* server, tcp_client_info_t* client_info, 
                                       const char* data, size_t len);

/**
 * Callback for server error events
 * @param server Server instance (may be NULL for global errors)
 * @param client_info Client info if error is client-specific (may be NULL)
 * @param error_code Error code
 * @param error_msg Human-readable error message
 * @note This callback is called in thread pool, not I/O thread
 */
typedef void (*tcp_on_error_t)(tcp_server_t* server, tcp_client_info_t* client_info, 
                               tcp_error_code_t error_code, const char* error_msg);

/* Client callback function types */

/**
 * Callback for client connection success
 * @param client Client instance
 * @note This callback is called when connection is established
 */
typedef void (*tcp_client_on_connected_t)(tcp_client_t* client);

/**
 * Callback for receiving data from server
 * @param client Client instance
 * @param data Received data buffer (read-only)
 * @param len Length of received data
 * @note data is only valid during callback execution - copy if needed
 */
typedef void (*tcp_client_on_data_t)(tcp_client_t* client, const char* data, size_t len);

/**
 * Callback for client disconnection
 * @param client Client instance
 * @note This callback is called when connection is lost or closed
 */
typedef void (*tcp_client_on_disconnected_t)(tcp_client_t* client);

/**
 * Callback for client error events
 * @param client Client instance
 * @param error_code Error code
 * @param error_msg Human-readable error message
 */
typedef void (*tcp_client_on_error_t)(tcp_client_t* client, tcp_error_code_t error_code, const char* error_msg);

/**
 * Get default server configuration
 * @return Default server configuration
 */
tcp_server_config_t tcp_server_config_default(void);

/**
 * Get default client configuration
 * @return Default client configuration
 */
tcp_client_config_t tcp_client_config_default(void);

#ifdef __cplusplus
}
#endif

#endif /* LIBTCP_TYPES_H */