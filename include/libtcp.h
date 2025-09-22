#ifndef LIBTCP_H
#define LIBTCP_H

#include "libtcp_types.h"
#include "libtcp_errors.h"
#include "libtcp_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Server API
 * ============================================================================ */

/**
 * Create a new TCP server instance
 * @param config Server configuration (if NULL, uses default)
 * @return Server instance on success, NULL on failure
 * @note Call tcp_server_destroy() to free resources
 */
tcp_server_t* tcp_server_create(const tcp_server_config_t* config);

/**
 * Destroy TCP server and free all resources
 * @param server Server instance to destroy
 * @note This will stop the server if it's running and close all client connections
 * @note Safe to call with NULL pointer
 */
void tcp_server_destroy(tcp_server_t* server);

/**
 * Bind server to address and port
 * @param server Server instance
 * @param address IP address to bind to ("0.0.0.0" for all IPv4, "::" for all IPv6)
 * @param port Port number to bind to
 * @param is_ipv6 True for IPv6, false for IPv4
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_server_bind(tcp_server_t* server, const char* address, uint16_t port, bool is_ipv6);

/**
 * Start the server (begin accepting connections)
 * @param server Server instance
 * @param on_connected Callback for client connections (required)
 * @param on_disconnected Callback for client disconnections (required)
 * @param on_data_received Callback for data reception (required)
 * @param on_error Callback for errors (optional, can be NULL)
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note Server must be bound before starting
 * @note This function returns immediately - server runs in background threads
 */
tcp_error_code_t tcp_server_start(tcp_server_t* server,
                                  tcp_on_client_connected_t on_connected,
                                  tcp_on_client_disconnected_t on_disconnected,
                                  tcp_on_data_received_t on_data_received,
                                  tcp_on_error_t on_error);

/**
 * Stop the server (stop accepting new connections and close existing ones)
 * @param server Server instance
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note This function blocks until all connections are closed
 */
tcp_error_code_t tcp_server_stop(tcp_server_t* server);

/**
 * Send data to a specific client
 * @param server Server instance
 * @param client_id Client ID to send data to
 * @param data Data buffer to send
 * @param len Length of data to send
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note This function is thread-safe and non-blocking
 * @note Returns TCP_ERROR_CLIENT_NOT_FOUND if client doesn't exist
 * @note Returns TCP_ERROR_WRITE_BUFFER_FULL if send buffer is full
 */
tcp_error_code_t tcp_server_send(tcp_server_t* server, uint32_t client_id, const char* data, size_t len);

/**
 * Close connection to a specific client
 * @param server Server instance
 * @param client_id Client ID to close
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note This function is thread-safe
 * @note Returns TCP_ERROR_CLIENT_NOT_FOUND if client doesn't exist
 */
tcp_error_code_t tcp_server_close_client(tcp_server_t* server, uint32_t client_id);

/**
 * Get current number of connected clients
 * @param server Server instance
 * @return Number of connected clients, -1 on error
 * @note This function is thread-safe
 */
int tcp_server_get_client_count(tcp_server_t* server);

/**
 * Get server statistics
 * @param server Server instance
 * @param stats Pointer to structure to fill with statistics
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note This function is thread-safe
 */
tcp_error_code_t tcp_server_get_stats(tcp_server_t* server, tcp_server_stats_t* stats);

/* ============================================================================
 * Client API
 * ============================================================================ */

/**
 * Create a new TCP client instance
 * @param config Client configuration (if NULL, uses default)
 * @return Client instance on success, NULL on failure
 * @note Call tcp_client_destroy() to free resources
 */
tcp_client_t* tcp_client_create(const tcp_client_config_t* config);

/**
 * Destroy TCP client and free all resources
 * @param client Client instance to destroy
 * @note This will disconnect if connected
 * @note Safe to call with NULL pointer
 */
void tcp_client_destroy(tcp_client_t* client);

/**
 * Connect to TCP server
 * @param client Client instance
 * @param address Server IP address
 * @param port Server port number
 * @param is_ipv6 True for IPv6, false for IPv4
 * @param on_connected Callback for successful connection (required)
 * @param on_data Callback for data reception (required)
 * @param on_disconnected Callback for disconnection (required)
 * @param on_error Callback for errors (optional, can be NULL)
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note Connection is established asynchronously - use on_connected callback
 * @note This function returns immediately
 */
tcp_error_code_t tcp_client_connect(tcp_client_t* client,
                                    const char* address, uint16_t port, bool is_ipv6,
                                    tcp_client_on_connected_t on_connected,
                                    tcp_client_on_data_t on_data,
                                    tcp_client_on_disconnected_t on_disconnected,
                                    tcp_client_on_error_t on_error);

/**
 * Disconnect from server
 * @param client Client instance
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note This function is thread-safe
 */
tcp_error_code_t tcp_client_disconnect(tcp_client_t* client);

/**
 * Send data to server
 * @param client Client instance
 * @param data Data buffer to send
 * @param len Length of data to send
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note This function is thread-safe and non-blocking
 * @note Returns TCP_ERROR_INVALID_STATE if not connected
 * @note Returns TCP_ERROR_WRITE_BUFFER_FULL if send buffer is full
 */
tcp_error_code_t tcp_client_send(tcp_client_t* client, const char* data, size_t len);

/**
 * Check if client is connected
 * @param client Client instance
 * @return True if connected, false otherwise
 * @note This function is thread-safe
 */
bool tcp_client_is_connected(tcp_client_t* client);

#ifdef __cplusplus
}
#endif

#endif /* LIBTCP_H */