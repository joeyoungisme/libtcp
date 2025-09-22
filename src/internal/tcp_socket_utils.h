#ifndef TCP_SOCKET_UTILS_H
#define TCP_SOCKET_UTILS_H

#include "tcp_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Create and configure a listening socket
 * @param address Address to bind to
 * @param port Port to bind to
 * @param is_ipv6 True for IPv6, false for IPv4
 * @param backlog Listen backlog size
 * @return Socket file descriptor on success, -1 on failure
 */
int tcp_socket_create_listener(const char* address, uint16_t port, bool is_ipv6, int backlog);

/**
 * Create and configure a client socket
 * @param is_ipv6 True for IPv6, false for IPv4
 * @return Socket file descriptor on success, -1 on failure
 */
int tcp_socket_create_client(bool is_ipv6);

/**
 * Connect client socket to server
 * @param socket_fd Socket file descriptor
 * @param address Server address
 * @param port Server port
 * @param is_ipv6 True for IPv6, false for IPv4
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_socket_connect(int socket_fd, const char* address, uint16_t port, bool is_ipv6);

/**
 * Accept a new connection
 * @param listen_fd Listening socket file descriptor
 * @param client_addr Output buffer for client address
 * @param addr_len Pointer to address length (input/output)
 * @return New connection file descriptor on success, -1 on failure
 */
int tcp_socket_accept(int listen_fd, struct sockaddr* client_addr, socklen_t* addr_len);

/**
 * Set socket to non-blocking mode
 * @param socket_fd Socket file descriptor
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_socket_set_nonblocking(int socket_fd);

/**
 * Set socket options for performance and reliability
 * @param socket_fd Socket file descriptor
 * @param keepalive_interval Keepalive interval in seconds (0 to disable)
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_socket_set_options(int socket_fd, int keepalive_interval);

/**
 * Get remote address information from socket
 * @param socket_fd Socket file descriptor
 * @param addr Output buffer for address
 * @param addr_len Pointer to address length (input/output)
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_socket_get_peer_addr(int socket_fd, struct sockaddr* addr, socklen_t* addr_len);

/**
 * Convert socket address to string representation
 * @param addr Socket address
 * @param addr_len Address length
 * @param buf Output buffer for string
 * @param buf_len Buffer length
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_socket_addr_to_string(const struct sockaddr* addr, socklen_t addr_len, 
                                           char* buf, size_t buf_len);

/**
 * Get port number from socket address
 * @param addr Socket address
 * @param addr_len Address length
 * @return Port number, 0 on error
 */
uint16_t tcp_socket_get_port(const struct sockaddr* addr, socklen_t addr_len);

/**
 * Check if socket is IPv6
 * @param addr Socket address
 * @return True if IPv6, false otherwise
 */
bool tcp_socket_is_ipv6(const struct sockaddr* addr);

/**
 * Close socket safely
 * @param socket_fd Socket file descriptor
 */
void tcp_socket_close(int socket_fd);

/**
 * Read data from socket
 * @param socket_fd Socket file descriptor
 * @param buffer Output buffer
 * @param len Buffer length
 * @return Number of bytes read on success, -1 on error, 0 on EOF
 */
ssize_t tcp_socket_read(int socket_fd, char* buffer, size_t len);

/**
 * Write data to socket
 * @param socket_fd Socket file descriptor
 * @param buffer Data to write
 * @param len Data length
 * @return Number of bytes written on success, -1 on error
 */
ssize_t tcp_socket_write(int socket_fd, const char* buffer, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* TCP_SOCKET_UTILS_H */