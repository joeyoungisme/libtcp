#include "tcp_socket_utils.h"
#include "tcp_internal.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>

int tcp_socket_create_listener(const char* address, uint16_t port, bool is_ipv6, int backlog)
{
    if (!address) {
        TCP_LOG_ERROR("Address is NULL");
        return -1;
    }

    /* Create socket */
    int family = is_ipv6 ? AF_INET6 : AF_INET;
    int socket_fd = socket(family, SOCK_STREAM, IPPROTO_TCP);
    if (socket_fd == -1) {
        TCP_LOG_ERROR("Failed to create socket: %s", strerror(errno));
        return -1;
    }

    /* Set socket options */
    int opt = 1;
    if (setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        TCP_LOG_WARN("Failed to set SO_REUSEADDR: %s", strerror(errno));
    }

    if (is_ipv6) {
        /* For IPv6, we want to bind only to IPv6, not IPv4-mapped addresses */
        if (setsockopt(socket_fd, IPPROTO_IPV6, IPV6_V6ONLY, &opt, sizeof(opt)) == -1) {
            TCP_LOG_WARN("Failed to set IPV6_V6ONLY: %s", strerror(errno));
        }
    }

    /* Set non-blocking */
    if (tcp_socket_set_nonblocking(socket_fd) != TCP_ERROR_NONE) {
        close(socket_fd);
        return -1;
    }

    /* Bind address */
    struct sockaddr_storage bind_addr;
    socklen_t addr_len;

    if (is_ipv6) {
        struct sockaddr_in6* addr6 = (struct sockaddr_in6*)&bind_addr;
        memset(addr6, 0, sizeof(*addr6));
        addr6->sin6_family = AF_INET6;
        addr6->sin6_port = htons(port);
        
        if (inet_pton(AF_INET6, address, &addr6->sin6_addr) != 1) {
            TCP_LOG_ERROR("Invalid IPv6 address: %s", address);
            close(socket_fd);
            return -1;
        }
        
        addr_len = sizeof(*addr6);
    } else {
        struct sockaddr_in* addr4 = (struct sockaddr_in*)&bind_addr;
        memset(addr4, 0, sizeof(*addr4));
        addr4->sin_family = AF_INET;
        addr4->sin_port = htons(port);
        
        if (inet_pton(AF_INET, address, &addr4->sin_addr) != 1) {
            TCP_LOG_ERROR("Invalid IPv4 address: %s", address);
            close(socket_fd);
            return -1;
        }
        
        addr_len = sizeof(*addr4);
    }

    if (bind(socket_fd, (struct sockaddr*)&bind_addr, addr_len) == -1) {
        TCP_LOG_ERROR("Failed to bind to %s:%d: %s", address, port, strerror(errno));
        close(socket_fd);
        return -1;
    }

    /* Listen */
    if (listen(socket_fd, backlog) == -1) {
        TCP_LOG_ERROR("Failed to listen: %s", strerror(errno));
        close(socket_fd);
        return -1;
    }

    TCP_LOG_INFO("Listening on %s:%d (IPv%d)", address, port, is_ipv6 ? 6 : 4);
    return socket_fd;
}

int tcp_socket_create_client(bool is_ipv6)
{
    int family = is_ipv6 ? AF_INET6 : AF_INET;
    int socket_fd = socket(family, SOCK_STREAM, IPPROTO_TCP);
    if (socket_fd == -1) {
        TCP_LOG_ERROR("Failed to create client socket: %s", strerror(errno));
        return -1;
    }

    /* Set non-blocking */
    if (tcp_socket_set_nonblocking(socket_fd) != TCP_ERROR_NONE) {
        close(socket_fd);
        return -1;
    }

    return socket_fd;
}

tcp_error_code_t tcp_socket_connect(int socket_fd, const char* address, uint16_t port, bool is_ipv6)
{
    if (socket_fd == -1 || !address) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    struct sockaddr_storage server_addr;
    socklen_t addr_len;

    if (is_ipv6) {
        struct sockaddr_in6* addr6 = (struct sockaddr_in6*)&server_addr;
        memset(addr6, 0, sizeof(*addr6));
        addr6->sin6_family = AF_INET6;
        addr6->sin6_port = htons(port);
        
        if (inet_pton(AF_INET6, address, &addr6->sin6_addr) != 1) {
            TCP_LOG_ERROR("Invalid IPv6 address: %s", address);
            return TCP_ERROR_ADDRESS_PARSE_FAILED;
        }
        
        addr_len = sizeof(*addr6);
    } else {
        struct sockaddr_in* addr4 = (struct sockaddr_in*)&server_addr;
        memset(addr4, 0, sizeof(*addr4));
        addr4->sin_family = AF_INET;
        addr4->sin_port = htons(port);
        
        if (inet_pton(AF_INET, address, &addr4->sin_addr) != 1) {
            TCP_LOG_ERROR("Invalid IPv4 address: %s", address);
            return TCP_ERROR_ADDRESS_PARSE_FAILED;
        }
        
        addr_len = sizeof(*addr4);
    }

    if (connect(socket_fd, (struct sockaddr*)&server_addr, addr_len) == -1) {
        if (errno == EINPROGRESS) {
            /* Connection is in progress (non-blocking) */
            return TCP_ERROR_NONE;
        }
        
        TCP_LOG_ERROR("Failed to connect to %s:%d: %s", address, port, strerror(errno));
        
        if (errno == ECONNREFUSED) {
            return TCP_ERROR_CONNECTION_REFUSED;
        } else if (errno == ETIMEDOUT) {
            return TCP_ERROR_CONNECTION_TIMEOUT;
        } else if (errno == ENETUNREACH) {
            return TCP_ERROR_NETWORK_UNREACHABLE;
        }
        
        return TCP_ERROR_CONNECTION_REFUSED;
    }

    /* Connection succeeded immediately */
    TCP_LOG_INFO("Connected to %s:%d", address, port);
    return TCP_ERROR_NONE;
}

int tcp_socket_accept(int listen_fd, struct sockaddr* client_addr, socklen_t* addr_len)
{
    if (listen_fd == -1) {
        return -1;
    }

    int client_fd = accept(listen_fd, client_addr, addr_len);
    if (client_fd == -1) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            TCP_LOG_ERROR("Failed to accept connection: %s", strerror(errno));
        }
        return -1;
    }

    /* Set accepted socket to non-blocking */
    if (tcp_socket_set_nonblocking(client_fd) != TCP_ERROR_NONE) {
        close(client_fd);
        return -1;
    }

    return client_fd;
}

tcp_error_code_t tcp_socket_set_nonblocking(int socket_fd)
{
    if (socket_fd == -1) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    int flags = fcntl(socket_fd, F_GETFL, 0);
    if (flags == -1) {
        TCP_LOG_ERROR("Failed to get socket flags: %s", strerror(errno));
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    if (fcntl(socket_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        TCP_LOG_ERROR("Failed to set socket non-blocking: %s", strerror(errno));
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_socket_set_options(int socket_fd, int keepalive_interval)
{
    if (socket_fd == -1) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    /* Set TCP_NODELAY to disable Nagle algorithm */
    int opt = 1;
    if (setsockopt(socket_fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt)) == -1) {
        TCP_LOG_WARN("Failed to set TCP_NODELAY: %s", strerror(errno));
    }

    /* Set keepalive if requested */
    if (keepalive_interval > 0) {
        opt = 1;
        if (setsockopt(socket_fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt)) == -1) {
            TCP_LOG_WARN("Failed to enable keepalive: %s", strerror(errno));
        } else {
            /* Set keepalive parameters */
            opt = keepalive_interval;
            if (setsockopt(socket_fd, IPPROTO_TCP, TCP_KEEPIDLE, &opt, sizeof(opt)) == -1) {
                TCP_LOG_WARN("Failed to set TCP_KEEPIDLE: %s", strerror(errno));
            }
            
            opt = keepalive_interval / 3; /* Send probes every 1/3 of interval */
            if (opt < 1) opt = 1;
            if (setsockopt(socket_fd, IPPROTO_TCP, TCP_KEEPINTVL, &opt, sizeof(opt)) == -1) {
                TCP_LOG_WARN("Failed to set TCP_KEEPINTVL: %s", strerror(errno));
            }
            
            opt = 3; /* Send 3 probes */
            if (setsockopt(socket_fd, IPPROTO_TCP, TCP_KEEPCNT, &opt, sizeof(opt)) == -1) {
                TCP_LOG_WARN("Failed to set TCP_KEEPCNT: %s", strerror(errno));
            }
        }
    }

    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_socket_get_peer_addr(int socket_fd, struct sockaddr* addr, socklen_t* addr_len)
{
    if (socket_fd == -1 || !addr || !addr_len) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    if (getpeername(socket_fd, addr, addr_len) == -1) {
        TCP_LOG_ERROR("Failed to get peer address: %s", strerror(errno));
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_socket_addr_to_string(const struct sockaddr* addr, socklen_t addr_len,
                                           char* buf, size_t buf_len)
{
    (void)addr_len; /* Unused parameter */
    
    if (!addr || !buf || buf_len == 0) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    if (addr->sa_family == AF_INET) {
        const struct sockaddr_in* addr4 = (const struct sockaddr_in*)addr;
        if (inet_ntop(AF_INET, &addr4->sin_addr, buf, buf_len) == NULL) {
            TCP_LOG_ERROR("Failed to convert IPv4 address: %s", strerror(errno));
            return TCP_ERROR_INVALID_ARGUMENT;
        }
    } else if (addr->sa_family == AF_INET6) {
        const struct sockaddr_in6* addr6 = (const struct sockaddr_in6*)addr;
        if (inet_ntop(AF_INET6, &addr6->sin6_addr, buf, buf_len) == NULL) {
            TCP_LOG_ERROR("Failed to convert IPv6 address: %s", strerror(errno));
            return TCP_ERROR_INVALID_ARGUMENT;
        }
    } else {
        TCP_LOG_ERROR("Unknown address family: %d", addr->sa_family);
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    return TCP_ERROR_NONE;
}

uint16_t tcp_socket_get_port(const struct sockaddr* addr, socklen_t addr_len)
{
    (void)addr_len; /* Unused parameter */
    
    if (!addr) {
        return 0;
    }

    if (addr->sa_family == AF_INET) {
        const struct sockaddr_in* addr4 = (const struct sockaddr_in*)addr;
        return ntohs(addr4->sin_port);
    } else if (addr->sa_family == AF_INET6) {
        const struct sockaddr_in6* addr6 = (const struct sockaddr_in6*)addr;
        return ntohs(addr6->sin6_port);
    }

    return 0;
}

bool tcp_socket_is_ipv6(const struct sockaddr* addr)
{
    return addr && addr->sa_family == AF_INET6;
}

void tcp_socket_close(int socket_fd)
{
    if (socket_fd != -1) {
        close(socket_fd);
        TCP_LOG_DEBUG("Closed socket fd %d", socket_fd);
    }
}

ssize_t tcp_socket_read(int socket_fd, char* buffer, size_t len)
{
    if (socket_fd == -1 || !buffer || len == 0) {
        return -1;
    }

    ssize_t bytes_read = recv(socket_fd, buffer, len, 0);
    if (bytes_read == -1) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            TCP_LOG_ERROR("Socket read failed: %s", strerror(errno));
        }
    }

    return bytes_read;
}

ssize_t tcp_socket_write(int socket_fd, const char* buffer, size_t len)
{
    if (socket_fd == -1 || !buffer || len == 0) {
        return -1;
    }

    ssize_t bytes_written = send(socket_fd, buffer, len, MSG_NOSIGNAL);
    if (bytes_written == -1) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            TCP_LOG_ERROR("Socket write failed: %s", strerror(errno));
        }
    }

    return bytes_written;
}